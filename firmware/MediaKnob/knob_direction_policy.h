#pragma once
#include <stdbool.h>
#include <stdint.h>
#ifndef KNOB_PULSE_ATTR
#define KNOB_PULSE_ATTR
#endif

// Keep short-pulse capture. Debounce spacing is independent of pulse width.
// A reversal needs a longer guard because the other switch can chatter at
// the boundary. Neither guard waits for rendering or the 280ms animation.
typedef struct { uint32_t lastAt; int direction; bool accepted; } knob_direction_policy_t;
static inline bool KNOB_PULSE_ATTR knobDirectionAccept(knob_direction_policy_t *p, int direction, uint32_t now)
{
    uint32_t guard = direction == p->direction ? 6000 : 12000;
    if (p->accepted && (uint32_t)(now - p->lastAt) < guard) return false;
    p->lastAt = now; p->direction = direction; p->accepted = true;
    return true;
}
