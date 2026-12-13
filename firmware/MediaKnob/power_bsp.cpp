#include "power_bsp.h"
#include "power_policy.h"
#include "battery_policy.h"
#include "lcd_bsp.h"
#include "lcd_bl_pwm_bsp.h"
#include <Arduino.h>
#include <Preferences.h>
#include <driver/i2c.h>
#include <driver/ledc.h>
#include <freertos/semphr.h>
#include <driver/rtc_io.h>
#include <driver/usb_serial_jtag.h>
#include <esp_sleep.h>
#include <esp_wifi.h>
#include <WiFi.h>

static Preferences settings;
static PowerInputPolicy input = {};
static bool ready, enabled = true, available, changed;
static int savedBrightness = 78;
static uint32_t effectAt, effectCount;
static HapticCue lastCue = HapticCue::Tap;
static uint8_t statusRegister, feedbackRegister, control2Register, control3Register, modeRegister, libraryRegister;
static bool effectPlayed, panelControlOk;
static bool bootDisplayRevealed;
static constexpr gpio_num_t touchInterrupt = GPIO_NUM_9, encoderRight = GPIO_NUM_8, encoderLeft = GPIO_NUM_7;
static esp_sleep_wakeup_cause_t wakeCause;
static RTC_DATA_ATTR uint32_t lastDeepIdleMs;
static uint32_t batterySince;
static bool batteryPresent;
static uint32_t supplyCalibration;
static unsigned supplyDisagreements;
static uint32_t bootFadeAt, bootBacklightOnUs, bootFadeDoneUs;
static constexpr uint32_t bootFadeDurationMs = 180;
static constexpr uint32_t bootHapticLimitMs = 3000, bootHapticSampleMs = 1000;
static constexpr uint8_t hapticModeReg = 0x01, hapticRtpReg = 0x02;
static constexpr uint8_t hapticFeedbackReg = 0x1a, hapticControl2Reg = 0x1c, hapticControl3Reg = 0x1d;
static constexpr uint8_t hapticLraPeriodReg = 0x22;
static constexpr uint8_t hapticLibraryReg = 0x03, hapticLraLibrary = 6, hapticGoReg = 0x0c;
static constexpr uint8_t hapticRtpMode = 0x05, hapticRtpUnsigned = 0x08, hapticFullScale = 0xff;
static constexpr uint8_t hapticSelectLra = 0x80, hapticBidirectional = 0x80, hapticLraOpenLoop = 0x01, hapticErmOpenLoop = 0x20;
static StaticSemaphore_t bootHapticMutexBuffer;
static SemaphoreHandle_t bootHapticMutex;
static bool bootHapticActive;
static uint32_t bootHapticFirstUs, bootHapticStopUs;
static bool bootHapticHeldFullScale, bootHapticReturnedToIdle;
static uint8_t bootHapticEarlyResonancePeriod, bootHapticResonancePeriod, bootHapticDriverStatus;
static TickType_t busTimeout() { return pdMS_TO_TICKS(5) ? pdMS_TO_TICKS(5) : 1; }
static bool readReg(uint8_t reg, uint8_t &value)
{ return i2c_master_write_read_device(I2C_NUM_0, 0x5a, &reg, 1, &value, 1, busTimeout()) == ESP_OK; }
static bool writeReg(uint8_t reg, uint8_t value)
{ uint8_t data[] = {reg,value}; return i2c_master_write_to_device(I2C_NUM_0, 0x5a, data, sizeof(data), busTimeout()) == ESP_OK; }
static void initHaptics()
{
  // Touch_Init already owns legacy I2C0 SDA11/SCL12; never install another bus.
  if (!readReg(0x00, statusRegister)) return;
  uint8_t id = statusRegister >> 5;
  if (id != 3 && id != 4 && id != 6 && id != 7) return;
  if (!readReg(hapticFeedbackReg,feedbackRegister) || !readReg(hapticControl2Reg,control2Register) ||
      !readReg(hapticControl3Reg,control3Register)) return;
  const uint8_t openLoopBits = hapticLraOpenLoop | hapticErmOpenLoop;
  const uint8_t config[][2] = {{0x0c,0},{0x01,0},{0x02,0},{0x04,0},{0x05,0},{0x0d,0},{0x0e,0},{0x0f,0},{0x10,0},{0x13,0x64},
    {hapticFeedbackReg,(uint8_t)(feedbackRegister | hapticSelectLra)},
    {hapticControl2Reg,(uint8_t)(control2Register | hapticBidirectional)},
    {hapticControl3Reg,(uint8_t)(control3Register & ~(openLoopBits | hapticRtpUnsigned))},
    {hapticLibraryReg,hapticLraLibrary}};
  for (const auto &entry : config) if (!writeReg(entry[0], entry[1])) return;
  if (!readReg(0x1a, feedbackRegister) || !readReg(0x1d, control3Register) ||
      !readReg(hapticControl2Reg,control2Register) || !readReg(0x01, modeRegister) || !readReg(0x03, libraryRegister)) return;
  available = (feedbackRegister & hapticSelectLra) && (control2Register & hapticBidirectional) &&
    !(control3Register & (openLoopBits | hapticRtpUnsigned)) && modeRegister == 0 && libraryRegister == hapticLraLibrary;
}
static bool playHaptic(uint8_t effect)
{
  uint8_t waveform[] = {0x04,effect,0};
  return i2c_master_write_to_device(I2C_NUM_0, 0x5a, waveform, sizeof(waveform), busTimeout()) == ESP_OK &&
    writeReg(hapticGoReg, 1);
}
static bool startBootHaptics()
{
  // Waveshare's actuator is wired to LRA_P/LRA_N. Select closed-loop
  // resonance tracking and keep the board's rated voltage and clamp.
  return writeReg(hapticFeedbackReg,feedbackRegister | hapticSelectLra) &&
    writeReg(hapticControl2Reg,control2Register & ~hapticBidirectional) &&
    writeReg(hapticControl3Reg,(control3Register & ~hapticLraOpenLoop) | hapticRtpUnsigned) &&
    writeReg(hapticRtpReg,0) && writeReg(hapticModeReg,hapticRtpMode) &&
    writeReg(hapticRtpReg,hapticFullScale);
}
static void endBootHapticsLocked()
{
  if (!bootHapticActive) return;
  uint8_t mode, amplitude;
  const bool fullScale = readReg(hapticModeReg,mode) && mode == hapticRtpMode &&
    readReg(hapticRtpReg,amplitude) && amplitude == hapticFullScale;
  if (fullScale) {
    readReg(hapticLraPeriodReg,bootHapticResonancePeriod);
    readReg(0x00,bootHapticDriverStatus);
  }
  const bool resetInput = writeReg(hapticRtpReg,0) || writeReg(hapticRtpReg,0);
  const bool restoredMode = writeReg(hapticModeReg,0) || writeReg(hapticModeReg,0);
  if (resetInput && restoredMode) {
    bootHapticActive = false;
    bootHapticHeldFullScale = fullScale;
    const bool feedbackRestored = writeReg(hapticFeedbackReg,feedbackRegister);
    const bool control2Restored = writeReg(hapticControl2Reg,control2Register);
    const bool control3Restored = writeReg(hapticControl3Reg,control3Register);
    bootHapticReturnedToIdle = feedbackRestored && control2Restored && control3Restored &&
      readReg(hapticModeReg,mode) && mode == 0 &&
      readReg(hapticRtpReg,amplitude) && amplitude == 0;
    bootHapticStopUs = (uint32_t)esp_timer_get_time();
  }
}
static void stopBootHaptics()
{
  if (!bootHapticMutex) return;
  xSemaphoreTake(bootHapticMutex,portMAX_DELAY);
  endBootHapticsLocked();
  xSemaphoreGive(bootHapticMutex);
}
static void bootHapticsTask(void *)
{
  xSemaphoreTake(bootHapticMutex,portMAX_DELAY);
  if (bootHapticActive) {
    if (startBootHaptics()) bootHapticFirstUs = (uint32_t)esp_timer_get_time();
    else endBootHapticsLocked();
  }
  const bool active = bootHapticActive;
  xSemaphoreGive(bootHapticMutex);
  if (active) {
    TickType_t started = xTaskGetTickCount();
    vTaskDelayUntil(&started,pdMS_TO_TICKS(bootHapticSampleMs));
    xSemaphoreTake(bootHapticMutex,portMAX_DELAY);
    if (bootHapticActive && bootHapticFirstUs) readReg(hapticLraPeriodReg,bootHapticEarlyResonancePeriod);
    xSemaphoreGive(bootHapticMutex);
    vTaskDelayUntil(&started,pdMS_TO_TICKS(bootHapticLimitMs-bootHapticSampleMs));
    stopBootHaptics();
  }
  vTaskDelete(nullptr);
}
void powerHaptic(HapticCue cue)
{
  const uint32_t minGap = (cue == HapticCue::Ring || lastCue == HapticCue::Ring) ? 80 : 60;
  if (!ready || !bootDisplayRevealed || !enabled || !available || (effectPlayed && (uint32_t)(millis() - effectAt) < minGap)) return;
  uint8_t go;
  if (!readReg(hapticGoReg,go)) { available = false; changed = true; return; }
  if (go & 1) return;
  if (!playHaptic(static_cast<uint8_t>(cue))) { available = false; changed = true; return; }
  lastCue = cue; effectAt = millis(); effectCount++; effectPlayed = true;
}
static void setSleeping(bool sleeping)
{
  input.sleeping = sleeping;
  WiFi.setSleep(sleeping && batteryPresent);
  if (sleeping) setUpdutySubdivide(0);
  panelControlOk = bootDisplayRevealed && lcd_set_display_sleep(sleeping);
  if (!sleeping)
  {
    if (bootFadeDoneUs) setUpdutySubdivide((savedBrightness * 255 + 50) / 100);
    lv_obj_invalidate(lv_scr_act());
  }
  changed = true;
}
static void revealBootDisplay()
{
  if (bootFadeDoneUs || input.sleeping) return;
  if (!bootDisplayRevealed) {
    if (!lcd_reveal_boot_frame()) return;
    stopBootHaptics();
    bootDisplayRevealed = panelControlOk = true;
    input.lastInput = bootFadeAt = millis();
  }
  const uint32_t elapsed = min((uint32_t)(millis() - bootFadeAt),bootFadeDurationMs);
  const uint32_t target = (savedBrightness * 255 + 50) / 100;
  const uint16_t duty = (target * elapsed) / bootFadeDurationMs;
  setUpdutySubdivide(duty);
  if (duty && !bootBacklightOnUs) bootBacklightOnUs = (uint32_t)esp_timer_get_time();
  if (elapsed == bootFadeDurationMs) bootFadeDoneUs = (uint32_t)esp_timer_get_time();
}
void powerBlankForRestart()
{
  stopBootHaptics();
  setUpdutySubdivide(0);
  lcd_set_display_sleep(true);
}
void powerBegin(int brightness)
{
  wakeCause = esp_sleep_get_wakeup_cause();
  bool wokeFromInput = wakeCause == ESP_SLEEP_WAKEUP_EXT0 || wakeCause == ESP_SLEEP_WAKEUP_EXT1;
  if (wokeFromInput) {
    rtc_gpio_deinit(touchInterrupt);
    rtc_gpio_deinit(encoderRight);
    rtc_gpio_deinit(encoderLeft);
    input.swallowTouch = true;
    input.swallowKnob = true;
  }
  pinMode(touchInterrupt, INPUT_PULLUP);
  savedBrightness = brightness; input.lastInput = millis(); input.sleepSeconds = 30;
  settings.begin("display", false);
  supplyCalibration = settings.getUInt("supplyCal", 0);
  uint8_t data[4];
  if (settings.getBytesLength("power") == sizeof(data) && settings.getBytes("power", data, sizeof(data)) == sizeof(data) && data[0] == 1)
  {
    int seconds = data[1] | (data[2] << 8);
    if (powerTimeoutAllowed(seconds) && data[3] <= 1) { input.sleepSeconds = seconds; enabled = data[3] != 0; }
  }
  initHaptics(); ready = true;
  if (!wokeFromInput && enabled && available) {
    bootHapticMutex = xSemaphoreCreateMutexStatic(&bootHapticMutexBuffer);
    if (bootHapticMutex) {
      bootHapticActive = true;
      if (xTaskCreate(bootHapticsTask,"boot-haptics",2048,nullptr,2,nullptr) != pdPASS)
        bootHapticActive = false;
    }
  }
}
extern "C" bool powerDisplaySleeping() { return ready && input.sleeping; }
void powerEncoderReady() { input.lastKnob = millis(); }
void powerShowWakeFrame()
{
  if (wakeCause != ESP_SLEEP_WAKEUP_EXT0 && wakeCause != ESP_SLEEP_WAKEUP_EXT1) return;
  lv_obj_t *screen = lv_scr_act();
  lv_obj_set_style_bg_color(screen, lv_color_hex(0x09090B), 0);
  lv_obj_t *mark = lv_label_create(screen);
  lv_label_set_text(mark, LV_SYMBOL_POWER);
  lv_obj_set_style_text_color(mark, lv_color_hex(0x93C5FD), 0);
  lv_obj_center(mark);
  if (lcd_reveal_boot_frame()) {
    bootDisplayRevealed = panelControlOk = true;
    setUpdutySubdivide((savedBrightness * 255 + 50) / 100);
    bootBacklightOnUs = bootFadeDoneUs = (uint32_t)esp_timer_get_time();
  }
  lv_obj_del(mark);
}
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
bool powerCalibrateSupply(int cellMv, int cableMv)
{
  if (cellMv < 2500 || cellMv > 4300 || cableMv > 5500 || cableMv < cellMv + 300) return false;
  const uint32_t packed = (uint32_t)cellMv << 16 | (uint32_t)cableMv;
  if (packed != supplyCalibration && settings.putUInt("supplyCal", packed) != sizeof(packed)) return false;
  supplyCalibration = packed;
  supplyDisagreements = 0;
  return true;
}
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
  const int cellRef = supplyCalibration >> 16, cableRef = supplyCalibration & 0xffff;
  const int threshold = supplyCalibration ? cellRef + (cableRef - cellRef) * (externalPower ? 40 : 65) / 100
                                          : (externalPower ? 4300 : 4350);
  const bool host = usb_serial_jtag_is_connected();
  const bool candidate = host || (batteryMv > threshold && batteryMv < 5600);
  if (candidate != externalPower) ++supplyDisagreements;
  else supplyDisagreements = 0;
  const bool usb = host || (supplyDisagreements >= 2 ? candidate : externalPower);
  if (usb != externalPower) supplyDisagreements = 0;
  const bool onCell = !usb && batteryMv >= 2500 && batteryMv <= 4300;
  if (onCell && !batteryPresent) batterySince = now;
  batteryPresent = onCell;
  if(usb || batteryMv<2500 || batteryMv>5500)filteredMv=0;
  else filteredMv=filteredMv ? (filteredMv*3+batteryMv+2)/4 : batteryMv;
  const int percent=filteredMv ? batteryEstimate(filteredMv) : -1;
  if(usb || percent>=22)warnedBand=0;
  if(percent>=0 && batteryWarningBand(percent)>warnedBand &&
     (!effectPlayed || now-effectAt>=60)){
    warnedBand=batteryWarningBand(percent);
    powerHaptic(HapticCue::Warning);
  }
  if(percent==batteryPercent && usb==externalPower)return;
  if (usb != externalPower) {
    input.lastInput = now;
    if (input.sleeping) setSleeping(false);
  }
  batteryPercent=percent;externalPower=usb;changed=true;

}
static void enterBatterySleep()
{
  // Each direction has its own active-low contact with a board pull-up.
  if (!gpio_get_level(encoderRight) || !gpio_get_level(encoderLeft)) return;
  const int touchIdle = gpio_get_level(touchInterrupt);
  if (esp_sleep_enable_ext0_wakeup(touchInterrupt, !touchIdle) != ESP_OK ||
      esp_sleep_enable_ext1_wakeup_io((1ULL << encoderRight) | (1ULL << encoderLeft), ESP_EXT1_WAKEUP_ANY_LOW) != ESP_OK) return;
  rtc_gpio_pullup_en(touchInterrupt);
  if (available) writeReg(hapticModeReg, 0x40); // DRV2605 standby
  lastDeepIdleMs = millis() - input.lastInput;
  WiFi.mode(WIFI_OFF);
  esp_deep_sleep_start();
}
void powerLoop(bool inhibited)
{
  if (!ready) return;
  revealBootDisplay();
  sampleBattery();
  const bool keepAwake = inhibited || (!externalPower && !batteryPresent);
  if (keepAwake) { input.lastInput = millis(); if (input.sleeping) setSleeping(false); }
  if (powerIdleDue(input, millis(), keepAwake, externalPower)) setSleeping(true);
  const uint32_t now = millis();
  if (!inhibited && input.sleeping && !input.touchActive && batteryPresent &&
      now - batterySince >= 300000U && now - input.lastInput >= 300000U)
    enterBatterySleep();
}
void powerSetBrightness(int brightness)
{
  savedBrightness = brightness; input.lastInput = millis();
  if (input.sleeping) setSleeping(false);
  else if (bootFadeDoneUs) setUpdutySubdivide((brightness * 255 + 50) / 100);
}
int powerBrightness() { return savedBrightness; }
int powerReceive(cJSON *message)
{
  auto *type = cJSON_GetObjectItemCaseSensitive(message,"type");
  if (!cJSON_IsString(type)) return 0;
  if (!strcmp(type->valuestring,"wake"))
  { input.lastInput = millis(); if (input.sleeping) setSleeping(false); return 1; }
  if (!strcmp(type->valuestring,"haptic_test")) { powerHaptic(); return 1; }
  if (strcmp(type->valuestring,"device_settings")) return 0;
  auto *seconds = cJSON_GetObjectItemCaseSensitive(message,"sleepSeconds");
  auto *haptics = cJSON_GetObjectItemCaseSensitive(message,"hapticsEnabled");
  if (!cJSON_IsNumber(seconds) || seconds->valuedouble != seconds->valueint || !powerTimeoutAllowed(seconds->valueint) || !cJSON_IsBool(haptics)) return -1;
  if (input.sleepSeconds == seconds->valueint && enabled == cJSON_IsTrue(haptics)) return 1;
  uint8_t data[] = {1,(uint8_t)seconds->valueint,(uint8_t)(seconds->valueint >> 8),(uint8_t)cJSON_IsTrue(haptics)};
  if (settings.putBytes("power", data, sizeof(data)) != sizeof(data)) return -1;
  input.sleepSeconds = seconds->valueint; enabled = cJSON_IsTrue(haptics);
  if (!enabled) {
    stopBootHaptics();
    if (available && !writeReg(0x0c,0)) available = false;
  }
  if (!externalPower && !input.sleepSeconds && input.sleeping) { input.lastInput = millis(); setSleeping(false); }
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
  cJSON_AddBoolToObject(root,"usbHostDetected",usb_serial_jtag_is_connected());
  cJSON_AddNumberToObject(root,"supplyCellRefMv",supplyCalibration >> 16);
  cJSON_AddNumberToObject(root,"supplyCableRefMv",supplyCalibration & 0xffff);
  wifi_ps_type_t wifiPs;
  if (esp_wifi_get_ps(&wifiPs) == ESP_OK) cJSON_AddBoolToObject(root,"wifiPowerSave",wifiPs != WIFI_PS_NONE);
  cJSON_AddStringToObject(root,"wakeSource",wakeCause == ESP_SLEEP_WAKEUP_EXT0 ? "touch" :
    wakeCause == ESP_SLEEP_WAKEUP_EXT1 ? "encoder" : "startup");
  cJSON_AddNumberToObject(root,"lastDeepIdleMs",lastDeepIdleMs);
  cJSON_AddNumberToObject(root,"displayPwm",ledc_get_duty(LEDC_LOW_SPEED_MODE,LEDC_CHANNEL_1));
  cJSON_AddNumberToObject(root,"bootBacklightOnUs",bootBacklightOnUs);
  cJSON_AddNumberToObject(root,"bootFadeDoneUs",bootFadeDoneUs);
  if (bootHapticMutex) {
    xSemaphoreTake(bootHapticMutex,portMAX_DELAY);
    const uint32_t first = bootHapticFirstUs, stopped = bootHapticStopUs;
    const bool fullScale = bootHapticHeldFullScale, idle = bootHapticReturnedToIdle;
    const uint8_t earlyPeriod = bootHapticEarlyResonancePeriod, period = bootHapticResonancePeriod, status = bootHapticDriverStatus;
    xSemaphoreGive(bootHapticMutex);
    cJSON_AddNumberToObject(root,"bootHapticRtpAmplitude",hapticFullScale);
    cJSON_AddNumberToObject(root,"bootHapticLraPeriodEarly",earlyPeriod);
    cJSON_AddNumberToObject(root,"bootHapticLraPeriod",period);
    cJSON_AddNumberToObject(root,"bootHapticDriverStatus",status);
    cJSON_AddNumberToObject(root,"bootHapticFirstUs",first);
    cJSON_AddNumberToObject(root,"bootHapticStopUs",stopped);
    cJSON_AddBoolToObject(root,"bootHapticHeldFullScale",fullScale);
    cJSON_AddBoolToObject(root,"bootHapticReturnedToIdle",idle);
  }
  cJSON_AddNumberToObject(root,"lastInput",input.lastInput);
  cJSON_AddNumberToObject(root,"hapticEffectCount",effectCount);
  cJSON_AddNumberToObject(root,"hapticLastEffect",effectPlayed ? static_cast<uint8_t>(lastCue) : 0);
  cJSON_AddNumberToObject(root,"hapticControl2",control2Register);
  cJSON_AddNumberToObject(root,"hapticLastEffectAt",effectAt);
  uint8_t go;
  if (available && readReg(hapticGoReg,go)) cJSON_AddBoolToObject(root,"hapticBusy",go & 1);
  cJSON_AddNumberToObject(root,"hapticStatus",statusRegister);
  cJSON_AddNumberToObject(root,"hapticFeedback",feedbackRegister);
  cJSON_AddNumberToObject(root,"hapticControl3",control3Register);
  cJSON_AddNumberToObject(root,"hapticMode",modeRegister);
  cJSON_AddNumberToObject(root,"hapticLibrary",libraryRegister);
  cJSON_AddBoolToObject(root,"panelControlOk",panelControlOk);
}
