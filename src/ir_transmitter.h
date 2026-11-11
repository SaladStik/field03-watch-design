#pragma once
#include "ir_signal.h"

// IR replay interface. Takes a captured IrSignal and emits it; the library behind
// this header (Arduino-IRremote) can later be replaced by a MIPS assembly encoder.
namespace IrTx {

// Configures the TX pin (idle low = LED off). Safe to call with no LED connected.
void begin();

// True if this signal can be replayed faithfully. Otherwise `reason` explains why
// (the signal is never sent as a "best guess" NEC).
bool canReplay(const IrSignal &sig, const char *&reason);

// Sends the signal once. Blocks for the frame duration (about 70-110 ms for NEC).
// Returns false, sending nothing, if the signal is invalid or not replayable.
bool send(const IrSignal &sig);

}  // namespace IrTx
