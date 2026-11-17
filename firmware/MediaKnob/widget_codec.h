#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// Flag byte followed by eight tokens. Literal: one byte. Match: 12-bit
// backward distance (1..4095), 4-bit length minus 3 (3..18), little endian.
// Callers own all buffers; decoding never allocates from encoded lengths.
namespace WidgetCodec {
static size_t encode(const uint8_t *source, size_t length, uint8_t *output, size_t capacity)
{
  // Main-loop only; avoid putting the dictionary on the ESP32 task stack.
  static uint16_t positions[4096];
  memset(positions, 255, sizeof(positions));
  size_t at = 0, written = 0;
  while (at < length)
  {
    if (written >= capacity) return 0;
    size_t flagAt = written++; output[flagAt] = 0;
    for (int bit = 0; bit < 8 && at < length; bit++)
    {
      size_t match = 0, distance = 0;
      if (at + 2 < length)
      {
        unsigned hash = ((source[at] * 251u + source[at + 1]) * 251u + source[at + 2]) & 4095;
        int previous = positions[hash]; positions[hash] = (int)at;
        if (previous != 65535 && at - previous <= 4095)
        {
          distance = at - previous;
          while (match < 18 && at + match < length && source[previous + match] == source[at + match]) match++;
        }
      }
      if (match >= 3)
      {
        if (written + 2 > capacity) return 0;
        output[flagAt] |= 1 << bit;
        unsigned token = ((match - 3) << 12) | distance;
        output[written++] = token & 255; output[written++] = token >> 8;
        at += match;
      }
      else
      {
        if (written >= capacity) return 0;
        output[written++] = source[at++];
      }
    }
  }
  return written;
}
static bool decode(const uint8_t *source, size_t length, uint8_t *output, size_t expected)
{
  size_t at = 0, written = 0;
  while (written < expected)
  {
    if (at >= length) return false;
    unsigned flags = source[at++];
    for (int bit = 0; bit < 8 && written < expected; bit++)
    {
      if (flags & (1 << bit))
      {
        if (length - at < 2) return false;
        unsigned token = source[at] | (source[at + 1] << 8); at += 2;
        size_t distance = token & 4095, count = (token >> 12) + 3;
        if (!distance || distance > written || count > expected - written) return false;
        for (size_t i = 0; i < count; i++) { output[written] = output[written - distance]; written++; }
      }
      else
      {
        if (at >= length) return false;
        output[written++] = source[at++];
      }
      // Unused flags in the final group must be zero.
      if (written == expected && (flags >> (bit + 1))) return false;
    }
  }
  return at == length;
}
static bool selfTest()
{
  uint8_t source[256], packed[300], restored[256];
  for (int i = 0; i < 256; i++) source[i] = (uint8_t)(i < 128 ? i : i % 7);
  size_t size = encode(source, sizeof(source), packed, sizeof(packed));
  if (!size || !decode(packed, size, restored, sizeof(restored)) || memcmp(source, restored, sizeof(source))) return false;
  for (size_t cut = 0; cut < size; cut++) if (decode(packed, cut, restored, sizeof(restored))) return false;
  if (decode(packed, size, restored, sizeof(restored) - 1) || encode(source, sizeof(source), packed, 1)) return false;
  const uint8_t invalidDistance[] = {1, 1, 0};
  const uint8_t zeroDistance[] = {1, 0, 0};
  const uint8_t overrun[] = {2, 'a', 1, 240};
  if (decode(invalidDistance, sizeof(invalidDistance), restored, 3) ||
      decode(zeroDistance, sizeof(zeroDistance), restored, 3) || decode(overrun, sizeof(overrun), restored, 4)) return false;
  memset(source, 'a', sizeof(source));
  size = encode(source, sizeof(source), packed, sizeof(packed));
  return size > 0 && decode(packed, size, restored, sizeof(restored)) && !memcmp(source, restored, sizeof(source));
}
}
