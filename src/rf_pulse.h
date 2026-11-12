#pragma once
#include "rf_types.h"

// Pulse-train algorithms for raw OOK captures. Pure functions, no hardware access:
// like rf_codec, this is a candidate for a later MIPS implementation.
namespace RfPulse {

// Converts GDO0 edge time-stamps (microseconds) and the level after each edge into
// alternating mark/space durations that start with a mark. A trailing space or an unfinished
// final pulse is dropped. Returns the number of durations written (0 if nothing usable).
size_t build(const uint32_t *edgeUs, const uint8_t *level, size_t edges, uint16_t *out,
             size_t outMax);

// Rejects captures that are probably receiver noise: too few pulses, or mostly glitches
// shorter than RF_RAW_MIN_PULSE_US.
bool plausible(const uint16_t *durations, size_t count);

// Total length of the pulse train in microseconds.
uint32_t totalUs(const uint16_t *durations, size_t count);

}  // namespace RfPulse
