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
void powerBlankForRestart();
bool powerKnobInput();
bool powerCalibrateSupply(int cellMv, int cableMv);
void powerEncoderReady();
void powerShowWakeFrame();
enum class HapticCue : uint8_t { Tap = 1, Swipe = 58, Ring = 25, Wake = 10, Warning = 14 };
void powerHaptic(HapticCue cue = HapticCue::Tap);
void powerSetBrightness(int brightness);
int powerReceive(cJSON *message);
bool powerTakeChanged();
void powerAddState(cJSON *root);
void powerDiagnostics(cJSON *root);
int powerBrightness();
#endif
