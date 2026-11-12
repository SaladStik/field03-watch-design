// Declarations only. The library implementation (IRremote.hpp) is compiled in
// ir_receiver.cpp, which is the single translation unit allowed to include it.
// (We call each protocol's send function directly instead of IrSender.write(IRData*):
// IRData's layout depends on library build macros that this file does not see.)
#include <IRProtocol.h>  // decode_type_t + protocol constants (IRremoteInt.h needs them first)
#include <IRremoteInt.h>

#include "config.h"
#include "ir_transmitter.h"

namespace {

bool gInitialised = false;

// Receivers stretch marks and shrink spaces by about this much (library default
// MARK_EXCESS_MICROS); undo it when replaying raw timings.
constexpr uint16_t kMarkExcessUs = 20;

enum class Method : uint8_t { None, Protocol, Raw };

// Protocols we can re-encode from address + command (+ bit count for Sony).
// SAMSUNG48 is left out on purpose: its 32-bit command does not fit the stored 16 bits.
bool hasProtocolSender(uint8_t id) {
  switch (id) {
    case NEC: case NEC2: case ONKYO: case APPLE:
    case SAMSUNG: case SAMSUNGLG:
    case SONY: case LG: case JVC: case DENON: case SHARP:
    case RC5: case RC6:
    case PANASONIC:
    case KASEIKYO_DENON: case KASEIKYO_SHARP: case KASEIKYO_JVC: case KASEIKYO_MITSUBISHI:
      return true;
    default:
      return false;
  }
}

bool bitCountSane(const IrSignal &s) {
  switch (s.protocolId) {
    case NEC: case NEC2: case ONKYO: case APPLE: return s.bitCount == 32;
    case SONY: return s.bitCount == 12 || s.bitCount == 15 || s.bitCount == 20;
    default: return true;  // other protocols have fixed framing in their encoder
  }
}

Method plan(const IrSignal &s, const char *&reason) {
  if (!s.valid) {
    reason = "No valid signal";
    return Method::None;
  }
  if (!IR_TX_FORCE_RAW && !s.rawOnly && hasProtocolSender(s.protocolId) && bitCountSane(s)) {
    return Method::Protocol;
  }
  if (s.rawLen >= 4 && s.rawLen <= IR_RAW_MAX) return Method::Raw;  // exact-timing fallback
  reason = "No timing data";
  return Method::None;
}

// Carrier frequency is not measurable on the receive side, so use each protocol's standard.
uint8_t carrierKhz(const IrSignal &s) {
  switch (s.protocolId) {
    case SONY: return 40;
    case RC5: case RC6: return 36;
    default: return 38;
  }
}

void sendByProtocol(const IrSignal &s) {
  const int rep = (s.protocolId == SONY) ? IR_TX_REPEATS_SONY : IR_TX_REPEATS;
  switch (s.protocolId) {
    case NEC:       IrSender.sendNEC(s.address, s.command, rep); break;
    case NEC2:      IrSender.sendNEC2(s.address, s.command, rep); break;
    case ONKYO:     IrSender.sendOnkyo(s.address, s.command, rep); break;
    case APPLE:     IrSender.sendApple(s.address, s.command, rep); break;
    case SAMSUNG:   IrSender.sendSamsung(s.address, s.command, rep); break;
    case SAMSUNGLG: IrSender.sendSamsungLG(s.address, s.command, rep); break;
    case SONY:      IrSender.sendSony(s.address, s.command, rep, s.bitCount); break;
    case LG:        IrSender.sendLG(s.address, s.command, rep); break;
    case JVC:       IrSender.sendJVC((uint8_t)s.address, (uint8_t)s.command, rep); break;
    case DENON:     IrSender.sendDenon(s.address, s.command, rep); break;
    case SHARP:     IrSender.sendSharp(s.address, s.command, rep); break;
    case RC5:       IrSender.sendRC5(s.address, s.command, rep); break;  // auto toggle bit
    case RC6:       IrSender.sendRC6(s.address, s.command, rep); break;
    case PANASONIC: IrSender.sendPanasonic(s.address, s.command, rep); break;
    case KASEIKYO_DENON:      IrSender.sendKaseikyo_Denon(s.address, s.command, rep); break;
    case KASEIKYO_SHARP:      IrSender.sendKaseikyo_Sharp(s.address, s.command, rep); break;
    case KASEIKYO_JVC:        IrSender.sendKaseikyo_JVC(s.address, s.command, rep); break;
    case KASEIKYO_MITSUBISHI: IrSender.sendKaseikyo_Mitsubishi(s.address, s.command, rep); break;
    default: break;  // unreachable: plan() only returns Protocol for the ids above
  }
}

void sendRawTimings(const IrSignal &s) {
  static uint16_t buf[IR_RAW_MAX];  // compensated copy, microseconds, starts with a mark
  for (uint16_t i = 0; i < s.rawLen; i++) {
    const uint16_t t = s.rawTimings[i];
    if (i & 1) buf[i] = t + kMarkExcessUs;                         // space
    else buf[i] = (t > kMarkExcessUs) ? t - kMarkExcessUs : t;     // mark
  }
  IrSender.sendRaw(buf, s.rawLen, carrierKhz(s));
}

}  // namespace

namespace IrTx {

void begin() {
  IrSender.begin(PIN_IR_TX);
  gInitialised = true;
  Serial.printf("[tx] transmitter on GPIO%d\n", PIN_IR_TX);
}

bool canReplay(const IrSignal &sig, const char *&reason) {
  return plan(sig, reason) != Method::None;
}

bool send(const IrSignal &sig) {
  const char *reason = "";
  const Method m = plan(sig, reason);
  if (!gInitialised || m == Method::None) {
    Serial.printf("[tx] refused: %s (protocol=%s)\n", gInitialised ? reason : "not initialised",
                  sig.protocolName);
    return false;
  }

  const uint32_t t0 = millis();
  if (m == Method::Protocol) {
    Serial.printf("[tx] protocol send: %s addr=0x%X cmd=0x%X bits=%u\n", sig.protocolName,
                  sig.address, sig.command, sig.bitCount);
    sendByProtocol(sig);
  } else {
    Serial.printf("[tx] raw send: %s, %u timings @ %u kHz\n", sig.protocolName, sig.rawLen,
                  carrierKhz(sig));
    sendRawTimings(sig);
  }
  Serial.printf("[tx] done in %lu ms\n", (unsigned long)(millis() - t0));
  return true;
}

}  // namespace IrTx
