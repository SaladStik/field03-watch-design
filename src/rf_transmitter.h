#pragma once
#include "rf_types.h"

// RF replay: sends a stored recording with the radio settings it was captured with.
// Non-blocking: start() begins the transmission, poll() reports when it finished.
namespace RfTx {

enum class State : uint8_t { Busy, Done, Failed };

// Applies the recording's radio settings and starts sending. False + message on failure.
bool start(const RfRecording &rec, const char *&errorMsg);

// Call every loop() until it returns Done or Failed (times out after RF_TX_TIMEOUT_MS).
State poll();

// Builds a codec-framed test packet (type TEST, running sequence number) with the default
// radio settings, for bench testing against a second compatible radio.
void buildTestBeacon(RfRecording &out);

}  // namespace RfTx
