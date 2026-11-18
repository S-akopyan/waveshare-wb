#include "power_bsp.h"
#include "power_policy.h"
#include "battery_policy.h"
#include "lcd_bsp.h"
#include "lcd_bl_pwm_bsp.h"
#include <Arduino.h>
#include <Preferences.h>
#include <driver/i2c.h>
#include <driver/ledc.h>

static Preferences settings;
static PowerInputPolicy input = {};
static bool ready, enabled = true, available, changed;
static int savedBrightness = 78;
static uint32_t effectAt, effectCount;
static uint8_t statusRegister, feedbackRegister, control3Register, modeRegister, libraryRegister;
static bool effectPlayed, panelControlOk;
static TickType_t busTimeout() { return pdMS_TO_TICKS(5) ? pdMS_TO_TICKS(5) : 1; }
static bool readReg(uint8_t reg, uint8_t &value)
{ return i2c_master_write_read_device(I2C_NUM_0, 0x5a, &reg, 1, &value, 1, busTimeout()) == ESP_OK; }
static bool writeReg(uint8_t reg, uint8_t value)
{ uint8_t data[] = {reg,value}; return i2c_master_write_to_device(I2C_NUM_0, 0x5a, data, sizeof(data), busTimeout()) == ESP_OK; }
static void initHaptics()
{
  // Same ERM open-loop/library-1 setup as vendor SensorDRV2605::initImpl.
  // Touch_Init already owns legacy I2C0 SDA11/SCL12; never install another bus.
  if (!readReg(0x00, statusRegister)) return;
  uint8_t id = statusRegister >> 5;
  if (id != 3 && id != 4 && id != 6 && id != 7) return;
  if (!readReg(0x1a, feedbackRegister) || !readReg(0x1d, control3Register)) return;
  const uint8_t config[][2] = {{0x0c,0},{0x01,0},{0x02,0},{0x04,0},{0x05,0},{0x0d,0},{0x0e,0},{0x0f,0},{0x10,0},{0x13,0x64},
    {0x1a,(uint8_t)(feedbackRegister & 0x7f)},{0x1d,(uint8_t)(control3Register | 0x20)},{0x03,1}};
  for (const auto &entry : config) if (!writeReg(entry[0], entry[1])) return;
  if (!readReg(0x1a, feedbackRegister) || !readReg(0x1d, control3Register) ||
      !readReg(0x01, modeRegister) || !readReg(0x03, libraryRegister)) return;
  available = !(feedbackRegister & 0x80) && (control3Register & 0x20) && modeRegister == 0 && libraryRegister == 1;
}
void powerHaptic(uint8_t effect)
{
  if (!ready || !enabled || !available || (effectPlayed && (uint32_t)(millis() - effectAt) < 60)) return;
  uint8_t waveform[] = {0x04,effect,0};
  if (!writeReg(0x0c, 0) || i2c_master_write_to_device(I2C_NUM_0, 0x5a, waveform, sizeof(waveform), busTimeout()) != ESP_OK || !writeReg(0x0c, 1))
  { available = false; changed = true; return; }
  effectAt = millis(); effectCount++; effectPlayed = true;
}
static void setSleeping(bool sleeping)
{
  // No ESP deep sleep: networking, OTA, touch polling and MQTT stay active.
  input.sleeping = sleeping;
  if (sleeping) setUpdutySubdivide(0);
  panelControlOk = lcd_set_display_sleep(sleeping);
  if (!sleeping)
  {
    setUpdutySubdivide((savedBrightness * 255 + 50) / 100);
    lv_obj_invalidate(lv_scr_act()); powerHaptic(10);
  }
  changed = true;
}
void powerBegin(int brightness)
{
  savedBrightness = brightness; input.lastInput = millis(); input.sleepSeconds = 30;
  settings.begin("display", false);
  uint8_t data[4];
  if (settings.getBytesLength("power") == sizeof(data) && settings.getBytes("power", data, sizeof(data)) == sizeof(data) && data[0] == 1)
  {
    int seconds = data[1] | (data[2] << 8);
    if (powerTimeoutAllowed(seconds) && data[3] <= 1) { input.sleepSeconds = seconds; enabled = data[3] != 0; }
  }
  initHaptics(); ready = true;
}
extern "C" bool powerDisplaySleeping() { return ready && input.sleeping; }
extern "C" bool powerTouchInput(bool pressed)
{
  if (!ready) return pressed;
  bool wasSleeping = input.sleeping;
  bool result = powerPolicyTouch(input, pressed, millis());
  if (wasSleeping && !input.sleeping) setSleeping(false);
  return result;
}
bool powerKnobInput()
{
  bool wasSleeping = input.sleeping;
  bool result = powerPolicyKnob(input, millis());
  if (wasSleeping && !input.sleeping) setSleeping(false);
  return result;
}
static int batteryPercent=-1, batteryMv, warnedBand;
static bool externalPower;
static void sampleBattery()
{
  static uint32_t sampledAt;
  static bool sampled;
  static int filteredMv;
  static lv_obj_t *icon;
  const uint32_t now=millis();
  if(sampled && now-sampledAt<3000)return;
  if(!sampled)analogSetPinAttenuation(1,ADC_11db);
  sampled=true;sampledAt=now;
  // Waveshare ADC1_CH0 on GPIO1 measures the supply through a 1:1 divider.
  int samples[5];
  for(int i=0;i<5;i++){
    samples[i]=2*analogReadMilliVolts(1);
    for(int j=i;j>0 && samples[j]<samples[j-1];j--){int t=samples[j];samples[j]=samples[j-1];samples[j-1]=t;}
  }
  batteryMv=samples[2];
  const bool usb=batteryMv>(externalPower ? 4300 : 4350) && batteryMv<5600;
  if(usb || batteryMv<2500 || batteryMv>5500)filteredMv=0;
  else filteredMv=filteredMv ? (filteredMv*3+batteryMv+2)/4 : batteryMv;
  const int percent=filteredMv ? batteryEstimate(filteredMv) : -1;
  if(usb || percent>=22)warnedBand=0;
  if(percent>=0 && batteryWarningBand(percent)>warnedBand &&
     (!effectPlayed || now-effectAt>=60)){
    warnedBand=batteryWarningBand(percent);
    powerHaptic(14);
  }
  if(percent==batteryPercent && usb==externalPower)return;
  batteryPercent=percent;externalPower=usb;changed=true;

}
void powerLoop(bool inhibited)
{
  if (!ready) return;
  sampleBattery();
  if (inhibited) { input.lastInput = millis(); if (input.sleeping) setSleeping(false); }
  if (powerIdleDue(input, millis(), inhibited)) setSleeping(true);
}
void powerSetBrightness(int brightness)
{
  savedBrightness = brightness; input.lastInput = millis();
  if (input.sleeping) setSleeping(false);
  else setUpdutySubdivide((brightness * 255 + 50) / 100);
}
int powerBrightness() { return savedBrightness; }
int powerReceive(cJSON *message)
{
  auto *type = cJSON_GetObjectItemCaseSensitive(message,"type");
  if (!cJSON_IsString(type)) return 0;
  if (!strcmp(type->valuestring,"wake"))
  { input.lastInput = millis(); if (input.sleeping) setSleeping(false); return 1; }
  if (!strcmp(type->valuestring,"haptic_test")) { powerHaptic(10); return 1; }
  if (strcmp(type->valuestring,"device_settings")) return 0;
  auto *seconds = cJSON_GetObjectItemCaseSensitive(message,"sleepSeconds");
  auto *haptics = cJSON_GetObjectItemCaseSensitive(message,"hapticsEnabled");
  if (!cJSON_IsNumber(seconds) || seconds->valuedouble != seconds->valueint || !powerTimeoutAllowed(seconds->valueint) || !cJSON_IsBool(haptics)) return -1;
  if (input.sleepSeconds == seconds->valueint && enabled == cJSON_IsTrue(haptics)) return 1;
  uint8_t data[] = {1,(uint8_t)seconds->valueint,(uint8_t)(seconds->valueint >> 8),(uint8_t)cJSON_IsTrue(haptics)};
  if (settings.putBytes("power", data, sizeof(data)) != sizeof(data)) return -1;
  input.sleepSeconds = seconds->valueint; enabled = cJSON_IsTrue(haptics);
  if (!enabled && available && !writeReg(0x0c,0)) available = false;
  if (!input.sleepSeconds && input.sleeping) { input.lastInput = millis(); setSleeping(false); }
  return 1;
}
bool powerTakeChanged() { bool result = changed; changed = false; return result; }
void powerAddState(cJSON *root)
{
  if(batteryPercent>=0)cJSON_AddNumberToObject(root,"batteryPercent",batteryPercent);
  cJSON_AddBoolToObject(root,"externalPower",externalPower);
  cJSON_AddNumberToObject(root,"sleepSeconds",input.sleepSeconds);
  cJSON_AddBoolToObject(root,"hapticsEnabled",enabled);
  cJSON_AddBoolToObject(root,"hapticsAvailable",available);
  cJSON_AddBoolToObject(root,"displaySleeping",input.sleeping);
}
void powerDiagnostics(cJSON *root)
{
  powerAddState(root);
  cJSON_AddNumberToObject(root,"batteryMillivolts",batteryMv);
  cJSON_AddNumberToObject(root,"displayPwm",ledc_get_duty(LEDC_LOW_SPEED_MODE,LEDC_CHANNEL_1));
  cJSON_AddNumberToObject(root,"lastInput",input.lastInput);
  cJSON_AddNumberToObject(root,"hapticEffectCount",effectCount);
  cJSON_AddNumberToObject(root,"hapticLastEffectAt",effectAt);
  cJSON_AddNumberToObject(root,"hapticStatus",statusRegister);
  cJSON_AddNumberToObject(root,"hapticFeedback",feedbackRegister);
  cJSON_AddNumberToObject(root,"hapticControl3",control3Register);
  cJSON_AddNumberToObject(root,"hapticMode",modeRegister);
  cJSON_AddNumberToObject(root,"hapticLibrary",libraryRegister);
  cJSON_AddBoolToObject(root,"panelControlOk",panelControlOk);
}
