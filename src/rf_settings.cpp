#include "rf_settings.h"

#include <Preferences.h>
#include <math.h>

namespace {

const RfBandInfo kBands[RF_BAND_COUNT] = {
    {"Low", "300-348", 300.0f, 348.0f, 1, {315.0f, 0}},
    {"Medium", "387-464", 387.0f, 464.0f, 1, {433.92f, 0}},
    {"High", "779-928", 779.0f, 928.0f, 2, {868.0f, 915.0f}},
};

constexpr uint8_t kStoreVersion = 1;

struct Blob {
  uint8_t version;
  RfSettings s;
};

RfSettings gSettings;
Preferences gPrefs;

bool inList(const float *list, int n, float v) {
  for (int i = 0; i < n; i++) {
    if (fabsf(list[i] - v) < 0.01f) return true;
  }
  return false;
}

// Brings any loaded or edited settings back into a valid, supported state.
void sanitize(RfSettings &s) {
  if ((uint8_t)s.band >= RF_BAND_COUNT) s.band = RfBand::Medium;
  const RfBandInfo &b = rfBandInfo(s.band);
  if (!(s.freqMHz >= b.minMHz && s.freqMHz <= b.maxMHz)) s.freqMHz = b.presets[0];
  if (s.modulation != RfModulation::Ook && s.modulation != RfModulation::Fsk2) {
    s.modulation = RfModulation::Fsk2;
  }
  if (!inList(kRfBitRates, kRfBitRateCount, s.bitRateKbps)) s.bitRateKbps = RF_BITRATE_KBPS;
  if (!inList(kRfRxBandwidths, kRfRxBandwidthCount, s.rxBwKHz)) s.rxBwKHz = RF_RXBW_KHZ;
  bool powerOk = false;
  for (int i = 0; i < rfPowerCount(); i++) powerOk |= (kRfPowers[i] == s.powerDbm);
  if (!powerOk) s.powerDbm = kRfPowers[rfPowerCount() - 1];
  if ((uint8_t)s.rxMode > 1) s.rxMode = RfRxMode::Packet;
}

}  // namespace

// CC1101 data rates that behave well across modulations.
const float kRfBitRates[] = {1.2f, 2.4f, 4.8f, 9.6f, 19.2f, 38.4f, 76.8f, 115.2f};
const int kRfBitRateCount = sizeof(kRfBitRates) / sizeof(kRfBitRates[0]);

// The CC1101's discrete receiver channel bandwidths (kHz).
const float kRfRxBandwidths[] = {58.0f,  68.0f,  81.0f,  102.0f, 116.0f, 135.0f, 162.0f, 203.0f,
                                 232.0f, 270.0f, 325.0f, 406.0f, 464.0f, 541.0f, 650.0f, 812.0f};
const int kRfRxBandwidthCount = sizeof(kRfRxBandwidths) / sizeof(kRfRxBandwidths[0]);

// Output powers the CC1101 accepts in all three bands. Only entries up to RF_TX_POWER_MAX_DBM
// are offered or allowed; rfPowerCount() says how many.
const int8_t kRfPowers[] = {-30, -20, -15, -10, -6, 0, 5, 7, 10};

int rfPowerCount() {
  int n = 0;
  for (int8_t p : kRfPowers) {
    if (p <= RF_TX_POWER_MAX_DBM) n++;
  }
  return n > 0 ? n : 1;  // always offer at least the lowest power
}

const RfBandInfo &rfBandInfo(RfBand b) { return kBands[(uint8_t)b < RF_BAND_COUNT ? (uint8_t)b : 1]; }

bool rfBandOf(float mHz, RfBand &band) {
  for (int i = 0; i < RF_BAND_COUNT; i++) {
    if (mHz >= kBands[i].minMHz && mHz <= kBands[i].maxMHz) {
      band = (RfBand)i;
      return true;
    }
  }
  return false;
}

