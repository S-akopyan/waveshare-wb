#pragma once
#include "honeycomb_model.h"

namespace Islands {
using Cell = Honeycomb::Point;

inline void cells(const int *sizes, int groupCount, Cell *out, Cell *centers, float *radii)
{
  constexpr float GroupGap = 27.f;
  constexpr float Diameter = 66.f;
  constexpr float AnchorStep = .64f;
  int next = 0;
  for (int group = 0; group < groupCount; ++group) {
    const int start = next;
    Cell mean{};
    for (int i = 0; i < sizes[group]; ++i) {
      const auto point = Honeycomb::position(i);
      out[next++] = point;
      mean.x += point.x;
      mean.y += point.y;
    }
    mean.x /= sizes[group];
    mean.y /= sizes[group];
    float radius = 0;
    for (int i = start; i < next; ++i) {
      out[i].x -= mean.x;
      out[i].y -= mean.y;
      radius = fmaxf(radius, hypotf(out[i].x, out[i].y));
    }

    // Pack each room as an intact island. Candidate anchors spiral outwards
    // from the center, so adding rooms cannot stretch them into a row.
    Cell anchor{};
    for (int candidate = 0;; ++candidate) {
      const auto point = Honeycomb::position(candidate);
      anchor = {point.x * AnchorStep, point.y * AnchorStep};
      bool fits = true;
      for (int previous = 0; previous < group; ++previous) {
        const float dx = anchor.x - centers[previous].x;
        const float dy = anchor.y - centers[previous].y;
        const float minimum = radius + radii[previous] + Diameter + GroupGap;
        if (dx * dx + dy * dy < minimum * minimum) {
          fits = false;
          break;
        }
      }
      if (fits) break;
    }
    centers[group] = anchor;
    radii[group] = radius;
    for (int i = start; i < next; ++i) {
      out[i].x += anchor.x;
      out[i].y += anchor.y;
    }
  }
}
}
