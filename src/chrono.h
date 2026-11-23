#pragma once
#include <Arduino.h>

// Stopwatch and countdown timer. Both keep running in the background whatever screen is
// showing (and with the screen asleep); they only count millis(), nothing else.
namespace Stopwatch {
void startStop();
void reset();  // back to 0, stopped
bool running();
uint32_t elapsedMs();
}  // namespace Stopwatch

namespace Countdown {
void set(uint32_t ms);  // stops and loads a new duration
uint32_t duration();
void startPause();      // starting a finished timer restarts it from the full duration
bool running();
uint32_t remainingMs();
// True exactly once, on the first call after it reaches 0 (then it is stopped at 0).
bool expired();
}  // namespace Countdown
