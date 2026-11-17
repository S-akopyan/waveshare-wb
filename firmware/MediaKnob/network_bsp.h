#pragma once
#include <Arduino.h>
#include <cJSON.h>

void networkBegin();
void networkLoop();
bool networkHandleUsb(cJSON *root);
bool networkSend(const char *line);
String networkHint();
bool networkApActive();
String networkApName();
String networkApPassword();
void companionReceiveNetworkLine(const char *line);
void companionUiDiagnostics(cJSON *root);

bool networkOtaActive();
