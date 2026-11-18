#pragma once
#include "widget_mqtt.h"

void aliceConfigure(const WidgetProfile &profile, uint32_t generation);
bool aliceCommand(int index, double value, uint32_t generation,
                  WidgetMqttAction action = WidgetMqttAction::Number);
struct AliceEvent : WidgetMqttEvent {
  bool property, status;
  char readout[96];
};
bool alicePoll(AliceEvent &event);
void aliceFocus(int index);
void aliceOverview(bool visible);
void aliceDiagnostics(cJSON *root);
