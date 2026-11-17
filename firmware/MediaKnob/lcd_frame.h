#ifndef LCD_FRAME_H
#define LCD_FRAME_H
#include <stdint.h>
#include <stddef.h>
#include <string.h>

// Input rectangles already have LVGL's software 180-degree rotation applied.
// Keep unchanged pixels so a later dirty refresh can publish one coherent image.
static inline void lcdFrameCopy(uint16_t *frame, int stride, int x1, int y1,
                                int x2, int y2, const uint16_t *pixels)
{
    int width = x2 - x1 + 1;
    for (int y = y1; y <= y2; ++y) {
        memcpy(frame + y * stride + x1, pixels + (y - y1) * width, width * sizeof(uint16_t));
    }
}
#endif
