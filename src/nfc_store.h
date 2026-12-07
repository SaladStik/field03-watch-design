#pragma once
#include "nfc_card.h"

// NUM_SLOTS cards, kept in flash like SignalStore (slot_files.h). FIFO.
namespace NfcStore {

void load();                    // from flash (boot, and after a USB import)
int save(const NfcCard &card);  // returns the slot used
bool used(int slot);
void rename(int slot, const char *name);
const NfcCard *get(int slot);   // nullptr if empty

}  // namespace NfcStore
