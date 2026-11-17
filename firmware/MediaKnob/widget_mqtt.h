#pragma once
#include "widget_bsp.h"
struct WidgetMqttEvent { uint32_t generation; int index; bool available; double value; };
void widgetMqttBegin();
void widgetMqttConfigure(const WidgetProfile &profile, uint32_t generation);
bool widgetMqttCommand(int index, double value, uint32_t generation);
bool widgetMqttPoll(WidgetMqttEvent &event);
