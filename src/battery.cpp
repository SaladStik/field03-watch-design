#include "battery.h"

#include <Arduino.h>

#include "config.h"

namespace Battery {

uint16_t millivolts() {
  uint32_t sum = 0;
  for (int i = 0; i < 8; i++) sum += analogReadMilliVolts(PIN_BATTERY);
  return (uint16_t)(sum / 8 * BATTERY_DIVIDER);
}

int percent() {
  static int cached = -2;  // re-read every BATTERY_READ_MS: the level moves slowly
  static uint32_t lastMs = 0;
  if (cached != -2 && millis() - lastMs < BATTERY_READ_MS) return cached;
  lastMs = millis();
  // Resting 1-cell LiPo curve: mV at 100, 90, ... 0 %.
  static const uint16_t kCurve[] = {4200, 4060, 3980, 3920, 3870, 3820, 3790, 3770, 3740, 3680, 3300};
  const uint16_t mv = millivolts();
  cached = 0;
  if (mv < BATTERY_PRESENT_MV) cached = -1;
  else if (mv >= kCurve[0]) cached = 100;
  else
    for (int i = 1; i < 11; i++) {
      if (mv >= kCurve[i]) {
        cached = 100 - 10 * i + 10 * (mv - kCurve[i]) / (kCurve[i - 1] - kCurve[i]);
        break;
      }
    }
  return cached;
}

}  // namespace Battery
