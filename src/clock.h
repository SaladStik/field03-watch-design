#pragma once
#include <Arduino.h>

// A settable wall clock, kept by counting millis() since it was last set.
//
// There is no RTC chip and no WiFi/NTP in this project, so this is NOT a real-time-synced
// clock: you set it once (Main Menu > Set Clock) and it free-runs off the ESP32's internal
// timer from there. It drifts like any crystal-timed clock and resets to the last saved time
// (not to 00:00) on reboot, since the last time you set is kept in flash.
namespace Clock {

// Loads the last saved time from flash (00:00 if none saved yet).
void begin();

// Call every loop(). Non-blocking; only costs a millis() read and compare.
void tick();

// Sets the time and saves it to flash.
void setTime(uint8_t hour, uint8_t minute);

// Seconds past the minute, 0-59.
uint8_t second();

// Formats as "HH:MM" into a buffer of at least 6 bytes.
void format(char *buf, size_t n);

}  // namespace Clock
