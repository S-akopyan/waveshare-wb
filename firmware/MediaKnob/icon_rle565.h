#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Records are count U16LE followed by two opaque RGB565 bytes in the original
// raw wire order. The caller owns a scratch destination until hash validation.
static inline bool iconDecodeRle565(const uint8_t *src, size_t wireBytes, uint8_t *dst, size_t rawBytes)
{
  if (!src || !dst || !wireBytes || wireBytes % 4 || !rawBytes || rawBytes % 2) return false;
  size_t written = 0;
  for (size_t offset = 0; offset < wireBytes; offset += 4)
  {
    size_t count = src[offset] | ((size_t)src[offset + 1] << 8);
    if (!count || count > (rawBytes - written) / 2) return false;
    for (size_t pixel = 0; pixel < count; pixel++)
    {
      dst[written++] = src[offset + 2];
      dst[written++] = src[offset + 3];
    }
  }
  return written == rawBytes;
}
