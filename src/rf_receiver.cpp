#include "rf_receiver.h"

#include "rf_codec.h"
#include "rf_pulse.h"
#include "rf_radio.h"

namespace {

RfRxMode gMode = RfRxMode::Packet;
RfParams gRawParams;
uint32_t gEdgeUs[RF_RAW_MAX_PULSES + 1];
uint8_t gEdgeLevel[RF_RAW_MAX_PULSES + 1];

}  // namespace

namespace RfRx {

bool start(RfRxMode mode, const char *&errorMsg) {
  if (!RfRadio::ready() && !RfRadio::begin()) {
    errorMsg = "CC1101 not found";
    return false;
  }
  RfParams p = RfRadio::defaults();
  if (mode == RfRxMode::RawOok) p.modulation = RfModulation::Ook;  // raw capture is OOK only
  if (!RfRadio::apply(p)) {
    errorMsg = "Radio config error";
    return false;
  }

  const bool ok = (mode == RfRxMode::RawOok) ? RfRadio::startRawReceive() : RfRadio::startReceive();
  if (!ok) {
    errorMsg = "Receive start failed";
    return false;
  }
  gMode = mode;
  gRawParams = p;
  Serial.printf("[rf] listening (%s) on %.2f MHz, %s, %.1f kbps, bw %.0f kHz\n",
                mode == RfRxMode::RawOok ? "raw OOK" : "packet", p.freqMHz,
                rfModulationName(p.modulation), p.bitRateKbps, p.rxBwKHz);
  return true;
}

void stop() {
  RfRadio::standby();  // also leaves raw mode cleanly
  Serial.println("[rf] stopped");
}

static Status pollPacket(RfRecording &out) {
  if (!RfRadio::packetPending()) return Status::None;

  RfRecording r;
  float rssi = 0;
  const auto res = RfRadio::readPacket(r.data, r.len, rssi, r.lqi);
  if (res == RfRadio::RxResult::CrcError) {
    Serial.println("[rf] packet dropped: CRC mismatch");
    return Status::None;
  }
  if (res == RfRadio::RxResult::Error) {
    Serial.println("[rf] packet dropped: read error");
    return Status::None;
  }

  r.kind = RfKind::Packet;
  r.params = gRawParams;
  r.rssiDbm = (int16_t)lroundf(rssi);
  r.timestampMs = millis();

  RfCodec::Frame f;
  r.framed = RfCodec::decode(r.data, r.len, f);

  Serial.printf("[rf] packet: %u bytes, %.2f MHz, RSSI %d dBm, LQI %u, %s\n", r.len,
                r.params.freqMHz, r.rssiDbm, r.lqi,
                r.framed ? "framed (codec ok)" : "raw/unframed");
  Serial.print("[rf]   bytes:");
  for (uint8_t i = 0; i < r.len; i++) Serial.printf(" %02X", r.data[i]);
  Serial.println();
  if (r.framed) {
    Serial.printf("[rf]   frame: type=0x%02X seq=%u payload=%u bytes\n", f.type, f.seq, f.len);
  }

  r.valid = true;
  out = r;
  return Status::Packet;
}

static char gNoiseDetail[32];  // holds the rejection detail poll() hands back via errorMsg

static Status pollRaw(RfRecording &out, const char *&errorMsg) {
  uint16_t edges = 0;
  if (!RfRadio::rawPoll(gEdgeUs, gEdgeLevel, edges)) return Status::None;

  RfRecording r;
  r.pulseCount = (uint16_t)RfPulse::build(gEdgeUs, gEdgeLevel, edges, r.pulses, RF_RAW_MAX_PULSES);
  if (!RfPulse::plausible(r.pulses, r.pulseCount)) {
    if (edges > 4) {
      snprintf(gNoiseDetail, sizeof(gNoiseDetail), "%u edges, %u pulses", edges, r.pulseCount);
      Serial.printf("[rf] capture rejected as noise (%s)\n", gNoiseDetail);
      errorMsg = gNoiseDetail;
      return Status::Noise;
    }
    // Four or fewer edges isn't even worth calling a rejected attempt - just stray noise.
    return Status::None;
  }

  r.kind = RfKind::RawOok;
  r.params = gRawParams;
  r.rssiDbm = (int16_t)lroundf(RfRadio::rssi());
  r.timestampMs = millis();
  r.valid = true;

  Serial.printf("[rf] raw capture: %u pulses, %lu us total, %.2f MHz, RSSI %d dBm\n", r.pulseCount,
                (unsigned long)RfPulse::totalUs(r.pulses, r.pulseCount), r.params.freqMHz,
                r.rssiDbm);
  Serial.print("[rf]   pulses (us, mark/space):");
  const uint16_t show = r.pulseCount < 40 ? r.pulseCount : 40;
  for (uint16_t i = 0; i < show; i++) Serial.printf(" %c%u", (i & 1) ? '-' : '+', r.pulses[i]);
  if (show < r.pulseCount) Serial.printf(" ... (+%u more)", r.pulseCount - show);
  Serial.println();

  out = r;
  return Status::Packet;
}

Status poll(RfRecording &out, const char *&errorMsg) {
  return gMode == RfRxMode::RawOok ? pollRaw(out, errorMsg) : pollPacket(out);
}

}  // namespace RfRx
