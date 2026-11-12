#include "rf_pulse.h"

namespace RfPulse {

size_t build(const uint32_t *edgeUs, const uint8_t *level, size_t edges, uint16_t *out,
             size_t outMax) {
  // Start at the first rising edge: the pulse train begins with a mark.
  size_t start = 0;
  while (start < edges && level[start] != 1) start++;
  if (start + 1 >= edges) return 0;

  size_t n = 0;
  for (size_t i = start; i + 1 < edges && n < outMax; i++) {
    // Edges must alternate. If an interrupt was missed the train is unreliable: stop here.
    if (level[i + 1] == level[i]) break;
    const uint32_t d = edgeUs[i + 1] - edgeUs[i];
    out[n++] = d > 65535 ? 65535 : (uint16_t)d;
  }
  if (n > 0 && (n & 1) == 0) n--;  // keep it ending on a mark
  return n;
}

bool plausible(const uint16_t *d, size_t count) {
  if (count < RF_RAW_MIN_PULSES) return false;
  size_t good = 0;
  for (size_t i = 0; i < count; i++) {
    if (d[i] >= RF_RAW_MIN_PULSE_US) good++;
  }
  return good * 10 >= count * 7;  // at least 70% real pulses
}

uint32_t totalUs(const uint16_t *d, size_t count) {
  uint32_t sum = 0;
  for (size_t i = 0; i < count; i++) sum += d[i];
  return sum;
}

}  // namespace RfPulse
