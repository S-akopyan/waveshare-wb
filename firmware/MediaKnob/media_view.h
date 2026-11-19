#pragma once
#include <lvgl.h>
#include <cJSON.h>

struct MediaIconLayout { int x, y, size; };
static inline MediaIconLayout mediaIconLayout(bool master)
{ return master ? MediaIconLayout{92, 48, 176} : MediaIconLayout{48, 48, 264}; }
void mediaViewBegin(lv_obj_t *parent);
lv_obj_t *mediaViewContent(bool outgoing = false);
void mediaViewState(const char *id, const char *title, const char *artist, const char *playback, const char *metadataKey);
bool mediaViewReceiveText(cJSON *message, bool wifi);
void mediaViewSwipe(int direction);
bool mediaViewOpeningArc(int &value,lv_color_t &color);
void mediaViewAttachArc(lv_obj_t *arc);
void mediaViewVolume(const char *id, int value, bool muted);
bool mediaViewCapture();
void mediaViewCommit(const char *id);
void mediaViewLoop();
void mediaViewDiagnostics(cJSON *root);

void mediaViewColors(uint32_t active,uint32_t muted);