namespace RfSettingsStore {

RfSettings &get() { return gSettings; }

void load() {
  RfSettings s;  // defaults from config.h
  Blob b;
  if (gPrefs.begin("flipper", true)) {
    if (gPrefs.getBytesLength("rfcfg") == sizeof(Blob) &&
        gPrefs.getBytes("rfcfg", &b, sizeof(Blob)) == sizeof(Blob) && b.version == kStoreVersion) {
      s = b.s;
      Serial.println("[cfg] RF settings loaded from flash");
    } else {
      Serial.println("[cfg] no saved RF settings, using defaults");
    }
    gPrefs.end();
  } else {
    Serial.println("[cfg] flash settings unavailable, using defaults");
  }
  sanitize(s);
  gSettings = s;
  Serial.printf("[cfg] RF: %s band, %.2f MHz, %s, %.1f kbps, bw %.0f kHz, %d dBm\n",
                rfBandInfo(s.band).name, s.freqMHz, rfModulationName(s.modulation), s.bitRateKbps,
                s.rxBwKHz, s.powerDbm);
}

void save() {
  sanitize(gSettings);
  Blob b = {kStoreVersion, gSettings};
  if (gPrefs.begin("flipper", false)) {
    gPrefs.putBytes("rfcfg", &b, sizeof(Blob));
    gPrefs.end();
    Serial.println("[cfg] RF settings saved");
  } else {
    Serial.println("[cfg] could not save RF settings");
  }
}

RfParams toParams() {
  const RfSettings &s = gSettings;
  RfParams p;
  p.freqMHz = s.freqMHz;
  p.bitRateKbps = s.bitRateKbps;
  p.devKHz = RF_DEV_KHZ;
  p.rxBwKHz = s.rxBwKHz;
  p.powerDbm = s.powerDbm;
  p.modulation = s.modulation;
  p.syncH = RF_SYNC_H;
  p.syncL = RF_SYNC_L;
  return p;
}

void setBand(RfBand b) {
  gSettings.band = b;
  const RfBandInfo &info = rfBandInfo(b);
  if (!(gSettings.freqMHz >= info.minMHz && gSettings.freqMHz <= info.maxMHz)) {
    gSettings.freqMHz = info.presets[0];
  }
}

void setFrequency(float mHz) {
  const RfBandInfo &info = rfBandInfo(gSettings.band);
  if (mHz < info.minMHz) mHz = info.minMHz;
  if (mHz > info.maxMHz) mHz = info.maxMHz;
  gSettings.freqMHz = roundf(mHz * 100.0f) / 100.0f;
}

bool txAllowed(float f, int8_t powerDbm, const char *&reason) {
  if (powerDbm > RF_TX_POWER_MAX_DBM) {
    reason = "Power above limit";
    return false;
  }
  RfBand band;
  if (!rfBandOf(f, band)) {
    reason = "Unsupported freq";
    return false;
  }
  bool enabled = false;
  bool inWindow = false;
  switch (band) {
    case RfBand::Low:
      enabled = RF_TX_ENABLE_LOW;
      inWindow = f >= RF_TX_LOW_MIN && f <= RF_TX_LOW_MAX;
      break;
    case RfBand::Medium:
      enabled = RF_TX_ENABLE_MEDIUM;
      inWindow = f >= RF_TX_MEDIUM_MIN && f <= RF_TX_MEDIUM_MAX;
      break;
    case RfBand::High:
      enabled = RF_TX_ENABLE_HIGH;
      inWindow = (f >= RF_TX_HIGH_A_MIN && f <= RF_TX_HIGH_A_MAX) ||
                 (f >= RF_TX_HIGH_B_MIN && f <= RF_TX_HIGH_B_MAX);
      break;
  }
  if (!enabled) {
    reason = "Band TX disabled";
    return false;
  }
  if (!inWindow) {
    reason = "Outside TX window";
    return false;
  }
  return true;
}

}  // namespace RfSettingsStore
