#pragma once
#include "ir_signal.h"

// Temporary RAM-only storage for NUM_SLOTS recordings. FIFO: when full, the oldest
// is overwritten. Lost on reboot (persistent storage comes later).
namespace SignalStore {

// Stores a copy. Returns the slot index used.
int save(const IrSignal &sig);

bool used(int slot);

// Renames a saved recording (cut to SLOT_NAME_MAX characters). No-op on an empty slot.
void rename(int slot, const char *name);

// nullptr if the slot is empty or out of range.
const IrSignal *get(int slot);

}  // namespace SignalStore
