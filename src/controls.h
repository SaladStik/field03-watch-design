#pragma once
#include <Arduino.h>

// Rotary encoder + push buttons. Knows nothing about the UI.
namespace Controls {

enum class Event : uint8_t {
  None,
  Up,        // counter-clockwise (unless ENCODER_REVERSE)
  Down,      // clockwise
  Press,     // encoder push button
  RxButton,  // dedicated Receive button
  TxButton,  // dedicated Transmit button
};

// Configures pins and attaches the encoder interrupts.
void begin();

// Call every loop(). Returns at most one pending event per call, Event::None if idle.
// Order: rotation, then encoder press, then Receive, then Transmit.
Event poll();

}  // namespace Controls
