#include "chrono.h"

namespace {
bool gSwRunning = false;
uint32_t gSwStartMs = 0;  // millis() when (re)started
uint32_t gSwBankMs = 0;   // time accumulated before the current run

bool gCdRunning = false;
uint32_t gCdDurationMs = 5 * 60 * 1000UL;  // 5:00 until the user sets one
uint32_t gCdLeftMs = gCdDurationMs;         // remaining when last paused/started
uint32_t gCdStartMs = 0;
}  // namespace

namespace Stopwatch {

void startStop() {
  if (gSwRunning) gSwBankMs += millis() - gSwStartMs;
  else gSwStartMs = millis();
  gSwRunning = !gSwRunning;
}

void reset() {
  gSwRunning = false;
  gSwBankMs = 0;
}

bool running() { return gSwRunning; }

uint32_t elapsedMs() { return gSwBankMs + (gSwRunning ? millis() - gSwStartMs : 0); }

}  // namespace Stopwatch

namespace Countdown {

void set(uint32_t ms) {
  gCdRunning = false;
  gCdDurationMs = gCdLeftMs = ms;
}

uint32_t duration() { return gCdDurationMs; }

uint32_t remainingMs() {
  if (!gCdRunning) return gCdLeftMs;
  const uint32_t ran = millis() - gCdStartMs;
  return ran >= gCdLeftMs ? 0 : gCdLeftMs - ran;
}

void startPause() {
  if (gCdRunning) {
    gCdLeftMs = remainingMs();
    gCdRunning = false;
    return;
  }
  if (gCdLeftMs == 0) gCdLeftMs = gCdDurationMs;
  if (gCdLeftMs == 0) return;  // nothing set
  gCdStartMs = millis();
  gCdRunning = true;
}

bool running() { return gCdRunning; }

bool expired() {
  if (!gCdRunning || remainingMs() > 0) return false;
  gCdRunning = false;
  gCdLeftMs = 0;
  return true;
}

}  // namespace Countdown
