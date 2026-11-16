#pragma once
#include <cJSON.h>
#include <lvgl.h>
void iconInit(lv_obj_t *parent);
void iconSetTarget(const char *target);
bool iconReceive(cJSON *message, bool fromWifi);
const char *iconCurrentHash();
void iconDiagnostics(cJSON *root);
