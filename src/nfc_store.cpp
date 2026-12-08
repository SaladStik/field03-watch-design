#include "nfc_store.h"

#include "slot_files.h"

#include <stdio.h>

namespace {
NfcCard gSlots[NUM_SLOTS];
int gNext = 0;
}  // namespace

namespace NfcStore {

void load() {
  gNext = -1;
  for (int i = 0; i < NUM_SLOTS; i++) {
    if (!SlotFiles::load(SlotKind::Nfc, i, &gSlots[i], sizeof(gSlots[i]))) gSlots[i] = NfcCard();
    if (!gSlots[i].valid && gNext < 0) gNext = i;  // fill empty slots first
  }
  // shortcut: when all slots are full the next save overwrites slot 1, not the oldest; keep a
  // save counter in the files if the FIFO order must survive a reboot.
  if (gNext < 0) gNext = 0;
}

int save(const NfcCard &card) {
  const int slot = gNext;
  gSlots[slot] = card;
  gSlots[slot].valid = true;
  SlotFiles::save(SlotKind::Nfc, slot, &gSlots[slot], sizeof(gSlots[slot]));
  gNext = (gNext + 1) % NUM_SLOTS;
  return slot;
}

bool used(int slot) { return slot >= 0 && slot < NUM_SLOTS && gSlots[slot].valid; }

void rename(int slot, const char *name) {
  if (used(slot)) {
    snprintf(gSlots[slot].name, sizeof(gSlots[slot].name), "%s", name);
    SlotFiles::save(SlotKind::Nfc, slot, &gSlots[slot], sizeof(gSlots[slot]));
  }
}

const NfcCard *get(int slot) { return used(slot) ? &gSlots[slot] : nullptr; }

}  // namespace NfcStore
