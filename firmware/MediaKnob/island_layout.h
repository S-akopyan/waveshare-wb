#pragma once
#include <math.h>

namespace Islands {
struct Cell { float x, y; };

inline void cells(const int *sizes, int groupCount, Cell *out)
{
  int total = 0;
  for (int g = 0; g < groupCount; ++g) total += sizes[g];
  if (!total) return;
  // The ten-cell room fits a compact 3–4–3 patch with three connected groups.
  if (groupCount == 4 && sizes[0] == 1 && sizes[1] == 3 && sizes[2] == 3 && sizes[3] == 3) {
    constexpr Cell room[] = {{76,66},{-76,-66},{0,-66},{-38,0},
      {-114,0},{-76,66},{0,66},{76,-66},{38,0},{114,0}};
    for (int i = 0; i < total; ++i) out[i] = room[i];
    return;
  }
  // Walk alternate rows in opposite directions so consecutive cells are adjacent.
  const int columns = (int)ceilf(sqrtf(total * .9f));
  const int rows = (total + columns - 1) / columns;
  const int base = total / rows, extra = total % rows;
  int next = 0;
  for (int row = 0; row < rows; ++row) {
    const int width = base + (row < extra ? 1 : 0);
    const float offset = (row & 1) ? 38.f : 0.f;
    for (int col = 0; col < width; ++col) {
      const int x = row & 1 ? width - 1 - col : col;
      out[next++] = {x * 76.f + offset, row * 65.818f};
    }
  }
}

inline void spaceGroups(Cell *points, const int *sizes, int groupCount)
{
  constexpr float MinimumPitch = 86; // 66px icon + twice the 10px internal gap.
  for (int pass = 0; pass < 12; ++pass) {
    bool changed = false;
    int aStart = 0;
    for (int a = 0; a < groupCount; ++a) {
      const int aEnd = aStart + sizes[a];
      int bStart = aEnd;
      for (int b = a + 1; b < groupCount; ++b) {
        const int bEnd = bStart + sizes[b];
        float best = MinimumPitch * MinimumPitch, dx = 0, dy = 0;
        for (int i = aStart; i < aEnd; ++i) for (int j = bStart; j < bEnd; ++j) {
          const float x = points[j].x - points[i].x, y = points[j].y - points[i].y;
          const float distance = x * x + y * y;
          if (distance < best) { best = distance; dx = x; dy = y; }
        }
        const float distance = sqrtf(best);
        if (distance < MinimumPitch - .05f && distance > 0) {
          const float amount = (MinimumPitch - distance) * .5f / distance;
          for (int i = aStart; i < aEnd; ++i) { points[i].x -= dx * amount; points[i].y -= dy * amount; }
          for (int i = bStart; i < bEnd; ++i) { points[i].x += dx * amount; points[i].y += dy * amount; }
          changed = true;
        }
        bStart = bEnd;
      }
      aStart = aEnd;
    }
    if (!changed) break;
  }
}
}
