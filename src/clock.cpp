#include "clock.h"

#include <Preferences.h>
#include <time.h>

namespace {

uint32_t gEpochSeconds = 0;  // seconds since midnight, wraps at 86400
uint32_t gBaseMs = 0;        // millis() value that gEpochSeconds corresponds to
uint32_t gLastSaveMs = 0;
bool gSynced = false;        // following the NTP-set system time
bool gHour12 = false;        // show 12-hour time with AM / PM
constexpr uint32_t SAVE_INTERVAL_MS = 60000;  // persist at most once a minute while idle

void save() {
  Preferences prefs;
  if (prefs.begin("flipper", false)) {
    prefs.putUInt("clockSec", gEpochSeconds);
    prefs.end();
  }
}

}  // namespace

namespace Clock {

void begin() {
  Preferences prefs;
  uint32_t sec = 0;
  if (prefs.begin("flipper", true)) {
    sec = prefs.getUInt("clockSec", 0);
    gHour12 = prefs.getUInt("clock12", 0) != 0;
    prefs.end();
  }
  gEpochSeconds = sec % 86400;
  gBaseMs = millis();
  gLastSaveMs = gBaseMs;
  char buf[6];
  format(buf, sizeof(buf));
  Serial.printf("[clock] loaded %s (free-running until set or synced: gear > Set Time / Wi-Fi)\n",
                buf);
}

void followSystemTime() {
  gSynced = true;
  tick();
  char buf[6];
  format(buf, sizeof(buf));
  Serial.printf("[clock] synced: %s\n", buf);
}

bool synced() { return gSynced; }

void tick() {
  if (gSynced) {
    const time_t t = time(nullptr);
    struct tm lt;
    localtime_r(&t, &lt);
    gEpochSeconds = (uint32_t)lt.tm_hour * 3600 + lt.tm_min * 60 + lt.tm_sec;
    return;
  }
  const uint32_t now = millis();
  const uint32_t elapsedSec = (now - gBaseMs) / 1000;
  if (elapsedSec == 0) return;
  gEpochSeconds = (gEpochSeconds + elapsedSec) % 86400;
  gBaseMs += elapsedSec * 1000;

  if (now - gLastSaveMs >= SAVE_INTERVAL_MS) {
    gLastSaveMs = now;
    save();
  }
}

void setTime(uint8_t hour, uint8_t minute) {
  gSynced = false;  // set by hand: free-running from here
  hour = hour % 24;
  minute = minute % 60;
  gEpochSeconds = (uint32_t)hour * 3600 + (uint32_t)minute * 60;
  gBaseMs = millis();
  save();
  char buf[6];
  format(buf, sizeof(buf));
  Serial.printf("[clock] set to %s\n", buf);
}

uint8_t second() { return gEpochSeconds % 60; }

bool hour12() { return gHour12; }

void setHour12(bool on) {
  gHour12 = on;
  Preferences prefs;
  if (prefs.begin("flipper", false)) {
    prefs.putUInt("clock12", on);
    prefs.end();
  }
}

char formatDisplay(char *buf, size_t n) {
  const uint8_t h = (gEpochSeconds / 3600) % 24;
  const uint8_t m = (gEpochSeconds / 60) % 60;
  if (!gHour12) {
    snprintf(buf, n, "%02u:%02u", h, m);
    return 0;
  }
  snprintf(buf, n, "%02u:%02u", h % 12 ? h % 12 : 12, m);  // 0:xx is 12 AM, 12:xx is 12 PM
  return h < 12 ? 'A' : 'P';
}

void format(char *buf, size_t n) {
  const uint8_t h = (gEpochSeconds / 3600) % 24;
  const uint8_t m = (gEpochSeconds / 60) % 60;
  snprintf(buf, n, "%02u:%02u", h, m);
}

}  // namespace Clock
