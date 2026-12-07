#pragma once
#include "rf_types.h"

// NUM_SLOTS RF recordings, kept in flash (slot_files.h). Completely independent of the IR
// SignalStore: saving here can never touch an IR recording. FIFO: when all slots are
// occupied the oldest recording is overwritten.
namespace RfStorage {

// Reads every slot from flash (boot, and after a USB import).
void load();

// Stores a copy (and saves it to flash), stamping it with the next sequence number. Returns the slot index used.
int save(const RfRecording &rec);

bool used(int slot);

// Renames a saved recording (cut to SLOT_NAME_MAX characters). No-op on an empty slot.
void rename(int slot, const char *name);

// nullptr if the slot is empty or out of range.
const RfRecording *get(int slot);

}  // namespace RfStorage
