#include "widget_bsp.h"
#include "widget_mqtt.h"
#include "widget_alice.h"
#include "honeycomb.h"
#include "widget_codec.h"
#include "widget_pending.h"
#include "power_bsp.h"
#include "ui_motion.h"
#include "widget_icons.h"
#include "network_bsp.h"
#include <FFat.h>
#include <Preferences.h>
#include <esp_heap_caps.h>
#include <esp_partition.h>
#include <mbedtls/base64.h>
#include <mbedtls/sha256.h>
#include <math.h>

LV_FONT_DECLARE(media_font_18);
LV_FONT_DECLARE(overview_font_16);
LV_FONT_DECLARE(overview_font_22);
static const size_t ProfileLimit = 128 * 1024;
static Preferences store;
static WidgetProfile *profile;
static char profileHash[17] = "";
static char *profileJson;
static uint32_t generation = 1;
static bool available[WidgetCardLimit], brokerConnected, profilePersisted, codecVerified;
static double values[WidgetCardLimit];
static double rememberedBrightness[WidgetCardLimit];
static WidgetPendingTarget pendingTargets[WidgetCardLimit];
static int8_t toggleStates[WidgetCardLimit];
static int activeCard = -1, groupCard = -1, selection;
static int entries[WidgetCardLimit], entryCount;
static bool launcherOpen;
static lv_obj_t *overlay, *content, *heading, *caption, *readout, *hint, *symbol, *leafArc;
static constexpr int SymbolSize = 200, GlyphScale = 2, SymbolBorder = 1;
static constexpr int GlyphCanvasSize = SymbolSize - 2 * SymbolBorder;
static lv_point_t scaledPoints[8][20];
static const char *lightVisualState = "category";
static int glyphStrokeSlot, glyphOffsetX, glyphOffsetY;
static char *transferBytes;
static size_t transferSize, transferred;
static char transferHash[17], transferId[33];
static bool transferWifi;
static uint32_t transferAt;
static const char *defaultJson = R"JSON({"v":1,"room":"Комната","start":"media","cards":[{"id":"media","parent":"","kind":"media","name":"Мультимедиа","icon":"music","device":"","control":"","min":0,"max":100,"step":1,"unit":"%"},{"id":"lighting","parent":"","kind":"group","name":"Освещение","icon":"light","device":"","control":"","min":0,"max":100,"step":1,"unit":"%"},{"id":"climate","parent":"","kind":"group","name":"Климат","icon":"thermometer","device":"","control":"","min":0,"max":100,"step":1,"unit":""}],"broker":{"host":"","port":1883,"username":"","password":""}})JSON";

