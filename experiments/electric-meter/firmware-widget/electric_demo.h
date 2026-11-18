#pragma once
#include <cJSON.h>
void electricDemoBegin();
void electricDemoLoop(int delta);
bool electricDemoReceive(cJSON *message);
void electricDemoDiagnostics(cJSON *root);
bool electricDemoActive();
void electricDemoOpenOverview();
