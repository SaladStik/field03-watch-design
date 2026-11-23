#include "rf_pulse.h"

#include "mips_vm.h"

// The algorithms are MIPS32 assembly (rf_pulse_* in mips_program.h), run by the emulator.
// This file only moves the buffers in and out of emulator memory.
namespace RfPulse {

size_t build(const uint32_t *edgeUs, const uint8_t *level, size_t edges, uint16_t *out,
             size_t outMax) {
  const size_t room = outMax < edges ? outMax : edges;  // at most edges-1 durations come back
  const uint32_t pEdges = Mips::put(edgeUs, edges * sizeof(uint32_t));
  const uint32_t pLevel = Mips::put(level, edges);
  const uint32_t pOut = Mips::reserve(room * sizeof(uint16_t));
  uint32_t n = 0;
  if (!pEdges || !pLevel || !pOut ||
      !Mips::call("rf_pulse_build", {pEdges, pLevel, (uint32_t)edges, pOut, (uint32_t)room}, n))
    return 0;
  Mips::get(pOut, out, n * sizeof(uint16_t));
  return n;
}

bool plausible(const uint16_t *d, size_t count) {
  const uint32_t p = Mips::put(d, count * sizeof(uint16_t));
  uint32_t ok = 0;
  return p && Mips::call("rf_pulse_plausible", {p, (uint32_t)count}, ok) && ok;
}

uint32_t totalUs(const uint16_t *d, size_t count) {
  const uint32_t p = Mips::put(d, count * sizeof(uint16_t));
  uint32_t sum = 0;
  if (!p || !Mips::call("rf_pulse_total", {p, (uint32_t)count}, sum)) return 0;
  return sum;
}

}  // namespace RfPulse
