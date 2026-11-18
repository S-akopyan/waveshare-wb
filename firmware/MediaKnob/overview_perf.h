#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { OverviewPerfCapacity = 192 };
typedef struct {
  uint32_t renderStart, renderUs, cacheUs, misses;
  uint32_t composeUs, waitUs, publishUs, completeUs, group, inputUs;
} OverviewPerfFrame;

// Render and staging run on the UI core. Only the publisher owns the final two
// fields after submission. Completion is the acquire/release fence for export.
extern OverviewPerfFrame overviewPerfFrames[OverviewPerfCapacity];
extern int overviewPerfCurrent;

#ifdef __cplusplus
}
#endif
