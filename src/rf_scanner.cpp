#include "rf_scanner.h"

#include "rf_radio.h"

namespace {

RfScan::State gState;
uint32_t gStepStartMs = 0;

// Retune to `f` and listen. setFrequency() leaves the chip idle, so receive is re-entered.
bool hopTo(float f) {
  gState.freqMHz = f;
  gStepStartMs = millis();
  return RfRadio::tune(f) && RfRadio::startReceive();
}

}  // namespace

namespace RfScan {

bool start(RfBand band, const char *&errorMsg) {
  if (!RfRadio::ready() && !RfRadio::begin()) {
    errorMsg = "CC1101 not found";
    return false;
  }
  // Scan with OOK and a wide channel filter so one hop covers about one step.
  RfParams p = RfRadio::defaults();
  p.modulation = RfModulation::Ook;
  p.rxBwKHz = RF_SCAN_RXBW_KHZ;
  p.freqMHz = rfBandInfo(band).minMHz;
  if (!RfRadio::apply(p)) {
    errorMsg = "Radio config error";
    return false;
  }

  gState = State();
  gState.band = band;
  gState.running = true;
  if (!hopTo(rfBandInfo(band).minMHz)) {
    gState.running = false;
    errorMsg = "Scan start failed";
    return false;
  }
  Serial.printf("[scan] %s band %.1f-%.1f MHz, step %.2f MHz, dwell %lu ms\n",
                rfBandInfo(band).name, rfBandInfo(band).minMHz, rfBandInfo(band).maxMHz,
                RF_SCAN_STEP_MHZ, (unsigned long)RF_SCAN_DWELL_MS);
  return true;
}

void stop() {
  if (!gState.running) return;
  gState.running = false;
  RfRadio::standby();
  if (gState.peakValid) {
    Serial.printf("[scan] stopped. peak %.2f MHz at %.0f dBm (energy only, not decoded)\n",
                  gState.peakFreqMHz, gState.peakRssiDbm);
  }
}

bool update() {
  if (!gState.running) return false;
  if (millis() - gStepStartMs < RF_SCAN_DWELL_MS) return false;

  const RfBandInfo &band = rfBandInfo(gState.band);
  gState.rssiDbm = RfRadio::rssi();
  if (!gState.peakValid || gState.rssiDbm > gState.peakRssiDbm) {
    gState.peakValid = true;
    gState.peakRssiDbm = gState.rssiDbm;
    gState.peakFreqMHz = gState.freqMHz;
    Serial.printf("[scan] new peak %.2f MHz  %.0f dBm\n", gState.peakFreqMHz, gState.peakRssiDbm);
  }
  gState.progress = (gState.freqMHz - band.minMHz) / (band.maxMHz - band.minMHz);

  float next = gState.freqMHz + RF_SCAN_STEP_MHZ;
  if (next > band.maxMHz) {
    next = band.minMHz;  // sweep finished: start over
    gState.sweeps++;
  }
  if (!hopTo(next)) {
    Serial.println("[scan] radio error, stopping");
    gState.running = false;
  }
  return true;
}

const State &state() { return gState; }

bool activityDetected() { return gState.peakValid && gState.peakRssiDbm >= RF_SCAN_DETECT_DBM; }

}  // namespace RfScan
