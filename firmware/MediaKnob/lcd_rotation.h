#ifndef LCD_ROTATION_H
#define LCD_ROTATION_H
#include <stdint.h>

#define LCD_ROTATION_DEGREES 180
// The SH8601 has no MADCTL row mirror. LVGL rotates the existing partial
// draw buffers and transforms pointer coordinates once in indev_pointer_proc.
// The BSP must report native CST816 coordinates, bounded to valid pixels.
static inline uint16_t lcdTouchCoordinate(uint16_t raw, uint16_t extent)
{
    if (raw >= extent) raw = extent - 1;
    return raw;
}
#endif