static const cJSON *field(const cJSON *root, const char *key)
{ return cJSON_GetObjectItemCaseSensitive(root, key); }
static const char *text(const cJSON *root, const char *key)
{ const auto *item = field(root, key); return cJSON_IsString(item) && item->valuestring ? item->valuestring : nullptr; }
static const char *optionalText(const cJSON *root, const char *key, const char *fallback)
{ return field(root, key) ? text(root, key) : fallback; }
static bool utf8(const char *s, size_t low, size_t high, bool binding = false, bool controls = false, bool host = false)
{
  if (!s) return false;
  size_t length = strlen(s);
  if (length < low || length > high) return false;
  size_t utf16Length = 0;
  const auto *p = (const unsigned char *)s;
  for (size_t i = 0; i < length;)
  {
    uint32_t cp = p[i++]; int more = 0; uint32_t minimum = 0;
    if (cp >= 0x80)
    {
      if (cp >= 0xc2 && cp <= 0xdf) { more = 1; cp &= 31; minimum = 0x80; }
      else if (cp >= 0xe0 && cp <= 0xef) { more = 2; cp &= 15; minimum = 0x800; }
      else if (cp >= 0xf0 && cp <= 0xf4) { more = 3; cp &= 7; minimum = 0x10000; }
      else return false;
      while (more--)
      { if (i >= length || (p[i] & 0xc0) != 0x80) return false; cp = (cp << 6) | (p[i++] & 63); }
      if (cp < minimum || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff)) return false;
    }
    if (!controls && (cp < 32 || (cp >= 127 && cp <= 159))) return false;
    if (host)
    {
      utf16Length += cp > 0xffff ? 2 : 1;
      if (utf16Length > 253 || cp == 0xa0 || cp == 0x1680 || (cp >= 0x2000 && cp <= 0x200a) ||
          cp == 0x2028 || cp == 0x2029 || cp == 0x202f || cp == 0x205f || cp == 0x3000) return false;
    }
    if (binding && (cp == '/' || cp == '+' || cp == '#')) return false;
  }
  return true;
}
static bool identifier(const char *s, bool empty = false)
{
  if (!s || strlen(s) > 24 || (!empty && !s[0])) return false;
  for (; *s; s++) if (!( (*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') ||
                          (*s >= '0' && *s <= '9') || *s == '_' || *s == '-')) return false;
  return true;
}
static bool aliceIdentifier(const char *s, size_t limit, bool empty = false)
{
  return s && (*s || empty) && strlen(s) <= limit &&
         strspn(s, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_") == strlen(s);
}
static bool parseAliceCommand(const cJSON *command, AliceTapCommand &out)
{
  const char *type = text(command, "type"), *instance = text(command, "instance");
  const auto *value = field(command, "value");
  if (!cJSON_IsObject(command) || !type || !aliceIdentifier(instance, 32)) return false;
  bool valid = false;
  if (!strcmp(type, "on_off")) valid = !strcmp(instance, "on") && cJSON_IsBool(value);
  else if (!strcmp(type, "toggle")) valid = cJSON_IsBool(value);
  else if (!strcmp(type, "range")) valid = cJSON_IsNumber(value) && isfinite(value->valuedouble);
  else if (!strcmp(type, "mode")) valid = cJSON_IsString(value) && aliceIdentifier(value->valuestring, 64);
  else if (!strcmp(type, "color_setting")) {
    if (!strcmp(instance, "scene")) valid = cJSON_IsString(value) && aliceIdentifier(value->valuestring, 64);
    else if (!strcmp(instance, "hsv")) {
      auto component = [&](const char *key, double maximum) {
        const auto *n = field(value, key);
        return cJSON_IsNumber(n) && n->valuedouble >= 0 && n->valuedouble <= maximum;
      };
      valid = cJSON_IsObject(value) && cJSON_GetArraySize(value) == 3 &&
              component("h", 360) && component("s", 100) && component("v", 100);
    } else if (cJSON_IsNumber(value) && isfinite(value->valuedouble) && trunc(value->valuedouble) == value->valuedouble) {
      valid = (!strcmp(instance, "rgb") && value->valuedouble >= 0 && value->valuedouble <= 16777215) ||
              (!strcmp(instance, "temperature_k") && value->valuedouble > 0);
    }
  }
  if (!valid || !cJSON_PrintPreallocated(const_cast<cJSON *>(value), out.valueJson, sizeof(out.valueJson), false)) return false;
  strlcpy(out.type, type, sizeof(out.type));
  strlcpy(out.instance, instance, sizeof(out.instance));
  return true;
}
static bool parseAliceProperty(const cJSON *property, AliceProperty &out)
{
  const char *type = text(property, "type"), *instance = text(property, "instance");
  const char *unit = optionalText(property, "unit", "");
  const bool validInstance = instance && *instance && strlen(instance) <= 32 &&
      strspn(instance, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_.") == strlen(instance);
  if (!cJSON_IsObject(property) || !type || (strcmp(type, "float") && strcmp(type, "event")) ||
      !validInstance || !utf8(unit, 0, sizeof(out.unit)-1)) return false;
  strlcpy(out.type, type, sizeof(out.type));
  strlcpy(out.instance, instance, sizeof(out.instance));
  strlcpy(out.unit, unit, sizeof(out.unit));
  return true;
}
static int findCard(const WidgetProfile &p, const char *id)
{ for (int i = 0; i < p.count; i++) if (!strcmp(p.cards[i].id, id)) return i; return -1; }
static bool number(const cJSON *root, const char *key, double fallback, double &result)
{
  const auto *item = field(root, key);
  if (!item) { result = fallback; return true; }
  if (!cJSON_IsNumber(item) || !isfinite(item->valuedouble)) return false;
  result = item->valuedouble; return true;
}
static bool percent(const cJSON *root, const char *key, double &result)
{
  return number(root, key, 0, result) && (!field(root, key) || (result >= 0.01 && result <= 100));
}
template <size_t N>
static bool mqttText(const cJSON *root, const char *key, char (&destination)[N], const char *fallback, bool topic)
{
  const char *value = optionalText(root, key, fallback);
  if (!utf8(value, 0, N - 1, false, !topic) || (topic && strpbrk(value, "+#"))) return false;
  strlcpy(destination, value, N);
  return true;
}
// Each pair of letters encodes a point on the 0..48 icon grid.
static bool parseArt(const char *text, ImportedGlyph &art)
{
  if(!text)return false;
  auto &g=art.glyph;
  g.count=0;g.minX=g.minY=48;g.maxX=g.maxY=0;
  while(*text){
    if(g.count==8)return false;
    int line=g.count++, n=0;
    while(*text && *text!='.'){
      if(n==20 || text[0]<'A'||text[0]>'q'||text[1]<'A'||text[1]>'q')return false;
      uint8_t x=*text++-'A',y=*text++-'A';
      art.coords[line][2*n]=x;art.coords[line][2*n+1]=y;n++;
      g.minX=min(g.minX,x);g.maxX=max(g.maxX,x);
      g.minY=min(g.minY,y);g.maxY=max(g.maxY,y);
    }
    if(n<2)return false;
    art.lines[line].count=n;
    if(*text && !*++text)return false;
  }
  return true;
}
static void bindArt(ImportedGlyph &art,const char *id)
{
  art.glyph.id=id;art.glyph.strokes=art.lines;
  for(int i=0;i<art.glyph.count;i++)art.lines[i].points=art.coords[i];
}
static bool parseMqtt(const cJSON *root, WidgetCard &card)
{
  if (!root) return true;
  if (!cJSON_IsObject(root) || card.kind == WidgetKind::Group || card.kind == WidgetKind::Media) return false;
  auto &mqtt = card.mqtt;
  mqtt.custom = true;
  mqtt.commandState=cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root,"commandState"));
  const char *mode = optionalText(root, "tapMode", "none");
  if (!mode) return false;
  if (!strcmp(mode, "none")) mqtt.tap = WidgetTapMode::None;
  else if (!strcmp(mode, "toggle")) mqtt.tap = WidgetTapMode::Toggle;
  else if (!strcmp(mode, "action")) mqtt.tap = WidgetTapMode::Action;
  else if (!strcmp(mode, "range")) mqtt.tap = WidgetTapMode::Range;
  else return false;
  if (!mqttText(root, "rangeState", mqtt.rangeState, "", true) ||
      !mqttText(root, "rangeCommand", mqtt.rangeCommand, "", true) ||
      !mqttText(root, "tapState", mqtt.tapState, "", true) ||
      !mqttText(root, "onTopic", mqtt.onTopic, "", true) ||
      !mqttText(root, "offTopic", mqtt.offTopic, "", true) ||
      !mqttText(root, "holdTopic", mqtt.holdTopic, "", true) ||
      !mqttText(root, "holdPayload", mqtt.holdPayload, "1", false) ||
      !mqttText(root, "onPayload", mqtt.onPayload, "1", false) ||
      !mqttText(root, "offPayload", mqtt.offPayload, "0", false) ||
      !mqttText(root, "onState", mqtt.onState, "1", false) ||
      !mqttText(root, "offState", mqtt.offState, "0", false) ||
      !number(root, "quantum", 0, mqtt.quantum) || mqtt.quantum < 0 || mqtt.quantum > card.maximum - card.minimum)
    return false;
  const char *control=optionalText(root,"controlType","");
  if(!control || (*control && strcmp(control,"switch") && strcmp(control,"range")))return false;
  mqtt.switchOnly=!strcmp(control,"switch") || (!*control && mqtt.tap==WidgetTapMode::Toggle && !mqtt.rangeState[0] && !mqtt.rangeCommand[0]);
  if(mqtt.switchOnly && mqtt.tap==WidgetTapMode::Range)return false;
  if (!mqtt.switchOnly && mqtt.rangeCommand[0] && !mqtt.rangeState[0]) return false;
  if ((mqtt.tap == WidgetTapMode::Toggle || mqtt.tap == WidgetTapMode::Action) && !mqtt.onTopic[0]) return false;
  return mqtt.tap != WidgetTapMode::Toggle || mqtt.commandState || (mqtt.tapState[0] && strcmp(mqtt.onState, mqtt.offState));
}
static bool uniqueProperties(const cJSON *node)
{
  if (cJSON_IsObject(node))
    for (auto *a = node->child; a; a = a->next)
      for (auto *b = a->next; b; b = b->next)
        if (a->string && b->string && !strcmp(a->string, b->string)) return false;
  for (auto *child = node->child; child; child = child->next) if (!uniqueProperties(child)) return false;
  return true;
}
static bool validate(const char *json, size_t size, WidgetProfile &out)
{
  // Require the full envelope, no embedded NUL or trailing JSON values.
  if (!size || size > ProfileLimit || memchr(json, 0, size) || !utf8(json, 1, ProfileLimit, false, true)) return false;
  // Bound cJSON recursion before parsing and reject NUL escapes, which cannot
  // be represented faithfully by its string API or the MQTT C-string API.
  bool quoted = false; int nesting = 0;
  for (size_t i = 0; i < size; i++)
  {
    if (quoted && json[i] == '\\')
    {
      if (i + 5 < size && json[i + 1] == 'u' && !memcmp(json + i + 2, "0000", 4)) return false;
      i++; continue;
    }
    if (json[i] == '"') quoted = !quoted;
    if (!quoted && (json[i] == '{' || json[i] == '[') && ++nesting > 16) return false;
    if (!quoted && (json[i] == '}' || json[i] == ']')) nesting--;
  }
  const char *end = nullptr;
  cJSON *root = cJSON_ParseWithLengthOpts(json, size + 1, &end, true);
  if (!root) return false;
  bool ok = [&]() {
    if (!cJSON_IsObject(root)) return false;
    if (!uniqueProperties(root)) return false;
    const auto *v = field(root, "v");
    if (!cJSON_IsNumber(v) || v->valuedouble != 1) return false;
    const char *room = text(root, "room"), *start = text(root, "start");
    if (!utf8(room, 1, 48) || !identifier(start)) return false;
    if (!percent(root, "encoderStepPercent", out.encoderStepPercent)) return false;
    const auto *overviewTextSize = field(root, "overviewTextSize");
    if (overviewTextSize && (!cJSON_IsNumber(overviewTextSize) ||
        (overviewTextSize->valuedouble != 16 && overviewTextSize->valuedouble != 18 && overviewTextSize->valuedouble != 22))) return false;
    out.overviewTextSize = overviewTextSize ? overviewTextSize->valueint : 18;
    strlcpy(out.room, room, sizeof(out.room)); strlcpy(out.start, start, sizeof(out.start));
    const auto *cards = field(root, "cards"), *broker = field(root, "broker");
    if (!cJSON_IsArray(cards) || cJSON_GetArraySize(cards) < 1 || cJSON_GetArraySize(cards) > WidgetCardLimit ||
        !cJSON_IsObject(broker)) return false;
    const char *credential=optionalText(broker,"aliceCredential","");
    if (!credential || strlen(credential)>1080 ||
        (*credential && (strlen(credential)<58 || strlen(credential)%2 ||
        strspn(credential,"0123456789ABCDEFabcdef")!=strlen(credential))))return false;
    strlcpy(out.aliceCredential,credential,sizeof(out.aliceCredential));
    out.count = cJSON_GetArraySize(cards);
    for (int i = 0; i < out.count; i++)
    {
      const auto *item = cJSON_GetArrayItem(cards, i);
      if (!cJSON_IsObject(item)) return false;
      const char *id = text(item, "id"), *parent = optionalText(item, "parent", ""), *name = optionalText(item, "name", "Мультимедиа"),
                 *kind = optionalText(item, "kind", "media"), *icon = optionalText(item, "icon", "music"), *device = optionalText(item, "device", ""),
                 *control = optionalText(item, "control", ""), *unit = optionalText(item, "unit", "%"), *color = optionalText(item, "color", "");
      if (!identifier(id) || !identifier(parent, true) || !utf8(name, 1, 48) || !kind ||
          !identifier(icon) || !utf8(device, 0, 96, true) || !utf8(control, 0, 96, true) ||
          !utf8(unit, 0, 48) || (!!device[0] != !!control[0])) return false;
      if (!color || (color[0] && (strlen(color) != 7 || color[0] != '#'))) return false;
      if (color[0]) for (int c = 1; c <= 6; c++) if (!isxdigit((unsigned char)color[c])) return false;
      if (!strncmp(icon, "i-", 2) && !widgetGlyphFind(icon)) return false;
      for (int j = 0; j < i; j++) if (!strcmp(out.cards[j].id, id)) return false;
      auto &card = out.cards[i];
      const char *offIcon=optionalText(item,"offIcon","");
      if(!offIcon || (*offIcon && !widgetGlyphFind(offIcon)) ||
         !parseArt(optionalText(item,"artData",""),card.customArt) ||
         !parseArt(optionalText(item,"offArtData",""),card.offArt))return false;
      strlcpy(card.offIcon,offIcon,sizeof(card.offIcon));
      const char *offColor = optionalText(item, "offColor", "#52525B");
      if (!offColor || strlen(offColor)!=7 || offColor[0]!='#' || strspn(offColor+1,"0123456789abcdefABCDEF")!=6) return false;
      card.customOffColor=cJSON_HasObjectItem(item,"offColor");
      const char *tap=optionalText(item,"mediaTap","play_pause"), *hold=optionalText(item,"mediaHold","mute");
      auto actionValid=[](const char *s){return s && (!strcmp(s,"play_pause") || !strcmp(s,"mute") || !strcmp(s,"previous") || !strcmp(s,"next") || !strcmp(s,"none"));};
      if(!actionValid(tap)||!actionValid(hold))return false;
      strlcpy(card.mediaTap,tap,sizeof(card.mediaTap));strlcpy(card.mediaHold,hold,sizeof(card.mediaHold));
      card.offColor=strtoul(offColor+1,nullptr,16);
      card.customColor = color[0] != 0; card.color = card.customColor ? strtoul(color + 1, nullptr, 16) : 0;
      if (!strcmp(kind, "group")) card.kind = WidgetKind::Group;
      else if (!strcmp(kind, "media")) card.kind = WidgetKind::Media;
      else if (!strcmp(kind, "light")) card.kind = WidgetKind::Light;
      else if (!strcmp(kind, "climate")) card.kind = WidgetKind::Climate;
      else if (!strcmp(kind, "scenario")) card.kind = WidgetKind::Scenario;
      else return false;
      strlcpy(card.id, id, sizeof(card.id)); strlcpy(card.parent, parent, sizeof(card.parent));
      strlcpy(card.name, name, sizeof(card.name)); strlcpy(card.icon, icon, sizeof(card.icon));
      strlcpy(card.device, device, sizeof(card.device)); strlcpy(card.control, control, sizeof(card.control));
      strlcpy(card.unit, unit, sizeof(card.unit));
      const auto *demo=field(item,"demoInitialOn");
      const auto *brightness=field(item,"demoBrightness");
      if (demo || brightness) {
        if (card.kind!=WidgetKind::Light || *device || *control || field(item,"mqtt") || field(item,"alice")) return false;
        if (demo && (!cJSON_IsBool(demo) || brightness)) return false;
        if (brightness && (!cJSON_IsNumber(brightness) || brightness->valuedouble < 0 || brightness->valuedouble > 100 ||
            floor(brightness->valuedouble) != brightness->valuedouble)) return false;
        card.demo = true;
        card.demoInitialOn = cJSON_IsTrue(demo);
        card.demoDimmer = brightness != nullptr;
        if (brightness) card.demoBrightness = brightness->valueint;
      }
      const auto *alice=field(item,"alice");
      if(alice){
        const char *deviceId=optionalText(alice,"deviceId",""), *range=optionalText(alice,"range","");
        const char *scenario=optionalText(alice,"holdScenario","");
        const auto *toggle=field(alice,"toggle");
        if(!cJSON_IsObject(alice) || card.kind!=WidgetKind::Light || *device || *control || field(item,"mqtt") ||
           !aliceIdentifier(deviceId,64) || !aliceIdentifier(range,32,true) || !aliceIdentifier(scenario,64,true) ||
           (field(alice,"relative") && !cJSON_IsBool(field(alice,"relative"))) ||
           (field(alice,"statusOnly") && !cJSON_IsBool(field(alice,"statusOnly"))) ||
           (field(alice,"powerButton") && !cJSON_IsBool(field(alice,"powerButton"))) ||
           (toggle && !cJSON_IsBool(toggle)))return false;
        card.alice.toggle=cJSON_IsTrue(toggle);
        card.alice.relative=cJSON_IsTrue(field(alice,"relative"));
        card.alice.statusOnly=cJSON_IsTrue(field(alice,"statusOnly"));
        card.alice.powerButton=cJSON_IsTrue(field(alice,"powerButton"));
        const auto *command=field(alice,"tapCommand"), *property=field(alice,"property");
        if((card.alice.relative && !*range) || (card.alice.powerButton && !card.alice.toggle))return false;
        if(command && (card.alice.toggle || !parseAliceCommand(command,card.alice.tapCommand)))return false;
        if(property && !parseAliceProperty(property,card.alice.property))return false;
        if(!card.alice.toggle && !*range && !*scenario && !command && !property && !card.alice.statusOnly)return false;
        strlcpy(card.alice.deviceId,deviceId,sizeof(card.alice.deviceId));strlcpy(card.alice.range,range,sizeof(card.alice.range));
        strlcpy(card.alice.holdScenario,scenario,sizeof(card.alice.holdScenario));
      }
      memset(&card.mqtt, 0, sizeof(card.mqtt));
      if (!number(item, "min", 0, card.minimum) || !number(item, "max", 100, card.maximum) ||
          !number(item, "step", 1, card.step) || card.minimum >= card.maximum || card.step <= 0 ||
          !isfinite(card.maximum - card.minimum) || !percent(item, "stepPercent", card.stepPercent) ||
          !parseMqtt(field(item, "mqtt"), card) || (!card.mqtt.custom && card.step > card.maximum - card.minimum)) return false;
      if (card.demoDimmer && (card.minimum != 0 || card.maximum != 100)) return false;
      if (const auto *thermostat = field(item,"thermostat")) {
        double current, target;
        if (!cJSON_IsObject(thermostat) || card.kind != WidgetKind::Climate || card.demo || alice || card.mqtt.custom ||
            *device || *control || field(item,"sensor") || card.minimum != 10 || card.maximum != 35 || card.step != 0.5 ||
            !number(thermostat,"current",NAN,current) || !isfinite(current) || current < -80 || current > 80 ||
            !number(thermostat,"target",NAN,target) || target < 10 || target > 35 || floor(2*target) != 2*target) return false;
        card.demo = card.demoThermostat = true;
        card.currentTemperature = current;
        card.initialTemperatureTarget = target;
      }
      if (const auto *sensor = field(item, "sensor")) {
        double decimals;
        const auto *scale = field(sensor,"scale");
        const char *demoValue = optionalText(sensor, "demoValue", "");
        if (!cJSON_IsObject(sensor) || card.kind != WidgetKind::Light || *device || *control || card.demo ||
            !number(sensor,"decimals",1,decimals) || decimals < 0 || decimals > 3 || floor(decimals) != decimals ||
            (scale && !cJSON_IsBool(scale)) || !utf8(demoValue,0,64)) return false;
        card.sensorScale = cJSON_IsTrue(scale);
        if (alice) {
          const auto &binding = card.alice;
          if (field(sensor,"demoValue") || (!binding.property.type[0] && !binding.statusOnly) ||
              binding.range[0] || binding.toggle || binding.tapCommand.type[0] || binding.holdScenario[0] ||
              (card.sensorScale && strcmp(binding.property.type,"float"))) return false;
        } else if (card.mqtt.custom) {
          if (field(sensor,"demoValue") || !card.mqtt.rangeState[0] || card.mqtt.rangeCommand[0] ||
              card.mqtt.tap != WidgetTapMode::None || card.mqtt.holdTopic[0] || card.mqtt.switchOnly) return false;
        } else if (!*demoValue) return false;
        card.sensor = true;
        card.sensorDecimals = decimals;
        strlcpy(card.sensorDemo,demoValue,sizeof(card.sensorDemo));
      }
    }
    if (findCard(out, start) < 0) return false;
    for (int i = 0; i < out.count; i++)
    {
      int current = i, depth = 1;
      while (out.cards[current].parent[0])
      {
        current = findCard(out, out.cards[current].parent);
        if (current < 0 || out.cards[current].kind != WidgetKind::Group || ++depth > 6) return false;
      }
    }
    const char *host = text(broker, "host"), *user = optionalText(broker, "username", ""), *password = optionalText(broker, "password", "");
    if (!utf8(host, 0, 1012, false, false, true) || !utf8(user, 0, 128) || !utf8(password, 0, 128, false, true)) return false;
    // Only a host name or address, never a URL/path. IPv6 is allowed.
    for (const char *p = host; *p; p++) if (*p == '/' || *p == '\\' || *p == ' ' || *p == '#' || *p == '+' || *p == '?' || *p == '@') return false;
    double port;
    if (!number(broker, "port", 1883, port) || port < 1 || port > 65535 || floor(port) != port) return false;
    out.port = port; strlcpy(out.host, host, sizeof(out.host)); strlcpy(out.username, user, sizeof(out.username));
    strlcpy(out.password, password, sizeof(out.password));
    return true;
  }();
  cJSON_Delete(root); return ok;
}
static void hashBytes(const char *bytes, size_t length, char output[17])
{
  unsigned char digest[32]; mbedtls_sha256((const unsigned char *)bytes, length, digest, 0);
  for (int i = 0; i < 8; i++) snprintf(output + i * 2, 3, "%02x", digest[i]);
}
// Read the compressed NVS envelope written by firmware up to 0.18.
static char *restoreLegacyProfile(size_t &rawLength)
{
  size_t size = store.getBytesLength("profile");
  if (size < 25 || size > 4096) return nullptr;
  auto *packed = (uint8_t *)malloc(size); if (!packed) return nullptr;
  char *json = nullptr;
  if (store.getBytes("profile", packed, size) == size && !memcmp(packed, "WPL1", 4))
  {
    uint32_t length = 0; for (int i = 0; i < 4; i++) length |= (uint32_t)packed[4 + i] << (i * 8);
    if (length > 0 && length <= ProfileLimit)
    {
      json = (char *)calloc(length + 1, 1);
      if (json)
      {
        char actual[17];
        bool decoded = WidgetCodec::decode(packed + 24, size - 24, (uint8_t *)json, length);
        hashBytes(json, length, actual);
        if (!decoded || memcmp(actual, packed + 8, 16)) { memset(json, 0, length); free(json); json = nullptr; }
        else rawLength = length;
      }
    }
  }
  memset(packed, 0, size); free(packed); return json;
}

struct ProfileFileHeader {
  char magic[4];
  uint32_t sequence;
  uint32_t length;
  char hash[16];
};
static constexpr const char *profilePaths[] = {"/widget-0.bin", "/widget-1.bin"};
static bool profileDriveMounted;
static bool profileDriveUnavailable;
static int profileSaveSlot = -1;
static uint32_t profileSaveSequence;

static bool erasedRegion(const esp_partition_t *partition, size_t offset, size_t size)
{
  uint8_t block[512];
  for (size_t count = 0; count < size; count += sizeof(block))
  {
    const size_t bytes = min(sizeof(block), size - count);
    if (esp_partition_read(partition, offset + count, block, bytes) != ESP_OK) return false;
    for (size_t i = 0; i < bytes; i++) if (block[i] != 0xff) return false;
    if ((count & 0x3ffff) == 0) delay(1);
  }
  return true;
}

static bool mountProfileDrive(bool writing)
{
  if (profileDriveMounted || profileDriveUnavailable) return profileDriveMounted;
  const auto *partition = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_FAT, "ffat");
  if (!partition || partition->size < 4096) return false;
  // Wear levelling may initialise metadata on a failed mount. Check for a
  // pristine partition before mounting, and only format it on an explicit save.
  const bool looksBlank = erasedRegion(partition, 0, 512) &&
    erasedRegion(partition, partition->size - 4096, 4096);
  if (looksBlank && !writing) return false;
  const bool pristine = looksBlank && erasedRegion(partition, 0, partition->size);
  profileDriveMounted = FFat.begin(pristine && writing, "/ffat", 2, "ffat");
  profileDriveUnavailable = !profileDriveMounted;
  return profileDriveMounted;
}

