#pragma once
#include "rf_types.h"

// RF band table, the user-adjustable RF settings, and the transmit-permission rules.
// Persistent: settings are stored in flash (NVS) and survive restarts.

enum class RfBand : uint8_t { Low = 0, Medium = 1, High = 2 };
constexpr int RF_BAND_COUNT = 3;

struct RfBandInfo {
  const char *name;      // "Low", "Medium", "High"
  const char *rangeText; // "300-348"
  float minMHz;          // CC1101 tuning range for this band
  float maxMHz;
  uint8_t presetCount;
  float presets[2];
};

enum class RfRxMode : uint8_t { Packet = 0, RawOok = 1 };

struct RfSettings {
  RfBand band = RfBand::Medium;
  float freqMHz = RF_FREQ_MHZ;
  RfModulation modulation = RfModulation::Fsk2;  // Fsk2 or Ook are offered in the UI
  float bitRateKbps = RF_BITRATE_KBPS;
  float rxBwKHz = RF_RXBW_KHZ;
  int8_t powerDbm = RF_TX_POWER_DBM;
  RfRxMode rxMode = RfRxMode::Packet;
};

const RfBandInfo &rfBandInfo(RfBand b);

// True and the band if `mHz` lies inside one of the three CC1101 tuning ranges.
bool rfBandOf(float mHz, RfBand &band);

// Choices offered by the settings editors (CC1101-supported values).
extern const float kRfBitRates[];
extern const int kRfBitRateCount;
extern const float kRfRxBandwidths[];
extern const int kRfRxBandwidthCount;
// Valid output powers in ascending order; only the first rfPowerCount() entries (those up to
// RF_TX_POWER_MAX_DBM) are offered and allowed.
extern const int8_t kRfPowers[];
int rfPowerCount();

namespace RfSettingsStore {

// Loads from flash, falling back to (and validating against) the config.h defaults.
void load();
// Writes the current settings to flash.
void save();
// Live settings. Change them, then call save().
RfSettings &get();

// Radio parameters matching the current settings.
RfParams toParams();

// Moves the band and, if the frequency is not inside it, jumps to the band's first preset.
void setBand(RfBand b);

// Sets the frequency, clamped to the current band.
void setFrequency(float mHz);

// Whether transmitting at this frequency and power is permitted by the config.h limits.
// On false, `reason` is a short message for the OLED.
bool txAllowed(float freqMHz, int8_t powerDbm, const char *&reason);

}  // namespace RfSettingsStore
