// IRremote.hpp contains the library implementation: include it in exactly ONE .cpp.
#define NO_LED_FEEDBACK_CODE  // don't touch the on-board LED pin
#include <IRremote.hpp>

#include "config.h"
#include "ir_receiver.h"

static_assert(RAW_BUFFER_LENGTH >= IR_RAW_MAX, "RAW_BUFFER_LENGTH (platformio.ini) must be >= IR_RAW_MAX");

namespace {

bool gInitialised = false;
uint32_t gHoldoffUntilMs = 0;

// Prints a 64-bit value as hex (Serial.printf %llX support varies between cores).
void printHex64(uint64_t v) {
  Serial.printf("0x%08lX%08lX", (unsigned long)(v >> 32), (unsigned long)(v & 0xFFFFFFFFUL));
}

void logRawTimings(const IrSignal &s) {
  Serial.printf("[ir]   raw timings (%u, us, mark/space):", s.rawLen);
  for (uint16_t i = 0; i < s.rawLen; i++) {
    Serial.printf(" %c%u", (i & 1) ? '-' : '+', s.rawTimings[i]);
  }
  Serial.println();
}

}  // namespace

namespace IrRx {

void start() {
  if (!gInitialised) {
    IrReceiver.begin(PIN_IR_RX, false);        // no LED feedback
    pinMode(PIN_IR_RX, INPUT_PULLUP);          // no floating pin if the module is absent
    gInitialised = true;
    Serial.printf("[ir] receiver initialised on GPIO%d\n", PIN_IR_RX);
  } else {
    IrReceiver.start();
  }
  gHoldoffUntilMs = millis() + IR_HOLDOFF_MS;
  Serial.println("[ir] listening");
}

void stop() {
  if (gInitialised) IrReceiver.stop();
  Serial.println("[ir] stopped");
}

Status poll(IrSignal &out, const char *&errorMsg) {
  if (!gInitialised || !IrReceiver.decode()) return Status::None;

  auto &d = IrReceiver.decodedIRData;
  const bool overflow = d.flags & IRDATA_FLAGS_WAS_OVERFLOW;
  const bool repeat = d.flags & IRDATA_FLAGS_IS_REPEAT;
  const uint16_t rawlen = IrReceiver.irparams.rawlen;

  // Copy everything we need BEFORE resume(); the library reuses its buffers after that.
  IrSignal s;
  s.protocolId = d.protocol;
  strncpy(s.protocolName, getProtocolString(d.protocol), sizeof(s.protocolName) - 1);
  s.address = d.address;
  s.command = d.command;
  s.rawData = d.decodedRawData;
  s.bitCount = d.numberOfBits;
  s.isRepeat = repeat;
  // rawbuf[0] is an unused placeholder; entries are 50 us ticks.
  const uint16_t entries = (rawlen > 1) ? rawlen - 1 : 0;
  s.rawLen = min<uint16_t>(entries, IR_RAW_MAX);
  for (uint16_t i = 0; i < s.rawLen; i++) {
    s.rawTimings[i] = IrReceiver.irparams.rawbuf[i + 1] * MICROS_PER_TICK;
  }

  IrReceiver.resume();  // ready for the next frame

  if (millis() < gHoldoffUntilMs) {
    Serial.println("[ir] frame ignored (hold-off after start)");
    return Status::None;
  }

  Serial.printf("[ir] frame: protocol=%s addr=0x%X cmd=0x%X bits=%u repeat=%s overflow=%s\n",
                s.protocolName, s.address, s.command, s.bitCount, repeat ? "yes" : "no",
                overflow ? "yes" : "no");
  Serial.print("[ir]   raw data: ");
  printHex64(s.rawData);
  Serial.println();
  logRawTimings(s);

  if (overflow) {
    Serial.println("[ir] ERROR: signal longer than the raw buffer");
    errorMsg = "Signal too long";
    return Status::Error;
  }
  if (repeat) {
    Serial.println("[ir] repeat frame ignored");
    return Status::None;
  }
  // No named protocol (or a generic pulse-distance one whose address/command are not
  // meaningful): keep the recording anyway and replay it from its raw timings.
  if (d.protocol == UNKNOWN || d.protocol == PULSE_DISTANCE || d.protocol == PULSE_WIDTH) {
    if (s.rawLen < 12) {  // a few stray pulses = ambient noise, not a remote
      Serial.println("[ir] noise ignored");
      return Status::None;
    }
    s.rawOnly = true;
    s.address = 0;
    s.command = 0;
    strncpy(s.protocolName, "RAW", sizeof(s.protocolName) - 1);
    Serial.printf("[ir] unknown protocol: saving %u raw timings for replay\n", s.rawLen);
  }

  s.valid = true;
  out = s;
  return Status::Signal;
}

}  // namespace IrRx
