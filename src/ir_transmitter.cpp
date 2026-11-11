// Declarations only. The library implementation (IRremote.hpp) is compiled in
// ir_receiver.cpp, which is the single translation unit allowed to include it.
#include <IRProtocol.h>  // decode_type_t + protocol constants (IRremoteInt.h needs them first)
#include <IRremoteInt.h>

#include "config.h"
#include "ir_transmitter.h"

namespace {

bool gInitialised = false;

// Protocols we can replay exactly from address + command. Everything else is refused.
bool isNecFamily(uint8_t id) { return id == NEC || id == NEC2 || id == ONKYO; }

}  // namespace

namespace IrTx {

void begin() {
  IrSender.begin(PIN_IR_TX);
  gInitialised = true;
  Serial.printf("[tx] transmitter on GPIO%d\n", PIN_IR_TX);
}

bool canReplay(const IrSignal &sig, const char *&reason) {
  if (!sig.valid) {
    reason = "No valid signal";
    return false;
  }
  if (!isNecFamily(sig.protocolId)) {
    reason = "Protocol unsupported";
    return false;
  }
  if (sig.bitCount != 32) {  // all NEC-family frames carry 32 bits
    reason = "Unexpected bit count";
    return false;
  }
  return true;
}

bool send(const IrSignal &sig) {
  const char *reason = "";
  if (!gInitialised || !canReplay(sig, reason)) {
    Serial.printf("[tx] refused: %s (protocol=%s)\n", gInitialised ? reason : "not initialised",
                  sig.protocolName);
    return false;
  }

  Serial.printf("[tx] sending %s addr=0x%X cmd=0x%X repeats=%d\n", sig.protocolName, sig.address,
                sig.command, IR_TX_REPEATS);
  const uint32_t t0 = millis();
  switch (sig.protocolId) {
    case NEC:
      IrSender.sendNEC(sig.address, sig.command, IR_TX_REPEATS);
      break;
    case NEC2:
      IrSender.sendNEC2(sig.address, sig.command, IR_TX_REPEATS);
      break;
    case ONKYO:
      IrSender.sendOnkyo(sig.address, sig.command, IR_TX_REPEATS);
      break;
    default:
      return false;  // unreachable: canReplay() already filtered
  }
  Serial.printf("[tx] done in %lu ms\n", (unsigned long)(millis() - t0));
  return true;
}

}  // namespace IrTx
