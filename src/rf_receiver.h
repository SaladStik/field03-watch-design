#pragma once
#include "rf_settings.h"
#include "rf_types.h"

// RF capture, in two modes:
//   Packet  - digital packets using the configured radio parameters (sync word, CRC...).
//   Raw OOK - pulse timings from simple on/off-keyed transmitters.
// Never touches the IR receiver. Neither mode decodes arbitrary protocols: Packet only sees
// transmitters that use compatible settings, and Raw OOK stores timings without interpreting them.
namespace RfRx {

enum class Status : uint8_t {
  None,    // nothing yet (includes dropped bad-CRC packets)
  Packet,  // a recording was captured into `out`
  Noise,   // Raw OOK only: a capture attempt was rejected as noise; errorMsg gives the
           // edge/pulse counts for display, `out` is left untouched
  Error,   // radio problem; see errorMsg
};

// Initialises the radio if needed, applies the current settings and starts listening.
// On failure returns false with a short message (e.g. "CC1101 not found").
bool start(RfRxMode mode, const char *&errorMsg);

// Stops listening and parks the radio in standby.
void stop();

// Call every loop() while listening. Non-blocking.
Status poll(RfRecording &out, const char *&errorMsg);

}  // namespace RfRx
