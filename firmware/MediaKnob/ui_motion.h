#pragma once
#include <lvgl.h>

static inline int uiMotionOffset(int direction, int progress)
{ return direction * 56 * (255 - progress) / 255; }

static inline void uiMotionConfigure(lv_anim_t *animation)
{
  lv_anim_set_time(animation, 280);
  lv_anim_set_path_cb(animation, lv_anim_path_ease_in_out);
}
