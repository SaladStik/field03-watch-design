#pragma once
#include <Arduino.h>

// Rotary encoder + push button input. Knows nothing about the UI.
namespace Controls {

enum class Event : uint8_t {
  None,
  Up,     // counter-clockwise (unless ENCODER_REVERSE)
  Down,   // clockwise
  Press,  // button pressed (one event per physical press)
};

// Configures pins and attaches the encoder interrupts.
void begin();

// Call every loop(). Returns at most one pending event per call, Event::None if idle.
// Rotation events are delivered before button presses.
Event poll();

}  // namespace Controls
