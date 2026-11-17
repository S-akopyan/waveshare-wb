#pragma once
#include <stdbool.h>
#include <stdint.h>

// Independent directional active-low pulses, not quadrature. Tune from measured
// hardware if needed; defaults capture short pulses while rejecting contact bounce.
#ifndef KNOB_PULSE_MIN_LOW_US
#define KNOB_PULSE_MIN_LOW_US 150
#endif
#ifndef KNOB_PULSE_RETRIGGER_US
#define KNOB_PULSE_RETRIGGER_US 1000
#endif
#ifndef KNOB_PULSE_ATTR
#define KNOB_PULSE_ATTR
#endif
typedef struct {
    uint32_t lowAt, lastRise;
    bool high, trackingLow, acceptedRise;
} knob_pulse_policy_t;

static inline void KNOB_PULSE_ATTR knobPulseReset(knob_pulse_policy_t *p, bool high)
{
    p->lowAt = 0; p->lastRise = 0;
    p->high = high; p->trackingLow = false; p->acceptedRise = false;
}
static inline bool KNOB_PULSE_ATTR knobPulseEdge(knob_pulse_policy_t *p, bool high, uint32_t now)
{
    if (high == p->high) return false;
    p->high = high;
    if (!high) { p->lowAt = now; p->trackingLow = true; return false; }
    bool qualified = p->trackingLow && (uint32_t)(now - p->lowAt) >= KNOB_PULSE_MIN_LOW_US &&
        (!p->acceptedRise || (uint32_t)(now - p->lastRise) >= KNOB_PULSE_RETRIGGER_US);
    p->trackingLow = false;
    if (qualified) { p->lastRise = now; p->acceptedRise = true; }
    return qualified;
}
