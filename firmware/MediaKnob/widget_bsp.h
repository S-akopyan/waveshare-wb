#pragma once
#include <Arduino.h>
#include <cJSON.h>
#include "lvgl.h"
#include "touch_policy.h"
#include "widget_icons.h"
struct ImportedGlyph {
  WidgetGlyph glyph;
  WidgetGlyphStroke lines[8];
  uint8_t coords[8][40];
};

enum class WidgetKind : uint8_t { Group, Media, Light, Climate, Scenario };
constexpr int WidgetCardLimit = 100;
enum class WidgetTapMode : uint8_t { None, Toggle, Action, Range };
struct WidgetMqttBinding {
  bool custom, switchOnly, commandState;
  WidgetTapMode tap;
  char rangeState[241], rangeCommand[241], tapState[241], onTopic[241], offTopic[241];
  char onPayload[257], offPayload[257], onState[257], offState[257];
  char holdTopic[241], holdPayload[257];
  double quantum;
};
struct AliceTapCommand { char type[14], instance[33], valueJson[128]; };
struct AliceProperty { char type[6], instance[33], unit[17]; };
struct AliceBinding {
  char deviceId[65], range[33], holdScenario[65];
  bool toggle, relative, powerButton, statusOnly;
  AliceTapCommand tapCommand;
  AliceProperty property;
};
struct WidgetCard {
  AliceBinding alice;
  char propertyReadout[96];
  bool statusKnown, deviceOnline, demo, demoInitialOn;
  bool demoDimmer, demoThermostat;
  uint8_t demoBrightness;
  float currentTemperature, initialTemperatureTarget;
  bool sensor, sensorNumeric, sensorScale;
  uint8_t sensorDecimals;
  char sensorDemo[65];
  char id[25], parent[25], name[49], icon[25], device[97], control[97], unit[49];
  WidgetKind kind;
  char offIcon[25], mediaTap[11], mediaHold[11];
  bool customOffColor;
  ImportedGlyph customArt, offArt;
  uint32_t color, offColor;
  bool customColor;
  double minimum, maximum, step;
  double stepPercent;
  WidgetMqttBinding mqtt;
};
struct WidgetProfile {
  char aliceCredential[1100];
  char room[49], start[25], host[1013], username[129], password[129];
  uint16_t port;
  uint8_t count;
  uint8_t overviewTextSize;
  double encoderStepPercent;
  WidgetCard cards[WidgetCardLimit];
};
void widgetBegin();
void widgetLoop();
bool widgetReceive(cJSON *message, bool fromWifi);
bool widgetSwipe(TouchPolicy::Swipe direction);
bool widgetTap();
bool widgetHold();
bool widgetRotate(int delta);
bool widgetRotationEnabled();
bool widgetOpeningArc(int index,int &value,lv_color_t &tint);
bool widgetMediaActive();
const WidgetCard *widgetMediaCard();
void widgetMediaMuted(bool muted);
void widgetDiagnostics(cJSON *root);
char *widgetSafeProfile(); // caller uses cJSON_free
int widgetOverviewCount();
const WidgetCard *widgetOverviewCard(int index);
uint32_t widgetOverviewGeneration();
uint32_t widgetOverviewColor(int index);
uint8_t widgetOverviewTextSize();
bool widgetOverviewOpen(const char *id);

const WidgetGlyph *widgetCardGlyph(const WidgetCard &card);
