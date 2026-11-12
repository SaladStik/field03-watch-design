#pragma once
#include "rf_settings.h"

// Frequency scanner: steps through one CC1101 band, measuring RSSI at each frequency.
// This detects signal ENERGY only. It does not decode anything, so a strong reading does not
// mean a packet could be received. Non-blocking: call update() every loop().
namespace RfScan {

struct State {
  bool running = false;
  RfBand band = RfBand::Medium;
  float freqMHz = 0;        // frequency being measured
  float rssiDbm = -127;     // latest reading
  float peakFreqMHz = 0;    // strongest frequency since the scan started
  float peakRssiDbm = -127;
  bool peakValid = false;
  float progress = 0;       // 0..1 through the current sweep
  uint32_t sweeps = 0;      // completed sweeps
};

// Starts scanning the given band. On failure returns false with a short message.
bool start(RfBand band, const char *&errorMsg);

// Stops and parks the radio in standby. The last state stays readable.
void stop();

// Advances the scan. Returns true whenever the displayed values changed.
bool update();

const State &state();

// True if the peak is at or above RF_SCAN_DETECT_DBM (energy present, not decoded).
bool activityDetected();

}  // namespace RfScan