static char *readProfileFile(int slot, ProfileFileHeader &header)
{
  File file = FFat.open(profilePaths[slot], FILE_READ);
  if (!file || file.read(reinterpret_cast<uint8_t *>(&header), sizeof(header)) != sizeof(header) ||
      memcmp(header.magic, "WPF1", 4) || !header.length || header.length > ProfileLimit ||
      file.size() != sizeof(header) + header.length) return nullptr;
  auto *json = static_cast<char *>(heap_caps_calloc(header.length + 1, 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (!json) return nullptr;
  if (file.read(reinterpret_cast<uint8_t *>(json), header.length) == header.length)
  {
    char actual[17];
    hashBytes(json, header.length, actual);
    if (!memcmp(actual, header.hash, sizeof(header.hash))) return json;
  }
  memset(json, 0, header.length);
  free(json);
  return nullptr;
}

static char *restoreProfile(size_t &length)
{
  char *profileData = nullptr;
  if (mountProfileDrive(false))
  {
    for (int slot = 0; slot < 2; slot++)
    {
      ProfileFileHeader header{};
      auto *candidate = readProfileFile(slot, header);
      if (!candidate) continue;
      if (!profileData || int32_t(header.sequence - profileSaveSequence) > 0)
      {
        if (profileData) { memset(profileData, 0, length); free(profileData); }
        profileData = candidate;
        length = header.length;
        profileSaveSlot = slot;
        profileSaveSequence = header.sequence;
      }
      else { memset(candidate, 0, header.length); free(candidate); }
    }
  }
  return profileData ? profileData : restoreLegacyProfile(length);
}

static bool persistProfile(const char *json, size_t length, const char *hash)
{
  if (!mountProfileDrive(true)) return false;
  const int slot = profileSaveSlot == 0 ? 1 : 0;
  ProfileFileHeader header{{'W','P','F','1'}, profileSaveSequence + 1, uint32_t(length), {}};
  memcpy(header.hash, hash, sizeof(header.hash));
  File file = FFat.open(profilePaths[slot], FILE_WRITE);
  if (!file || file.write(reinterpret_cast<const uint8_t *>(&header), sizeof(header)) != sizeof(header) ||
      file.write(reinterpret_cast<const uint8_t *>(json), length) != length) return false;
  file.flush();
  file.close();
  ProfileFileHeader verified{};
  char *readback = readProfileFile(slot, verified);
  if (!readback) return false;
  const bool complete = verified.sequence == header.sequence && verified.length == length &&
    !memcmp(verified.hash, header.hash, sizeof(header.hash));
  memset(readback, 0, verified.length); free(readback);
  if (complete) { profileSaveSlot = slot; profileSaveSequence = header.sequence; }
  return complete;
}
static void buildEntries()
{
  entryCount = 0;
  const char *parent = groupCard < 0 ? "" : profile->cards[groupCard].id;
  for (int i = 0; i < profile->count; i++)
    if (!strcmp(profile->cards[i].parent, parent)) entries[entryCount++] = i;
  selection = 0;
}
// A device selected inside a group is already a live control, not a preview
// that needs a second tap. Keep activeCard as the browser's return target.
static int controlCard()
{
  int index = launcherOpen ? (entryCount ? entries[selection] : -1) : activeCard;
  if (index < 0 || index >= profile->count) return -1;
  const auto kind = profile->cards[index].kind;
  return kind == WidgetKind::Light || kind == WidgetKind::Climate || kind == WidgetKind::Scenario ? index : -1;
}
template <size_t Count>
static void stroke(lv_obj_t *parent, const lv_point_t (&points)[Count])
{
  static_assert(Count <= 16, "glyph point buffer capacity");
  const int slot = glyphStrokeSlot++; if (slot >= 8) abort();
  for (size_t i = 0; i < Count; i++) scaledPoints[slot][i] = { (lv_coord_t)(points[i].x * GlyphScale + glyphOffsetX), (lv_coord_t)(points[i].y * GlyphScale + glyphOffsetY) };
  auto *line = lv_line_create(parent); lv_line_set_points(line, scaledPoints[slot], Count);
  lv_obj_set_style_line_color(line, lv_color_hex(0xFAFAFA), 0);
  lv_obj_set_style_line_width(line, 6, 0); lv_obj_set_style_line_rounded(line, true, 0);
  lv_obj_clear_flag(line, LV_OBJ_FLAG_CLICKABLE);
}
static WidgetKind visualKind(const WidgetCard &card)
{
  if (!strcmp(card.icon, "light") || !strcmp(card.icon, "sun")) return WidgetKind::Light;
  if (!strcmp(card.icon, "thermometer") || !strcmp(card.icon, "fan")) return WidgetKind::Climate;
  if (!strcmp(card.icon, "music") || !strcmp(card.icon, "speaker")) return WidgetKind::Media;
  if (!strcmp(card.icon, "scene")) return WidgetKind::Scenario;
  return card.kind;
}
static lv_color_t cardColor(WidgetKind kind)
{
  const uint32_t color = kind == WidgetKind::Light ? 0xD97706 : kind == WidgetKind::Climate ? 0x0891B2
    : kind == WidgetKind::Scenario ? 0xDB2777 : kind == WidgetKind::Group ? 0x7C3AED : 0x2563EB;
  return lv_color_hex(color);
}
static lv_color_t cardTint(const WidgetCard &card)
{ return card.customColor ? lv_color_hex(card.color) : cardColor(visualKind(card)); }
static bool mediaMuted;
void widgetMediaMuted(bool muted){if(mediaMuted!=muted){mediaMuted=muted;honeycombStatesChanged();}}
const WidgetCard *widgetMediaCard(){
  return widgetMediaActive() ? &profile->cards[activeCard] : nullptr;
}
static void drawCatalogSymbol(const WidgetGlyph &glyph)
{
  lv_obj_clean(symbol); glyphStrokeSlot = 0;
  const int scale = 3;
  const int offsetX = (GlyphCanvasSize - (glyph.maxX - glyph.minX) * scale) / 2 - glyph.minX * scale;
  const int offsetY = (GlyphCanvasSize - (glyph.maxY - glyph.minY) * scale) / 2 - glyph.minY * scale;
  for (int s = 0; s < glyph.count; s++)
  {
    const auto &line = glyph.strokes[s];
    for (int p = 0; p < line.count; p++) scaledPoints[s][p] = { (lv_coord_t)(offsetX + line.points[p * 2] * scale), (lv_coord_t)(offsetY + line.points[p * 2 + 1] * scale) };
    auto *object = lv_line_create(symbol); lv_line_set_points(object, scaledPoints[s], line.count);
    lv_obj_set_style_line_color(object, lv_color_hex(0xFAFAFA), 0); lv_obj_set_style_line_width(object, 7, 0);
    lv_obj_set_style_line_rounded(object, true, 0); lv_obj_clear_flag(object, LV_OBJ_FLAG_CLICKABLE);
  }
}
static void drawSymbol(WidgetKind kind, bool back = false, bool section = false)
{
  const auto glyphKind = section ? WidgetKind::Group : kind;
  const bool lightingSection = section && kind == WidgetKind::Light;
  lv_obj_clean(symbol);
  glyphStrokeSlot = 0;
  int minX = 4, minY = 16, maxX = 76, maxY = 70;
  if (back) { minX = 24; minY = 16; maxX = 48; maxY = 64; }
  else if (lightingSection) { minX = 6; minY = 6; maxX = 74; maxY = 42; }
  else if (glyphKind == WidgetKind::Light) { minX = 18; minY = 18; maxX = 62; maxY = 66; }
  else if (glyphKind == WidgetKind::Climate) { minX = 26; minY = 14; maxX = 54; maxY = 78; }
  else if (glyphKind == WidgetKind::Scenario) { minX = 18; minY = 6; maxX = 64; maxY = 76; }
  else if (glyphKind == WidgetKind::Media) { minX = 8; minY = 12; maxX = 62; maxY = 70; }
  glyphOffsetX = (GlyphCanvasSize - (maxX - minX) * GlyphScale) / 2 - minX * GlyphScale;
  glyphOffsetY = (GlyphCanvasSize - (maxY - minY) * GlyphScale) / 2 - minY * GlyphScale;
  const auto color = back ? lv_color_hex(0x3F3F46) : cardColor(kind);
  lv_obj_set_style_bg_color(symbol, color, 0);
  lv_obj_set_style_bg_grad_color(symbol, lv_color_darken(color, LV_OPA_30), 0);
  static const lv_point_t folder[] = {{4,16},{26,16},{36,26},{76,26},{76,70},{4,70},{4,16}};
  static const lv_point_t lampShade[] = {{18,40},{28,18},{52,18},{62,40},{18,40}};
  static const lv_point_t lampStand[] = {{40,40},{40,66},{26,66},{54,66}};
  static const lv_point_t sectionLeft[] = {{14,14},{14,28},{6,42},{22,42},{14,28}};
  static const lv_point_t sectionMiddle[] = {{40,6},{40,20},{32,34},{48,34},{40,20}};
  static const lv_point_t sectionRight[] = {{66,14},{66,28},{58,42},{74,42},{66,28}};
  static const lv_point_t climate[] = {{34,52},{34,14},{46,14},{46,52},{54,60},{54,70},{46,78},{34,78},{26,70},{26,60},{34,52}};
  static const lv_point_t scene[] = {{44,6},{18,44},{38,44},{32,76},{64,34},{44,34},{44,6}};
  static const lv_point_t music[] = {{24,62},{24,20},{62,12},{62,54},{54,62},{44,62},{44,54},{54,46},{62,46}};
  static const lv_point_t musicFoot[] = {{24,54},{14,54},{8,62},{8,70},{18,70},{24,62}};
  static const lv_point_t arrow[] = {{48,16},{24,40},{48,64}};
  if (back) stroke(symbol, arrow);
  else if (lightingSection) { stroke(symbol, sectionLeft); stroke(symbol, sectionMiddle); stroke(symbol, sectionRight); }
  else if (glyphKind == WidgetKind::Group) stroke(symbol, folder);
  else if (glyphKind == WidgetKind::Light) { stroke(symbol, lampShade); stroke(symbol, lampStand); }
  else if (glyphKind == WidgetKind::Climate) stroke(symbol, climate);
  else if (glyphKind == WidgetKind::Scenario) stroke(symbol, scene);
  else { stroke(symbol, music); stroke(symbol, musicFoot); }
}
static bool numericReady(int index)
{
  const auto &card = profile->cards[index];
  if (card.sensor) return false;
  if (card.demoDimmer || card.demoThermostat) return true;
  if(card.alice.deviceId[0])return !card.alice.relative && card.alice.range[0] && available[index];
  return !card.mqtt.switchOnly && brokerConnected && available[index] && (card.mqtt.custom ? card.mqtt.rangeState[0] : card.kind != WidgetKind::Scenario);
}
static const char *visualState(int index)
{
  const auto &card=profile->cards[index];
  if(card.kind==WidgetKind::Media)return mediaMuted ? "off" : "on";
  if(card.kind==WidgetKind::Group) return "category";
  if (card.sensor) return available[index] ? "category" : "unavailable";
  if(card.demoThermostat)return "category";
  if(card.demo)return toggleStates[index] ? "on" : "off";
  if(card.alice.deviceId[0]){
    if(card.alice.powerButton)return toggleStates[index]<0 ? "unavailable" : "category";
    if(card.alice.relative && !card.alice.toggle)return available[index] ? "category" : "unavailable";
    if(card.alice.toggle)return toggleStates[index]<0 ? "unavailable" : toggleStates[index] ? "on" : "off";
    if(card.alice.range[0])return !available[index] ? "unavailable" : values[index]>card.minimum ? "on" : "off";
    if(card.alice.tapCommand.type[0])return toggleStates[index]<0 ? "unavailable" : "category";
    if(card.alice.property.type[0])return card.propertyReadout[0] ? "category" : "unavailable";
    if(card.alice.statusOnly)return card.deviceOnline ? "category" : "unavailable";
    return "category";
  }
  if(!brokerConnected) return "unavailable";
  if(card.mqtt.tap==WidgetTapMode::Toggle)
    return toggleStates[index]<0 ? "unavailable" : toggleStates[index] ? "on" : "off";
  if((card.mqtt.custom && card.mqtt.rangeState[0]) ||
     (!card.mqtt.custom && (card.kind==WidgetKind::Light || card.kind==WidgetKind::Climate)))
    return !numericReady(index) ? "unavailable" : values[index]>card.minimum ? "on" : "off";
  return "category";
}
static uint32_t stateColor(int index)
{
  const auto &card=profile->cards[index];
  const char *state=visualState(index);
  if(!strcmp(state,"unavailable"))return 0x3F3F46;
  if(!strcmp(state,"off"))return card.offColor;
  return lv_color_to32(cardTint(card))&0xFFFFFF;
}
static bool canAdjust(int index)
{
  const auto &card = profile->cards[index];
  return card.demoDimmer || card.demoThermostat ||
    (numericReady(index) && (card.alice.range[0] || (card.mqtt.custom ? card.mqtt.rangeCommand[0] : card.device[0])));
}
static double displayedValue(int index)
{
  const auto &pending=pendingTargets[index];
  return profile->cards[index].alice.range[0] && pending.active ? pending.target : values[index];
}
bool widgetOpeningArc(int index,int &value,lv_color_t &tint)
{
  if(index<0||index>=profile->count)return false;
  const auto &card=profile->cards[index];
  if(card.kind==WidgetKind::Media||card.kind==WidgetKind::Group)return false;
  if (card.sensor ? !(card.sensorScale && card.sensorNumeric) : !canAdjust(index)) return false;
  const double fraction = (displayedValue(index)-card.minimum)/(card.maximum-card.minimum);
  value = lround(constrain(fraction,0.0,1.0)*100);
  tint=lv_color_hex(stateColor(index));return true;
}
static void renderArc(int index)
{
  int level; lv_color_t tint;
  if (!widgetOpeningArc(index,level,tint)) {
    lv_obj_add_flag(leafArc,LV_OBJ_FLAG_HIDDEN);
    return;
  }
  lv_obj_clear_flag(leafArc,LV_OBJ_FLAG_HIDDEN);
  lv_obj_set_style_arc_color(leafArc,tint,LV_PART_INDICATOR);
  lv_arc_set_value(leafArc,level);
}
bool widgetRotationEnabled()
{
  int index=controlCard();
  return index<0 || (profile->cards[index].alice.relative && available[index]) || canAdjust(index);
}
const WidgetGlyph *widgetCardGlyph(const WidgetCard &card)
{
  if(!strcmp(visualState(&card-profile->cards),"off")){
    if(card.offArt.glyph.count)return &card.offArt.glyph;
    if(card.offIcon[0])return widgetGlyphFind(card.offIcon);
  }
  if(card.customArt.glyph.count)return &card.customArt.glyph;
  if (auto *glyph=widgetGlyphFind(card.icon)) return glyph;
  auto kind=visualKind(card);
  if(card.kind==WidgetKind::Group)return widgetGlyphFind(kind==WidgetKind::Light?"i-lights":"i-folder");
  return widgetGlyphFind(kind==WidgetKind::Light?"i-desk-lamp":kind==WidgetKind::Media?"i-music":
    kind==WidgetKind::Climate?"i-thermometer":kind==WidgetKind::Scenario?"i-scene":"i-home");
}
static void drawCardSymbol(const WidgetCard &card)
{
  drawCatalogSymbol(*widgetCardGlyph(card));
  const auto color = cardTint(card);
  lv_obj_set_style_bg_color(symbol, color, 0);
  lv_obj_set_style_bg_grad_color(symbol, lv_color_darken(color, LV_OPA_30), 0);
}
static const char *sensorStateText(const WidgetCard &card) {
  if (strcmp(card.alice.property.type,"event")) return card.propertyReadout;
  static const struct { const char *value, *label; } labels[] = {
    {"opened","Открыто"}, {"closed","Закрыто"}, {"leak","Протечка"}, {"dry","Сухо"},
    {"detected","Обнаружено"}, {"not_detected","Не обнаружено"},
    {"high","Высокий"}, {"normal","Норма"}, {"low","Низкий"}
  };
  for (const auto &label : labels)
    if (!strcmp(card.propertyReadout,label.value)) return label.label;
  return card.propertyReadout;
}
static lv_coord_t textHeight(const char *text, const lv_font_t *font, lv_coord_t width)
{
  lv_point_t size;
  lv_txt_get_size(&size,text,font,0,0,width,LV_TEXT_FLAG_NONE);
  return size.y;
}
static void centeredLabel(lv_obj_t *label, const char *text, const lv_font_t *font,
                          lv_coord_t width, lv_coord_t top, lv_coord_t height)
{
  const auto measured = textHeight(text,font,width);
  const auto visible = LV_MIN(height,measured);
  lv_obj_set_size(label,width,visible);
  lv_obj_set_style_text_font(label,font,0);
  lv_obj_align(label,LV_ALIGN_TOP_MID,0,top + (height-visible)/2);
  lv_label_set_text(label,text);
}
static void drawReadingNumber(char *buffer, size_t size, double reading, int decimals)
{
  if (fabs(reading) >= 1e8) snprintf(buffer,size,"%.3g",reading);
  else snprintf(buffer,size,"%.*f",decimals,reading);
  if (auto *decimal = strchr(buffer,'.')) *decimal = ',';
}
static int textWidth(const char *text, const lv_font_t *font)
{
  return lv_txt_get_width(text,strlen(text),font,0,LV_TEXT_FLAG_NONE) + 1;
}
static void renderInlineReading(const char *value, const char *unit)
{
  constexpr int width = 276, centerY = 154, gap = 8;
  const auto *numberFont = &lv_font_montserrat_48;
  const auto *unitFont = &media_font_18;
  int numberWidth = textWidth(value,numberFont);
  int unitWidth = textWidth(unit,unitFont);
  if (numberWidth + gap + unitWidth > width) {
    numberFont = &overview_font_22;
    numberWidth = textWidth(value,numberFont);
  }
  if (numberWidth + gap + unitWidth > width) {
    unitFont = &overview_font_16;
    unitWidth = LV_MIN(textWidth(unit,unitFont),width-numberWidth-gap);
  }
  const int left = (360-numberWidth-gap-unitWidth)/2;
  const int top = centerY-numberFont->line_height/2;
  const int baseline = top + numberFont->line_height - numberFont->base_line;
  lv_obj_set_style_text_font(readout,numberFont,0);
  lv_obj_set_size(readout,numberWidth,numberFont->line_height);
  lv_obj_align(readout,LV_ALIGN_TOP_LEFT,left,top);
  lv_label_set_text(readout,value);
  lv_obj_set_style_text_font(heading,unitFont,0);
  lv_obj_set_size(heading,unitWidth,unitFont->line_height);
  lv_obj_align(heading,LV_ALIGN_TOP_LEFT,left+numberWidth+gap,baseline-unitFont->line_height+unitFont->base_line);
  lv_label_set_text(heading,unit);
  lv_obj_clear_flag(heading,LV_OBJ_FLAG_HIDDEN);
}
static bool readingOnly(const WidgetCard &card)
{
  const auto &alice = card.alice;
  return card.sensor || ((alice.property.type[0] || alice.statusOnly) &&
    !alice.range[0] && !alice.toggle && !alice.tapCommand.type[0] && !alice.holdScenario[0]);
}
static void renderThermostat(int index)
{
  const auto &card = profile->cards[index];
  char target[24], current[24], status[64];
  drawReadingNumber(target,sizeof(target),values[index],1);
  drawReadingNumber(current,sizeof(current),card.currentTemperature,1);
  snprintf(status,sizeof(status),"Сейчас %s °C",current);
  lv_obj_add_flag(symbol,LV_OBJ_FLAG_HIDDEN);
  renderInlineReading(target,"°C");
  centeredLabel(caption,"Целевая",&media_font_18,224,193,30);
  centeredLabel(hint,status,&overview_font_22,224,231,42);
  lv_obj_clear_flag(hint,LV_OBJ_FLAG_HIDDEN);
  renderArc(index);
}
static void renderSensor(int index)
{
  const auto &card = profile->cards[index];
  const bool numeric = card.sensorNumeric;
  const char *unit = card.alice.property.type[0] ? card.alice.property.unit : card.unit;
  char value[64];
  if (numeric) drawReadingNumber(value,sizeof(value),values[index],card.sensorDecimals);
  const char *reading = numeric ? value : card.alice.statusOnly && card.statusKnown
    ? (card.deviceOnline ? "В сети" : "Не в сети") : sensorStateText(card);
  const auto *font = numeric ? &lv_font_montserrat_48 : &overview_font_22;
  if (numeric && textHeight(reading,font,276) > font->line_height) font = &overview_font_22;
  if (textHeight(reading,font,276) > 88) font = &overview_font_16;
  lv_obj_add_flag(symbol,LV_OBJ_FLAG_HIDDEN);
  if (numeric && *unit) renderInlineReading(reading,unit);
  else centeredLabel(readout,*reading ? reading : "—",font,276,110,88);
  const auto *nameFont = textHeight(card.name,&media_font_18,224) > 44 ? &overview_font_16 : &media_font_18;
  centeredLabel(caption,card.name,nameFont,224,198,80);
  const bool online = card.sensor ? available[index] : *reading;
  if (!online && !card.alice.statusOnly) {
    centeredLabel(hint,*reading ? "Нет связи" : "Нет данных",&overview_font_16,176,310,20);
    lv_obj_clear_flag(hint,LV_OBJ_FLAG_HIDDEN);
  }
  renderArc(index);
}
static void renderCardLabels(const char *name, const char *reading)
{
  constexpr int nameWidth = 216, readingWidth = 176;
  constexpr int readingBottom = 330;
  const auto *readingFont = textHeight(reading,&media_font_18,readingWidth) > media_font_18.line_height
    ? &overview_font_16 : &media_font_18;
  const int readingHeight = *reading ? LV_MIN(2 * readingFont->line_height,textHeight(reading,readingFont,readingWidth)) : 0;
  const int readingY = readingBottom - readingHeight;
  const auto *nameFont = textHeight(name,&media_font_18,nameWidth) > 44 ? &overview_font_16 : &media_font_18;
  const int titleHeight = LV_MIN(textHeight(name,nameFont,nameWidth),80);
  const int titleY = LV_MIN(288 - titleHeight/2,readingY-titleHeight-6);
  lv_obj_set_y(symbol,constrain(titleY-SymbolSize-8,0,64));
  centeredLabel(caption,name,nameFont,nameWidth,titleY,titleHeight);
  centeredLabel(readout,reading,readingFont,readingWidth,readingY,readingHeight);
}
static void renderContent()
{
  const bool visible = launcherOpen || !widgetMediaActive();
  if (!visible) { lv_obj_add_flag(overlay, LV_OBJ_FLAG_HIDDEN); return; }
  lv_obj_clear_flag(overlay, LV_OBJ_FLAG_HIDDEN);
  lv_obj_move_foreground(overlay);
  lv_obj_add_flag(heading, LV_OBJ_FLAG_HIDDEN);
  lv_obj_add_flag(hint, LV_OBJ_FLAG_HIDDEN);
  lv_obj_clear_flag(symbol,LV_OBJ_FLAG_HIDDEN);
  int cardIndex = launcherOpen ? (entryCount ? entries[selection] : -2) : activeCard;
  if (cardIndex < 0)
  {
    lightVisualState = "category";
    renderCardLabels(cardIndex == -1 ? "Назад" : "Пока пусто","");
    drawSymbol(WidgetKind::Group, cardIndex == -1);
    lv_obj_add_flag(leafArc, LV_OBJ_FLAG_HIDDEN); return;
  }
  const auto &card = profile->cards[cardIndex];
  if (card.demoThermostat && !launcherOpen) {
    lightVisualState = visualState(cardIndex);
    renderThermostat(cardIndex);
    return;
  }
  if (readingOnly(card) && !launcherOpen) {
    lightVisualState = visualState(cardIndex);
    renderSensor(cardIndex);
    return;
  }
  drawCardSymbol(card);
  const bool rangeReady = numericReady(cardIndex);
  const bool toggleReady = (card.demo || card.alice.toggle || (brokerConnected && card.mqtt.tap == WidgetTapMode::Toggle)) && toggleStates[cardIndex] >= 0;
  const bool actionReady = brokerConnected && (card.mqtt.tap == WidgetTapMode::Action ||
      (!card.mqtt.custom && card.kind == WidgetKind::Scenario && available[cardIndex]));
  lightVisualState=visualState(cardIndex);
  const auto tint=lv_color_hex(stateColor(cardIndex));
  lv_obj_set_style_bg_color(symbol,tint,0);
  lv_obj_set_style_bg_grad_color(symbol,lv_color_darken(tint,LV_OPA_30),0);
  char formatted[96];
  const char *reading;
  if (launcherOpen && controlCard() < 0)
  {
    snprintf(formatted,sizeof(formatted),"%d / %d",selection+1,entryCount);
    reading = formatted;
    lv_obj_add_flag(leafArc, LV_OBJ_FLAG_HIDDEN);
  }
  else
  {
    if (card.alice.property.type[0])
      reading = card.propertyReadout[0] ? card.propertyReadout : "Недоступно";
    else if (card.alice.statusOnly)
      reading = !card.statusKnown ? "Нет данных" : card.deviceOnline ? "В сети" : "Не в сети";
    else if (rangeReady)
    {
      // LV_SPRINTF_USE_FLOAT is disabled. Passing a double to LVGL's formatter
      // would leave it unconsumed before %s and dereference an invalid pointer.
      snprintf(formatted,sizeof(formatted),"%.1f %s",displayedValue(cardIndex),card.unit);
      reading = formatted;
    }
    else if(card.alice.relative && available[cardIndex]) reading = !strcmp(card.alice.range,"volume") ? "Громкость" : "Регулировка";
    else if(card.alice.tapCommand.type[0]) reading = toggleStates[cardIndex]>=0 ? "Запустить" : "Недоступно";
    else if(card.alice.powerButton && toggleReady) reading = "Питание";
    else if (toggleReady) reading = toggleStates[cardIndex] ? "Включено" : "Выключено";
    else if(card.alice.holdScenario[0] && !card.alice.toggle && !card.alice.range[0]) reading = "Удержание";
    else if (actionReady) reading = "Запустить";
    else reading = "Недоступно";
    renderArc(cardIndex);
  }
  renderCardLabels(card.name,reading);
}
// Keep the viewport fixed over the circular display: translating its square
// background exposes corners. Fade primitives without a compositing layer.
static bool transitionActive, transitionVisible, transitionCrossfade, transitionVertical;
static uint32_t transitionCount;
static int transitionDirection = 1, transitionProgress = 255;
static void transitionFrame(void *, int32_t value)
{
  transitionProgress = value;
  int offset = uiMotionOffset(transitionDirection, value);
  lv_obj_set_pos(overlay, 0, 0);
  lv_obj_set_pos(content, transitionVertical ? 0 : offset, transitionVertical ? offset : 0);
  lv_obj_set_style_bg_opa(overlay, transitionCrossfade ? value : LV_OPA_COVER, 0);
  lv_obj_t *labels[] = {heading, caption, readout, hint};
  for (auto *item : labels) lv_obj_set_style_text_opa(item, value, 0);
  for (uint32_t i = 0; i < lv_obj_get_child_cnt(symbol); i++)
    lv_obj_set_style_line_opa(lv_obj_get_child(symbol, i), value, 0);
  lv_obj_set_style_bg_opa(symbol, value, 0);
  lv_obj_set_style_border_opa(symbol, LV_OPA_20 * value / 255, 0);
  lv_obj_set_style_arc_opa(leafArc, value, LV_PART_MAIN);
  lv_obj_set_style_arc_opa(leafArc, value, LV_PART_INDICATOR);
}
static void finishTransition()
{
  lv_anim_del(overlay, transitionFrame); transitionActive = false;
  transitionFrame(overlay, 255);
  if (transitionVisible) lv_obj_clear_flag(overlay, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(overlay, LV_OBJ_FLAG_HIDDEN);
}
static void transitionReady(lv_anim_t *) { finishTransition(); }
static void render(bool animate = false, int direction = 1, bool vertical = false)
{
  // Settle the previous destination before deciding whether the next gesture
  // crosses the media boundary. Animation targets are persistent objects.
  if (animate && transitionActive) finishTransition();
  bool wasVisible = !lv_obj_has_flag(overlay, LV_OBJ_FLAG_HIDDEN);
  renderContent();
  bool visible = launcherOpen || !widgetMediaActive();
  if (!animate)
  {
    if (transitionActive)
    { lv_obj_clear_flag(overlay, LV_OBJ_FLAG_HIDDEN); transitionFrame(overlay, transitionProgress); }
    else transitionFrame(overlay, 255);
    return;
  }
  lv_anim_del(overlay, transitionFrame); transitionActive = false; transitionVisible = visible;
  if (powerDisplaySleeping() || networkOtaActive() || (!visible && !wasVisible))
  { finishTransition(); return; }
  transitionCrossfade = visible != wasVisible;
  transitionDirection = direction; transitionVertical = vertical;
  lv_obj_clear_flag(overlay, LV_OBJ_FLAG_HIDDEN); transitionActive = true; transitionCount++;
  lv_anim_t animation; lv_anim_init(&animation); lv_anim_set_var(&animation, overlay);
  lv_anim_set_exec_cb(&animation, transitionFrame); lv_anim_set_ready_cb(&animation, transitionReady);
  lv_anim_set_values(&animation, visible ? 0 : 255, visible ? 255 : 0);
  uiMotionConfigure(&animation);
  lv_anim_start(&animation);
}
static void navigateStart()
{
  launcherOpen = false; groupCard = -1; selection = 0; activeCard = -1;
  int start = findCard(*profile, profile->start);
  // A group startup has a sensible media/root return target if available.
  for (int i = 0; i < profile->count; i++) if (profile->cards[i].kind != WidgetKind::Group) { activeCard = i; break; }
  if (start >= 0 && profile->cards[start].kind == WidgetKind::Group)
  { groupCard = start; launcherOpen = true; buildEntries(); }
  else activeCard = start;
}
static void applyProfile(const WidgetProfile &next, char *json, const char *hash)
{
  lv_anim_del(overlay, transitionFrame); transitionActive = false; transitionFrame(overlay, 255);
  *profile = next;
  for(int i=0;i<profile->count;i++){bindArt(profile->cards[i].customArt,"custom-on");bindArt(profile->cards[i].offArt,"custom-off");}
  if (profileJson) { memset(profileJson, 0, strlen(profileJson)); free(profileJson); }
  profileJson = json; strlcpy(profileHash, hash, sizeof(profileHash));
  generation++; memset(available, 0, sizeof(available));
  memset(toggleStates, -1, sizeof(toggleStates));
  for (int i=0;i<profile->count;i++) {
    auto &card = profile->cards[i];
    if (card.demoDimmer) {
      values[i] = card.demoBrightness;
      toggleStates[i] = card.demoBrightness != 0;
      rememberedBrightness[i] = card.demoBrightness ? card.demoBrightness : 50;
      available[i] = true;
    } else if (card.demoThermostat) {
      values[i] = card.initialTemperatureTarget;
      available[i] = true;
    } else if (card.demo) toggleStates[i]=card.demoInitialOn;
    if (card.sensorDemo[0]) {
      char number[sizeof(card.sensorDemo)];
      strlcpy(number,card.sensorDemo,sizeof(number));
      if (auto *comma = strchr(number,',')) *comma = '.';
      char *end;
      values[i] = strtod(number,&end);
      card.sensorNumeric = end != number && !*end && isfinite(values[i]);
      strlcpy(card.propertyReadout,card.sensorDemo,sizeof(card.propertyReadout));
      available[i] = true;
    }
  }
  memset(pendingTargets, 0, sizeof(pendingTargets)); brokerConnected = false;
  navigateStart(); aliceConfigure(*profile,generation); widgetMqttConfigure(*profile, generation); render();
}
static lv_obj_t *makeLabel(int y, int width)
{
  auto *object = lv_label_create(content);
  lv_obj_set_width(object, width); lv_obj_set_style_text_align(object, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_text_font(object, &media_font_18, 0); lv_label_set_long_mode(object, LV_LABEL_LONG_DOT);
  lv_obj_align(object, LV_ALIGN_TOP_MID, 0, y); lv_obj_clear_flag(object, LV_OBJ_FLAG_CLICKABLE); return object;
}
void widgetBegin()
{
  profile = (WidgetProfile *)heap_caps_calloc(1, sizeof(WidgetProfile), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!profile) abort();
  overlay = lv_obj_create(lv_scr_act()); lv_obj_remove_style_all(overlay);
  lv_obj_set_size(overlay, 360, 360); lv_obj_set_pos(overlay, 0, 0);
  lv_obj_set_style_bg_color(overlay, lv_color_hex(0x09090B), 0); lv_obj_set_style_bg_opa(overlay, LV_OPA_COVER, 0);
  lv_obj_clear_flag(overlay, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_OVERFLOW_VISIBLE);
  content = lv_obj_create(overlay); lv_obj_remove_style_all(content);
  lv_obj_set_size(content, 360, 360); lv_obj_set_pos(content, 0, 0);
  lv_obj_clear_flag(content, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  leafArc = lv_arc_create(content); lv_obj_set_size(leafArc, 342, 342); lv_obj_center(leafArc);
  lv_arc_set_rotation(leafArc, 0); lv_arc_set_bg_angles(leafArc, 130, 50); lv_arc_set_range(leafArc, 0, 100);
  lv_obj_remove_style(leafArc, nullptr, LV_PART_KNOB); lv_obj_clear_flag(leafArc, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_arc_width(leafArc, 8, LV_PART_MAIN); lv_obj_set_style_arc_width(leafArc, 8, LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(leafArc, lv_color_hex(0x27272A), LV_PART_MAIN);
  lv_obj_set_style_arc_color(leafArc, lv_color_hex(0x3B82F6), LV_PART_INDICATOR);
  heading = makeLabel(30, 200); caption = makeLabel(278, 264); readout = makeLabel(310, 230); hint = makeLabel(338, 200);
  lv_obj_set_style_text_color(heading, lv_color_hex(0xA1A1AA), 0); lv_obj_set_style_text_color(hint, lv_color_hex(0xA1A1AA), 0);
  symbol = lv_obj_create(content); lv_obj_remove_style_all(symbol); lv_obj_set_size(symbol, SymbolSize, SymbolSize);
  lv_obj_set_pos(symbol, (360 - SymbolSize) / 2, 64);
  lv_obj_set_style_radius(symbol, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(symbol, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_grad_dir(symbol, LV_GRAD_DIR_VER, 0);
  lv_obj_set_style_bg_dither_mode(symbol, LV_DITHER_ORDERED, 0);
  lv_obj_set_style_border_color(symbol, lv_color_hex(0xFAFAFA), 0);
  lv_obj_set_style_border_opa(symbol, LV_OPA_20, 0);
  lv_obj_set_style_border_width(symbol, SymbolBorder, 0);
  lv_obj_set_style_pad_all(symbol, 0, 0);
  lv_obj_clear_flag(symbol, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  codecVerified = WidgetCodec::selfTest();
  if (!codecVerified) abort();
  widgetMqttBegin(); store.begin("widgets", false);
  size_t length = 0;
  char *json = restoreProfile(length);
  auto *loaded = (WidgetProfile *)heap_caps_calloc(1, sizeof(WidgetProfile), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); if (!loaded) abort();
  bool restored = json != nullptr;
  if (!restored || !validate(json, length, *loaded))
  {
    restored = false;
    if (json) { memset(json, 0, length); free(json); }
    memset(loaded, 0, sizeof(*loaded));
    json = strdup(defaultJson); if (!json) abort(); length = strlen(json);
    if (!validate(json, length, *loaded)) abort();
  }
  char hash[17]; hashBytes(json, length, hash);
  profilePersisted = restored;
  applyProfile(*loaded, json, hash);
  memset(loaded, 0, sizeof(*loaded)); free(loaded);
}
bool widgetMediaActive()
{ return !launcherOpen && activeCard >= 0 && profile->cards[activeCard].kind == WidgetKind::Media; }
int widgetOverviewCount(){return profile->count;}
const WidgetCard *widgetOverviewCard(int index){return index>=0&&index<profile->count?&profile->cards[index]:nullptr;}
uint32_t widgetOverviewGeneration(){return generation;}
uint8_t widgetOverviewTextSize(){return profile->overviewTextSize;}
uint32_t widgetOverviewColor(int index){
  if(index<0||index>=profile->count)return 0x3B82F6;
  return stateColor(index);
}
bool widgetOverviewOpen(const char *id)
{
  int index=id?findCard(*profile,id):-1;if(index<0)return false;
  if(profile->cards[index].kind==WidgetKind::Group){groupCard=index;launcherOpen=true;buildEntries();}
  else{activeCard=index;launcherOpen=false;}
  if(transitionActive)finishTransition();
  render(false);return true;
}
static void openLauncher()
{
  int selected = activeCard;
  launcherOpen = true; groupCard = -1;
  if (activeCard >= 0 && profile->cards[activeCard].parent[0])
  {
    selected = findCard(*profile, profile->cards[activeCard].parent);
    if (selected >= 0 && profile->cards[selected].parent[0]) groupCard = findCard(*profile, profile->cards[selected].parent);
  }
  buildEntries();
  for (int i = 0; i < entryCount; i++) if (entries[i] == selected) selection = i;
}
static void back()
{
  if (groupCard < 0) launcherOpen = activeCard < 0;
  else
  {
    int previous = groupCard;
    groupCard = profile->cards[groupCard].parent[0] ? findCard(*profile, profile->cards[groupCard].parent) : -1; buildEntries();
    for (int i = 0; i < entryCount; i++) if (entries[i] == previous) selection = i;
  }
}
static int siblingCard(int current, int direction)
{
  if (current < 0 || current >= profile->count) return current;
  const char *parent = profile->cards[current].parent;
  for (int distance = 1; distance <= profile->count; distance++)
  {
    int candidate = ((current + direction * distance) % profile->count + profile->count) % profile->count;
    if (profile->cards[candidate].kind != WidgetKind::Group && !strcmp(profile->cards[candidate].parent, parent)) return candidate;
  }
  return current;
}
bool widgetSwipe(TouchPolicy::Swipe direction)
{
  if (launcherOpen)
  {
    if (direction == TouchPolicy::Swipe::Down || direction == TouchPolicy::Swipe::Up)
    { back(); render(true, direction == TouchPolicy::Swipe::Up ? -1 : widgetMediaActive() ? 1 : -1, true); return true; }
    else if (entryCount && (direction == TouchPolicy::Swipe::Left || direction == TouchPolicy::Swipe::Right))
      selection = (selection + (direction == TouchPolicy::Swipe::Left ? 1 : entryCount - 1)) % entryCount;
    render(true, direction == TouchPolicy::Swipe::Right ? -1 : 1); return true;
  }
  if (direction == TouchPolicy::Swipe::Down) { openLauncher(); render(true, -1, true); return true; }
  if (widgetMediaActive()) return false;
  if (direction == TouchPolicy::Swipe::Left || direction == TouchPolicy::Swipe::Right)
  {
    activeCard = siblingCard(activeCard, direction == TouchPolicy::Swipe::Left ? 1 : -1);
    render(true, direction == TouchPolicy::Swipe::Left ? 1 : -1);
  }
  return true;
}
static bool queueTarget(int index, double target)
{
  if (profile->cards[index].demoThermostat) {
    values[index] = target;
    render();
    return true;
  }
  if (profile->cards[index].demoDimmer) {
    values[index] = target;
    if (target > 0) rememberedBrightness[index] = target;
    const bool on = target > 0;
    if (toggleStates[index] != on) {
      toggleStates[index] = on;
      honeycombStatesChanged();
    }
    render();
    return true;
  }
  bool queued=profile->cards[index].alice.deviceId[0] ? aliceCommand(index,target,generation,WidgetMqttAction::Number) : widgetMqttCommand(index,target,generation);
  if (!queued) return false;
  if (profile->cards[index].kind != WidgetKind::Scenario || profile->cards[index].mqtt.custom)
    widgetPendingAccept(pendingTargets[index], target, millis());
  if(profile->cards[index].alice.range[0] && index==controlCard()){
    const auto &card=profile->cards[index];
    lv_arc_set_value(leafArc,(int)(100*(target-card.minimum)/(card.maximum-card.minimum)));
    char valueText[96];snprintf(valueText,sizeof(valueText),"%.1f %s",target,card.unit);
    if(!card.alice.property.type[0] && !card.alice.statusOnly)renderCardLabels(card.name,valueText);
  }
  return true;
}
static double commandBase(int index)
{ return widgetPendingBase(pendingTargets[index], values[index], millis()); }
static double encoderStep(const WidgetCard &card)
{
  if (card.demoThermostat) return card.step;
  double percent = card.stepPercent > 0 ? card.stepPercent : profile->encoderStepPercent;
  if (percent == 0 && card.mqtt.custom) percent = 2;
  const double step = percent > 0 ? (card.maximum - card.minimum) * (percent / 100.0) : card.step;
  return max(step, card.alice.range[0] ? card.step : card.mqtt.quantum);
}
static bool adjustTarget(int index, double steps)
{
  const auto &card = profile->cards[index];
  if(card.alice.relative)return available[index] && steps!=0 && aliceCommand(index,round(steps)*card.step,generation,WidgetMqttAction::Number);
  if (!canAdjust(index)) return false;
  const double base = commandBase(index), quantum = card.alice.range[0] ? card.step : card.mqtt.quantum;
  double target = base + steps * encoderStep(card);
  if (quantum > 0 && target > card.minimum && target < card.maximum)
    target = card.alice.range[0] ? card.minimum + round((target-card.minimum)/quantum)*quantum : round(target/quantum)*quantum;
  target = constrain(target, card.minimum, card.maximum);
  return target != base && queueTarget(index, target);
}
static bool activateTarget(int index)
{
  const auto &card = profile->cards[index];
  if (card.sensor || card.demoThermostat) return false;
  if (card.demoDimmer) return queueTarget(index,toggleStates[index] ? 0 : rememberedBrightness[index]);
  if(card.demo){
    toggleStates[index]=!toggleStates[index];
    honeycombStatesChanged();
    render();
    return true;
  }
  if(card.alice.deviceId[0]){
    if(card.alice.tapCommand.type[0])return toggleStates[index]>=0 && aliceCommand(index,0,generation,WidgetMqttAction::FixedTap);
    return card.alice.toggle && toggleStates[index]>=0 && aliceCommand(index,0,generation,toggleStates[index] ? WidgetMqttAction::Off : WidgetMqttAction::On);
  }
  if (!brokerConnected) return false;
  if (card.mqtt.custom)
  {
    switch (card.mqtt.tap)
    {
      case WidgetTapMode::None: return false;
      case WidgetTapMode::Action: return widgetMqttCommand(index, 0, generation, WidgetMqttAction::On);
      case WidgetTapMode::Toggle:
        if (toggleStates[index] < 0) return false;
        return widgetMqttCommand(index, 0, generation, toggleStates[index] ? WidgetMqttAction::Off : WidgetMqttAction::On);
      case WidgetTapMode::Range:
        if (!canAdjust(index)) return false;
        break;
    }
  }
  else if (!available[index] || (card.kind != WidgetKind::Light && card.kind != WidgetKind::Scenario)) return false;
  double next = card.kind == WidgetKind::Scenario ? 1 : commandBase(index) > card.minimum ? card.minimum : card.maximum;
  if (card.mqtt.custom) next = commandBase(index) > card.minimum ? card.minimum : card.maximum;
  return queueTarget(index, next);
}
static bool activateHoldTarget(int index)
{
  if(index>=0 && profile->cards[index].sensor)return false;
  if(index>=0 && profile->cards[index].alice.deviceId[0])return profile->cards[index].alice.holdScenario[0] && aliceCommand(index,0,generation,WidgetMqttAction::Hold);
  return index>=0 && brokerConnected && profile->cards[index].mqtt.holdTopic[0] &&
    widgetMqttCommand(index,0,generation,WidgetMqttAction::Hold);
}
bool widgetHold() { return activateHoldTarget(controlCard()); }
bool widgetTap()
{
  int controlled = controlCard();
  if (controlled >= 0)
  {
    activateTarget(controlled);
    return true;
  }
  if (launcherOpen)
  {
    if (!entryCount) return true;
    int selected = entries[selection];
    if (selected < 0) back();
    else if (profile->cards[selected].kind == WidgetKind::Group) { groupCard = selected; buildEntries(); }
    else { activeCard = selected; launcherOpen = false; }
    render(true, selected < 0 ? -1 : 1, true); return true;
  }
  if (widgetMediaActive()) return false;
  return true;
}
bool widgetRotate(int delta)
{
  int controlled = controlCard();
  if (controlled >= 0)
  {
    adjustTarget(controlled, delta / 2.0);
    return true;
  }
  if (launcherOpen)
  {
    int steps = delta / 2;
    if (entryCount) selection = ((selection + steps) % entryCount + entryCount) % entryCount;
    render(true, steps < 0 ? -1 : 1); return true;
  }
  if (widgetMediaActive()) return false;
  return true;
}
static void discardTransfer()
{
  if (transferBytes) { memset(transferBytes, 0, transferSize + 1); free(transferBytes); transferBytes = nullptr; }
  transferred = transferSize = 0;
}
static bool hex(const char *value, int size)
{
  if (!value || strlen(value) != size) return false;
  for (int i = 0; i < size; i++) if (!isxdigit((unsigned char)value[i])) return false;
  return true;
}
static void reply(bool wifi, const char *type, const char *hash, const char *transfer, const char *reason = nullptr)
{
  cJSON *root = cJSON_CreateObject(); cJSON_AddStringToObject(root, "type", type); cJSON_AddNumberToObject(root, "version", 1);
  cJSON_AddStringToObject(root, "value", hash ? hash : ""); cJSON_AddStringToObject(root, "transfer", transfer ? transfer : "");
  if (reason) cJSON_AddStringToObject(root, "reason", reason);
  char *json = cJSON_PrintUnformatted(root);
  if (json) { if (wifi) networkSend(json); else Serial.println(json); cJSON_free(json); }
  cJSON_Delete(root);
}
bool widgetReceive(cJSON *message, bool wifi)
{
  const char *type = text(message, "type");
  if (type && (!strcmp(type, "widget_open") || !strcmp(type, "widget_delta") ||
               !strcmp(type, "widget_activate") || !strcmp(type, "widget_hold")))
  {
    const char *id = text(message, "card"); int index = id ? findCard(*profile, id) : -1;
    const char *result = "invalid";
    if (index >= 0 && !strcmp(type, "widget_open"))
    {
      if (profile->cards[index].kind == WidgetKind::Group)
      { groupCard = index; launcherOpen = true; buildEntries(); }
      else { activeCard = index; launcherOpen = false; }
      render(true, widgetMediaActive() ? 1 : -1, true); result = "opened";
    }
    else if (index >= 0 && index == controlCard() && !widgetMediaActive())
    {
      if (!strcmp(type, "widget_delta"))
      {
        const auto *delta = field(message, "delta");
        if (cJSON_IsNumber(delta) && isfinite(delta->valuedouble) && floor(delta->valuedouble) == delta->valuedouble &&
            delta->valuedouble != 0 && delta->valuedouble >= -100 && delta->valuedouble <= 100)
        {
          result = adjustTarget(index, delta->valuedouble) ? "queued" : "unavailable";
        }
      }
      else if (!strcmp(type, "widget_activate"))
      {
        result = activateTarget(index) ? "queued" : "unavailable";
      }
      else if (!strcmp(type, "widget_hold"))
      {
        result = activateHoldTarget(index) ? "queued" : "unavailable";
      }
    }
    reply(wifi, "widget_ack", id ? id : "", "", result); return true;
  }
  if (!type || (strcmp(type, "profile_begin") && strcmp(type, "profile_chunk") && strcmp(type, "profile_end"))) return false;
  const char *hash = text(message, "value"), *transfer = text(message, "transfer");
  if (!hex(hash, 16) || !hex(transfer, 32)) return true;
  if (!strcmp(type, "profile_begin"))
  {
    const auto *bytes = field(message, "bytes");
    if (!cJSON_IsNumber(bytes) || bytes->valuedouble < 1 || bytes->valuedouble > ProfileLimit || floor(bytes->valuedouble) != bytes->valuedouble)
    { reply(wifi, "profile_error", hash, transfer, "Invalid profile size"); return true; }
    discardTransfer(); transferSize = bytes->valueint;
    transferBytes = (char *)heap_caps_calloc(transferSize + 1, 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!transferBytes) { transferSize = 0; reply(wifi, "profile_error", hash, transfer, "Profile memory unavailable"); return true; }
    strlcpy(transferHash, hash, sizeof(transferHash)); strlcpy(transferId, transfer, sizeof(transferId));
    transferWifi = wifi; transferAt = millis(); return true;
  }
  if (!transferBytes || wifi != transferWifi || strcmp(hash, transferHash) || strcmp(transfer, transferId))
  { reply(wifi, "profile_error", hash, transfer, "No matching profile transfer"); return true; }
  transferAt = millis();
  const char *error = nullptr;
  if (!strcmp(type, "profile_chunk"))
  {
    const auto *offset = field(message, "offset"); const char *data = text(message, "data"); size_t decoded = 0;
    if (!cJSON_IsNumber(offset) || offset->valuedouble != transferred || !data || strlen(data) < 1 || strlen(data) > 1024 || transferred >= transferSize)
      error = "Invalid profile chunk";
    else if (mbedtls_base64_decode((unsigned char *)transferBytes + transferred, transferSize - transferred,
                                   &decoded, (const unsigned char *)data, strlen(data)) || !decoded || decoded > 768)
      error = "Invalid profile chunk encoding";
    else transferred += decoded;
    if (error) { reply(wifi, "profile_error", hash, transfer, error); discardTransfer(); }
    return true;
  }
  char actual[17]; hashBytes(transferBytes, transferred, actual);
  if (transferred != transferSize || strcasecmp(actual, transferHash)) error = "Incomplete profile or hash mismatch";
  auto *candidate = error ? nullptr : (WidgetProfile *)heap_caps_calloc(1, sizeof(WidgetProfile), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!error && !candidate) error = "Profile memory unavailable";
  if (!error && !validate(transferBytes, transferSize, *candidate)) error = "Invalid profile";
  const bool unchanged = !strcmp(actual, profileHash);
  // Keep the selected save slot and runtime profile until the new slot is verified.
  if (!error && (!unchanged || !profilePersisted) && !persistProfile(transferBytes, transferSize, actual))
    error = "Profile persistence failed";
  if (!error) profilePersisted = true;
  if (!error && !unchanged)
  {
    char *saved = transferBytes; transferBytes = nullptr;
    applyProfile(*candidate, saved, actual);
  }
  if (candidate) { memset(candidate, 0, sizeof(*candidate)); free(candidate); }
  reply(wifi, error ? "profile_error" : "profile_ack", hash, transfer, error);
  discardTransfer(); return true;
}
void widgetLoop()
{
  if (transitionActive && (powerDisplaySleeping() || networkOtaActive())) finishTransition();
  if (transferBytes && (uint32_t)(millis() - transferAt) > 15000)
  { reply(transferWifi, "profile_error", transferHash, transferId, "Profile transfer timed out"); discardTransfer(); }
  bool changed=false;
  int focused=controlCard();
  for(int i=0;i<profile->count;i++){
    bool pending=pendingTargets[i].active;
    widgetPendingBase(pendingTargets[i],values[i],millis());
    if(i==focused && profile->cards[i].alice.range[0] && pending && !pendingTargets[i].active)changed=true;
  }
  const bool overview = honeycombActive();
  aliceOverview(overview && !powerDisplaySleeping());
  aliceFocus(!overview && focused>=0 && profile->cards[focused].alice.deviceId[0] ? focused : -1);
  for (int budget = 0; budget < 16; budget++)
  {
    AliceEvent event{};
    if (!alicePoll(event) && !widgetMqttPoll(event)) break;
    if (event.generation != generation) continue;
    if(event.status && event.index >= 0 && event.index < profile->count) {
      auto &card = profile->cards[event.index];
      card.statusKnown = event.available;
      card.deviceOnline = event.available && event.value != 0;
      if (card.sensor) available[event.index] = card.deviceOnline;
    }
    else if(event.property && event.index >= 0 && event.index < profile->count) {
      auto &card = profile->cards[event.index];
      if (card.sensor) {
        available[event.index] = event.available && (event.numericReading || utf8(event.readout,1,64));
        if (available[event.index]) {
          card.sensorNumeric = event.numericReading;
          if (event.numericReading) values[event.index] = event.value;
          strlcpy(card.propertyReadout,event.readout,sizeof(card.propertyReadout));
        }
      } else strlcpy(card.propertyReadout,event.readout,sizeof(card.propertyReadout));
    }
    else if (event.index < 0)
    {
      brokerConnected = event.available;
      if(brokerConnected)for(int j=0;j<profile->count;j++)
        if(profile->cards[j].mqtt.commandState && toggleStates[j]<0)toggleStates[j]=0;
      if (!event.available)
      for(int j=0;j<profile->count;j++){
        if(profile->cards[j].demo || profile->cards[j].sensorDemo[0] || profile->cards[j].alice.deviceId[0])continue;
        available[j]=false;pendingTargets[j].active=false;
        if(!profile->cards[j].mqtt.commandState)toggleStates[j]=-1;
      }
    }
    else if (event.index < profile->count && event.toggle)
      toggleStates[event.index] = event.available ? (int8_t)event.value : -1;
    else if (event.index < profile->count)
    {
      available[event.index] = event.available; values[event.index] = event.value;
      if (event.available) widgetPendingConfirm(pendingTargets[event.index], event.value, encoderStep(profile->cards[event.index]));
      else pendingTargets[event.index].active = false;
    }
    changed = true;
  }
  if (changed) { honeycombStatesChanged(); render(); }
}
void widgetDiagnostics(cJSON *root)
{
  aliceDiagnostics(root);
  cJSON_AddStringToObject(root, "profileHash", profileHash); cJSON_AddStringToObject(root, "profileRoom", profile->room);
  cJSON_AddStringToObject(root, "profileStart", profile->start);
  cJSON_AddStringToObject(root, "currentCard", launcherOpen && groupCard >= 0 ? profile->cards[groupCard].id : activeCard < 0 ? "" : profile->cards[activeCard].id);
  cJSON_AddStringToObject(root, "launcherGroup", groupCard < 0 ? "" : profile->cards[groupCard].id);
  cJSON_AddStringToObject(root, "selectedCard", launcherOpen && entryCount && entries[selection] >= 0 ? profile->cards[entries[selection]].id : "");
  cJSON_AddBoolToObject(root,"deviceArcVisible",!widgetMediaActive()&&!lv_obj_has_flag(leafArc,LV_OBJ_FLAG_HIDDEN));
  if (!widgetMediaActive() && !lv_obj_has_flag(overlay,LV_OBJ_FLAG_HIDDEN)) {
    if (!lv_obj_has_flag(leafArc,LV_OBJ_FLAG_HIDDEN)) cJSON_AddNumberToObject(root,"deviceArcValue",lv_arc_get_value(leafArc));
    auto *geometry = cJSON_AddObjectToObject(root,"cardTextBounds");
    const struct { const char *key; lv_obj_t *label; } labels[] = {
      {"title",caption}, {"reading",readout}, {"unit",heading}, {"hint",hint}
    };
    for (const auto &entry : labels) {
      if (lv_obj_has_flag(entry.label,LV_OBJ_FLAG_HIDDEN) || !lv_label_get_text(entry.label)[0]) continue;
      lv_area_t bounds;
      lv_obj_get_coords(entry.label,&bounds);
      const int rectangle[] = {bounds.x1,bounds.y1,bounds.x2,bounds.y2};
      cJSON_AddItemToObject(geometry,entry.key,cJSON_CreateIntArray(rectangle,4));
    }
  }
  int controlled = controlCard();
  cJSON_AddStringToObject(root, "controllableCard", controlled >= 0 ? profile->cards[controlled].id : "");
  cJSON_AddNumberToObject(root, "entryCount", entryCount);
  cJSON_AddNumberToObject(root, "entryIndex", selection);
  cJSON_AddStringToObject(root, "lightVisualState", lightVisualState);
  cJSON_AddBoolToObject(root, "topHeadingVisible", !lv_obj_has_flag(heading, LV_OBJ_FLAG_HIDDEN));
  int visual = launcherOpen ? (entryCount ? entries[selection] : -1) : activeCard;
  if (visual >= 0) {
    cJSON_AddStringToObject(root,"displayedGlyph",widgetCardGlyph(profile->cards[visual])->id);
    cJSON_AddStringToObject(root, "displayedCardIcon", profile->cards[visual].icon);
    cJSON_AddNumberToObject(root, "displayedCardColor", lv_color_to32(cardTint(profile->cards[visual])) & 0xFFFFFF);
  }
  cJSON_AddNumberToObject(root, "iconPackCount", sizeof(widgetGlyphs) / sizeof(widgetGlyphs[0]));
  lv_mem_monitor_t memory; lv_mem_monitor(&memory);
  cJSON_AddNumberToObject(root, "lvglFree", memory.free_size);
  cJSON_AddNumberToObject(root, "lvglFragmentation", memory.frag_pct);
  cJSON_AddBoolToObject(root, "transitionActive", transitionActive);
  cJSON_AddNumberToObject(root, "transitionCount", transitionCount);
  cJSON_AddStringToObject(root, "transitionAxis", transitionVertical ? "vertical" : "horizontal");
  cJSON_AddBoolToObject(root, "transitionCrossfade", transitionCrossfade);
  cJSON_AddBoolToObject(root, "profileCodecVerified", codecVerified);
  cJSON_AddBoolToObject(root, "launcherOpen", launcherOpen); cJSON_AddBoolToObject(root, "brokerConnected", brokerConnected);
  if (controlled >= 0 && (profile->cards[controlled].demoDimmer || profile->cards[controlled].demoThermostat || profile->cards[controlled].alice.deviceId[0] || brokerConnected) && available[controlled]) cJSON_AddNumberToObject(root, "currentValue", values[controlled]);
  if (controlled >= 0 && profile->cards[controlled].demoThermostat)
    cJSON_AddNumberToObject(root,"currentTemperature",profile->cards[controlled].currentTemperature);
  if (controlled >= 0 && !profile->cards[controlled].alice.tapCommand.type[0] && (profile->cards[controlled].demo || profile->cards[controlled].alice.deviceId[0] || brokerConnected) && toggleStates[controlled] >= 0) cJSON_AddBoolToObject(root, "currentSwitch", toggleStates[controlled]);
  if (controlled >= 0 && profile->cards[controlled].alice.property.type[0])
    cJSON_AddStringToObject(root,"currentProperty",profile->cards[controlled].propertyReadout);
  if (controlled >= 0 && profile->cards[controlled].sensor)
    cJSON_AddStringToObject(root,"sensorReadout",lv_label_get_text(readout));
  if (controlled >= 0 && profile->cards[controlled].alice.statusOnly && profile->cards[controlled].statusKnown)
    cJSON_AddBoolToObject(root,"currentOnline",profile->cards[controlled].deviceOnline);
}
char *widgetSafeProfile()
{
  if (!profileJson) return nullptr;
  cJSON *root = cJSON_Parse(profileJson); if (!root) return nullptr;
  auto *broker = cJSON_GetObjectItemCaseSensitive(root, "broker");
  if (broker) {cJSON_DeleteItemFromObjectCaseSensitive(broker,"password"); cJSON_DeleteItemFromObjectCaseSensitive(broker,"aliceCredential");}
  char *json = cJSON_PrintUnformatted(root); cJSON_Delete(root); return json;
}
