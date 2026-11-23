#pragma once
#include "rf_types.h"

// RAM-only storage for NUM_SLOTS RF recordings. Completely independent of the IR
// SignalStore: saving here can never touch an IR recording. FIFO: when all slots are
// occupied the oldest recording is overwritten.
namespace RfStorage {

// Stores a copy, stamping it with the next sequence number. Returns the slot index used.
int save(const RfRecording &rec);

bool used(int slot);

// Renames a saved recording (cut to SLOT_NAME_MAX characters). No-op on an empty slot.
void rename(int slot, const char *name);

// nullptr if the slot is empty or out of range.
const RfRecording *get(int slot);

}  // namespace RfStorage
