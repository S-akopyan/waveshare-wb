#ifndef ICON_RESAMPLE565_H
#define ICON_RESAMPLE565_H
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

// Wire RGB565 and LV_COLOR_16_SWAP=1 both store the most significant byte first.
static inline uint16_t iconRead565(const uint8_t *source, size_t offset)
{
  return (source[offset] << 8) | source[offset + 1];
}
static inline uint32_t iconBilinearChannel(uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t fx, uint32_t fy)
{
  return (a * (256 - fx) * (256 - fy) + b * fx * (256 - fy) +
          c * (256 - fx) * fy + d * fx * fy + 32768) >> 16;
}

// Fixed-point bilinear interpolation is paid once when an image is committed,
// rather than invoking LVGL's transform/mask rasterizer on every swipe frame.
static inline bool iconResample565(const uint8_t *source, size_t sourceBytes, int sourceSize,
                                   uint8_t *destination, size_t destinationBytes, int destinationSize)
{
  if (!source || !destination || source == destination || sourceSize < 1 || sourceSize > 320 ||
      destinationSize < 1 || destinationSize > 264 ||
      sourceBytes < (size_t)sourceSize * sourceSize * 2 ||
      destinationBytes < (size_t)destinationSize * destinationSize * 2) return false;
  for (int y = 0; y < destinationSize; ++y) {
    uint32_t sy = destinationSize == 1 ? 0 : (uint32_t)y * (sourceSize - 1) * 256 / (destinationSize - 1);
    int y0 = sy >> 8, y1 = y0 + 1 < sourceSize ? y0 + 1 : y0;
    uint32_t fy = sy & 255;
    for (int x = 0; x < destinationSize; ++x) {
      uint32_t sx = destinationSize == 1 ? 0 : (uint32_t)x * (sourceSize - 1) * 256 / (destinationSize - 1);
      int x0 = sx >> 8, x1 = x0 + 1 < sourceSize ? x0 + 1 : x0;
      uint32_t fx = sx & 255;
      uint16_t a = iconRead565(source, (y0 * sourceSize + x0) * 2);
      uint16_t b = iconRead565(source, (y0 * sourceSize + x1) * 2);
      uint16_t c = iconRead565(source, (y1 * sourceSize + x0) * 2);
      uint16_t d = iconRead565(source, (y1 * sourceSize + x1) * 2);
      uint32_t r = iconBilinearChannel(a >> 11, b >> 11, c >> 11, d >> 11, fx, fy);
      uint32_t g = iconBilinearChannel((a >> 5) & 63, (b >> 5) & 63, (c >> 5) & 63, (d >> 5) & 63, fx, fy);
      uint32_t blue = iconBilinearChannel(a & 31, b & 31, c & 31, d & 31, fx, fy);
      uint16_t color = (r << 11) | (g << 5) | blue;
      size_t offset = (y * destinationSize + x) * 2;
      destination[offset] = color >> 8;
      destination[offset + 1] = color & 255;
    }
  }
  return true;
}

static inline void iconClip565Circle(uint8_t *sprite, int size, int left, int top)
{
  // The former 296px circular holder was centered at (180,180). Prepaint its
  // exterior in the card's #09090B background (RGB565 0841) once per commit.
  for (int y = 0; y < size; ++y) {
    int dy = top + y - 180;
    for (int x = 0; x < size; ++x) {
      int dx = left + x - 180;
      if (dx * dx + dy * dy > 148 * 148) {
        size_t offset = (y * size + x) * 2;
        sprite[offset] = 0x08; sprite[offset + 1] = 0x41;
      }
    }
  }
}
#endif
