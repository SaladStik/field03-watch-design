#include "rf_storage.h"

namespace {
RfRecording gSlots[NUM_SLOTS];
int gNext = 0;        // next slot to write: 0,1,2 then wraps onto the oldest
uint32_t gSeq = 0;    // recording sequence counter
}  // namespace

namespace RfStorage {

int save(const RfRecording &rec) {
  const int slot = gNext;
  gSlots[slot] = rec;
  gSlots[slot].valid = true;
  gSlots[slot].seq = ++gSeq;
  gNext = (gNext + 1) % NUM_SLOTS;
  return slot;
}

bool used(int slot) { return slot >= 0 && slot < NUM_SLOTS && gSlots[slot].valid; }

void rename(int slot, const char *name) {
  if (used(slot)) snprintf(gSlots[slot].name, sizeof(gSlots[slot].name), "%s", name);
}

const RfRecording *get(int slot) { return used(slot) ? &gSlots[slot] : nullptr; }

}  // namespace RfStorage
