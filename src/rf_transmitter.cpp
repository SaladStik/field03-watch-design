#include "rf_transmitter.h"

#include "rf_codec.h"
#include "rf_radio.h"
#include "rf_settings.h"

namespace {
uint32_t gStartMs = 0;
uint8_t gBeaconSeq = 0;
bool gRawDone = false;  // raw replay is synchronous: poll() reports Done on the next call
}  // namespace

namespace RfTx {

bool start(const RfRecording &rec, const char *&errorMsg) {
  const bool raw = rec.kind == RfKind::RawOok;
  if (!rec.valid || (raw ? rec.pulseCount == 0 : (rec.len == 0 || rec.len > RF_MAX_PACKET))) {
    errorMsg = "No valid signal";
    return false;
  }

  // Never exceed the configured power cap, whatever power the recording was captured with.
  RfParams params = rec.params;
  if (params.powerDbm > RF_TX_POWER_MAX_DBM) params.powerDbm = RF_TX_POWER_MAX_DBM;

  if (!RfSettingsStore::txAllowed(params.freqMHz, params.powerDbm, errorMsg)) {
    Serial.printf("[rf] TX blocked at %.2f MHz: %s\n", params.freqMHz, errorMsg);
    return false;
  }
  if (!RfRadio::ready() && !RfRadio::begin()) {
    errorMsg = "CC1101 not found";
    return false;
  }
  if (raw) params.modulation = RfModulation::Ook;
  if (!RfRadio::apply(params)) {
    errorMsg = "Radio config error";
    return false;
  }

  gStartMs = millis();
  if (raw) {
    Serial.printf("[rf] raw replay: %u pulses on %.2f MHz (OOK, %d dBm)\n", rec.pulseCount,
                  params.freqMHz, params.powerDbm);
    if (!RfRadio::rawTransmit(rec.pulses, rec.pulseCount)) {
      errorMsg = "Raw send failed";
      return false;
    }
    gRawDone = true;
    return true;
  }

  Serial.printf("[rf] sending %u bytes on %.2f MHz (%s, %d dBm)\n", rec.len, params.freqMHz,
                rfModulationName(params.modulation), params.powerDbm);
  if (!RfRadio::startTransmit(rec.data, rec.len)) {
    errorMsg = "Transmit start failed";
    return false;
  }
  gRawDone = false;
  return true;
}

State poll() {
  if (gRawDone) {
    gRawDone = false;
    Serial.printf("[rf] raw replay finished in %lu ms\n", (unsigned long)(millis() - gStartMs));
    return State::Done;
  }
  switch (RfRadio::pollTransmit()) {
    case RfRadio::TxState::Done:
      Serial.printf("[rf] sent in %lu ms\n", (unsigned long)(millis() - gStartMs));
      return State::Done;
    case RfRadio::TxState::Failed:
      return State::Failed;
    case RfRadio::TxState::Busy:
      break;
  }
  if (millis() - gStartMs > RF_TX_TIMEOUT_MS) {
    Serial.println("[rf] transmit timed out");
    RfRadio::standby();
    return State::Failed;
  }
  return State::Busy;
}

void buildTestBeacon(RfRecording &out) {
  static const uint8_t kPayload[] = {'F', 'L', 'I', 'P', 'P', 'E', 'R', '-', 'T', 'E', 'S', 'T'};
  RfRecording r;
  r.kind = RfKind::Packet;
  r.params = RfRadio::defaults();
  r.len = (uint8_t)RfCodec::encode(RfCodec::TYPE_TEST, gBeaconSeq++, kPayload, sizeof(kPayload),
                                    r.data, sizeof(r.data));
  r.framed = true;
  r.valid = r.len > 0;
  r.timestampMs = millis();
  out = r;
}

}  // namespace RfTx
