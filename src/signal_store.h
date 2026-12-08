#pragma once
#include "ir_signal.h"

// NUM_SLOTS IR recordings, kept in flash (slot_files.h). FIFO: when full, the oldest is
// overwritten.
namespace SignalStore {

// Reads every slot from flash (boot, and after a USB import).
void load();

// Stores a copy (and saves it to flash). Returns the slot index used.
int save(const IrSignal &sig);

bool used(int slot);

// Renames a saved recording (cut to SLOT_NAME_MAX characters). No-op on an empty slot.
void rename(int slot, const char *name);

// nullptr if the slot is empty or out of range.
const IrSignal *get(int slot);

}  // namespace SignalStore
