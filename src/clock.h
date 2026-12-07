#pragma once
#include <Arduino.h>

// The wall clock. Two modes:
//   - synced: after a Wi-Fi NTP sync (net_time.h) it reads the system time in the chosen zone,
//     so it is accurate and follows daylight saving
//   - free-running: set by hand (Clock menu > Set Time) and counted off millis() from there; it
//     drifts like any crystal clock and restarts from the last saved time after a reboot
// There is no RTC chip, so after a power cycle it is free-running until the next sync.
namespace Clock {

// Loads the last saved time from flash (00:00 if none saved yet).
void begin();

// Call every loop(). Non-blocking; only costs a millis() read and compare.
void tick();

// Follow the system clock (set by an NTP sync, net_time.h) in the current time zone from now on,
// instead of free-running. setTime() switches back to free-running.
void followSystemTime();
bool synced();

// Sets the time and saves it to flash.
void setTime(uint8_t hour, uint8_t minute);

// Seconds past the minute, 0-59.
uint8_t second();

// Formats as "HH:MM" (24 hour) into a buffer of at least 6 bytes.
void format(char *buf, size_t n);

// 12-hour display (saved). formatDisplay() gives "HH:MM" in the chosen format (12-hour: 01-12)
// and returns 'A' / 'P' in 12-hour mode, 0 in 24-hour mode.
bool hour12();
void setHour12(bool on);
char formatDisplay(char *buf, size_t n);

}  // namespace Clock
