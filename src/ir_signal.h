#pragma once
#include <Arduino.h>

#include "config.h"

// One captured IR signal. Plain data, no library types, so the decoder behind
// ir_receiver.h can later be swapped for a MIPS implementation without touching this.
struct IrSignal {
  bool valid = false;
  uint8_t protocolId = 0;      // library-specific protocol enum value
  char protocolName[16] = "";  // e.g. "NEC"
  uint16_t address = 0;
  uint16_t command = 0;
  uint64_t rawData = 0;        // decoded frame bits
  uint8_t bitCount = 0;        // number of valid bits in rawData
  bool isRepeat = false;
  bool rawOnly = false;        // no usable decode: replay from rawTimings only
  // Raw pulse timings in microseconds, alternating mark, space, mark, ...
  // (the leading gap before the first mark is dropped).
  uint16_t rawTimings[IR_RAW_MAX] = {0};
  uint16_t rawLen = 0;
  char name[SLOT_NAME_MAX + 1] = "";  // given when saved (keyboard), shown in the slot list
};
