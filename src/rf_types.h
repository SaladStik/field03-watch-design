#pragma once
#include <Arduino.h>

#include "config.h"

// Plain data shared by the RF modules. No RadioLib types here, so the codec and storage
// stay independent of the radio driver (and can be replaced by MIPS code later).

enum class RfModulation : uint8_t { Fsk2 = 0, Gfsk = 1, Ook = 2 };

inline const char *rfModulationName(RfModulation m) {
  switch (m) {
    case RfModulation::Fsk2: return "2-FSK";
    case RfModulation::Gfsk: return "GFSK";
    case RfModulation::Ook: return "OOK";
  }
  return "?";
}

struct RfParams {
  float freqMHz = 0;
  float bitRateKbps = 0;
  float devKHz = 0;
  float rxBwKHz = 0;
  int8_t powerDbm = 0;
  RfModulation modulation = RfModulation::Fsk2;
  uint8_t syncH = 0;
  uint8_t syncL = 0;
};

enum class RfKind : uint8_t {
  Packet = 0,  // digital packet received with the configured radio parameters
  RawOok = 1,  // pulse timings captured from a simple OOK transmitter
};

// One recorded packet or pulse train, plus the radio settings needed to replay it.
struct RfRecording {
  bool valid = false;
  RfKind kind = RfKind::Packet;
  RfParams params;
  uint8_t data[RF_MAX_PACKET] = {0};  // Packet: bytes as received (after the length byte)
  uint8_t len = 0;
  uint16_t pulses[RF_RAW_MAX_PULSES] = {0};  // RawOok: alternating mark/space, microseconds,
  uint16_t pulseCount = 0;                   //         starting with a mark
  int16_t rssiDbm = 0;
  uint8_t lqi = 0;
  bool framed = false;                // true if it parsed as our own codec frame
  uint32_t seq = 0;                   // recording sequence number (assigned on save)
  uint32_t timestampMs = 0;           // millis() at capture
  char name[SLOT_NAME_MAX + 1] = "";  // given when saved (keyboard), shown in the slot list
};
