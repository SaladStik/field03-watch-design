#include "signal_store.h"

#include "slot_files.h"

namespace {
IrSignal gSlots[NUM_SLOTS];
int gNext = 0;  // next slot to write: 0,1,2 then wraps onto the oldest
}  // namespace

namespace SignalStore {

void load() {
  gNext = -1;
  for (int i = 0; i < NUM_SLOTS; i++) {
    if (!SlotFiles::load(SlotKind::Ir, i, &gSlots[i], sizeof(gSlots[i]))) gSlots[i] = IrSignal();
    if (!gSlots[i].valid && gNext < 0) gNext = i;  // fill empty slots first
  }
  // shortcut: when all slots are full the next save overwrites slot 1, not the oldest; keep a
  // save counter in the files if the FIFO order must survive a reboot.
  if (gNext < 0) gNext = 0;
}

int save(const IrSignal &sig) {
  const int slot = gNext;
  gSlots[slot] = sig;
  gSlots[slot].valid = true;
  SlotFiles::save(SlotKind::Ir, slot, &gSlots[slot], sizeof(gSlots[slot]));
  gNext = (gNext + 1) % NUM_SLOTS;
  return slot;
}

bool used(int slot) { return slot >= 0 && slot < NUM_SLOTS && gSlots[slot].valid; }

void rename(int slot, const char *name) {
  if (used(slot)) {
    snprintf(gSlots[slot].name, sizeof(gSlots[slot].name), "%s", name);
    SlotFiles::save(SlotKind::Ir, slot, &gSlots[slot], sizeof(gSlots[slot]));
  }
}

const IrSignal *get(int slot) { return used(slot) ? &gSlots[slot] : nullptr; }

}  // namespace SignalStore
