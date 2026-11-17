#pragma once
#include <Arduino.h>
#include <cJSON.h>
#include "lvgl.h"
#include "touch_policy.h"

enum class WidgetKind : uint8_t { Group, Media, Light, Climate, Scenario };
struct WidgetCard {
  char id[25], parent[25], name[49], icon[25], device[97], control[97], unit[49];
  WidgetKind kind;
  double minimum, maximum, step;
};
struct WidgetProfile {
  char room[49], start[25], host[1013], username[129], password[129];
  uint16_t port;
  uint8_t count;
  WidgetCard cards[48];
};
void widgetBegin();
void widgetLoop();
bool widgetReceive(cJSON *message, bool fromWifi);
bool widgetSwipe(TouchPolicy::Swipe direction);
bool widgetTap();
bool widgetRotate(int delta);
bool widgetMediaActive();
void widgetDiagnostics(cJSON *root);
char *widgetSafeProfile(); // caller uses cJSON_free
