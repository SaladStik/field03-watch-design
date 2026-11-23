#include "signal_store.h"

namespace {
IrSignal gSlots[NUM_SLOTS];
int gNext = 0;  // next slot to write: 0,1,2 then wraps onto the oldest
}  // namespace

namespace SignalStore {

int save(const IrSignal &sig) {
  const int slot = gNext;
  gSlots[slot] = sig;
  gSlots[slot].valid = true;
  gNext = (gNext + 1) % NUM_SLOTS;
  return slot;
}

bool used(int slot) { return slot >= 0 && slot < NUM_SLOTS && gSlots[slot].valid; }

void rename(int slot, const char *name) {
  if (used(slot)) snprintf(gSlots[slot].name, sizeof(gSlots[slot].name), "%s", name);
}

const IrSignal *get(int slot) { return used(slot) ? &gSlots[slot] : nullptr; }

}  // namespace SignalStore
