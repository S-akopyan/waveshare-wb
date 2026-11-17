#pragma once
#include <stdbool.h>
#include <stdint.h>
#ifdef __cplusplus
#include <cJSON.h>
extern "C" {
#endif
bool powerDisplaySleeping(void);
bool powerTouchInput(bool pressed);
#ifdef __cplusplus
}
void powerBegin(int brightness);
void powerLoop(bool inhibited);
bool powerKnobInput();
void powerHaptic(uint8_t effect = 24);
void powerSetBrightness(int brightness);
int powerReceive(cJSON *message);
bool powerTakeChanged();
void powerAddState(cJSON *root);
void powerDiagnostics(cJSON *root);
int powerBrightness();
#endif
