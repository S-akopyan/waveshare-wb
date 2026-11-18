#pragma once
#include <Arduino.h>
#include <cJSON.h>

void networkBegin();
bool networkAliceKey(uint8_t key[32]);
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
