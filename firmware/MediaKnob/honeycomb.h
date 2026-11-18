#pragma once
#include <lvgl.h>
#include <cJSON.h>
void honeycombBegin(lv_obj_t *screen,void (*open)(int,const char *),void (*back)());
bool honeycombShow();
void honeycombHide();
bool honeycombActive();
void honeycombStatesChanged();
void honeycombLoop(int delta);
bool honeycombReceive(cJSON *message);
void honeycombDiagnostics(cJSON *root);

void honeycombTracePage(cJSON *trace,int offset);
bool honeycombAnimating();
bool honeycombArmTouchTrace();
