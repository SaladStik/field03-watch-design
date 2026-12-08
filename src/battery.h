#pragma once
#include <stdint.h>

// LiPo level through a 100k/100k divider on PIN_BATTERY (ADC1, so it works with Wi-Fi on).
namespace Battery {

// Millivolts at the cell, averaged; 0 if nothing is connected (or on USB with no battery).
uint16_t millivolts();
// 0-100 from a resting LiPo discharge curve, or -1 if no battery is detected.
int percent();

}  // namespace Battery
