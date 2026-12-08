#pragma once
#include "ir_signal.h"

// IR capture/decode interface. Everything behind this header (currently the
// Arduino-IRremote library) can be swapped for a MIPS assembly decoder later.
namespace IrRx {

enum class Status : uint8_t {
  None,    // nothing (yet) - includes ignored repeat frames and noise
  Signal,  // a usable signal was decoded into `out`
  Error,   // a frame arrived but could not be decoded; see errorMsg
};

// Starts sampling the receiver pin. The first call initialises the library.
// Frames arriving in the first IR_HOLDOFF_MS are discarded (stops a still-held
// remote button from instantly re-triggering after Retry).
void start();

// Stops sampling. The pin is left idle so nothing else is disturbed.
void stop();

// Call every loop() while started. Non-blocking.
Status poll(IrSignal &out, const char *&errorMsg);

}  // namespace IrRx
