#pragma once
#include "widget_bsp.h"
enum class WidgetMqttAction : uint8_t { Number, On, Off, Hold, FixedTap };
struct WidgetMqttEvent {
  uint32_t generation; int index; bool available; double value; bool toggle = false;
  bool property = false, numericReading = false;
  char readout[96] = {};
};
void widgetMqttBegin();
void widgetMqttConfigure(const WidgetProfile &profile, uint32_t generation);
bool widgetMqttCommand(int index, double value, uint32_t generation, WidgetMqttAction action = WidgetMqttAction::Number);
bool widgetMqttPoll(WidgetMqttEvent &event);
