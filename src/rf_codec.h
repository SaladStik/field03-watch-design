#pragma once
#include "rf_types.h"

// Application-level packet format used for test traffic between two of these devices.
// Pure functions, no hardware access: this is the module intended to be replaced by MIPS.
//
//   byte 0   magic   0xA5
//   byte 1   version 0x01
//   byte 2   type    (TYPE_TEST / TYPE_DATA)
//   byte 3   sequence number
//   byte 4   payload length N
//   byte 5.. payload (N bytes)
//   last     checksum: 8-bit two's complement, so the sum of every byte is 0 (mod 256)
//
// The CC1101 adds its own preamble, sync word, length byte and CRC around this.
namespace RfCodec {

constexpr uint8_t MAGIC = 0xA5;
constexpr uint8_t VERSION = 0x01;
constexpr uint8_t TYPE_TEST = 0x01;
constexpr uint8_t TYPE_DATA = 0x02;
constexpr size_t HEADER_LEN = 5;
constexpr size_t OVERHEAD = HEADER_LEN + 1;  // header + checksum

struct Frame {
  uint8_t type = 0;
  uint8_t seq = 0;
  uint8_t len = 0;
  uint8_t payload[RF_MAX_PACKET] = {0};
};

// Builds a frame into `out`. Returns the total byte count, or 0 if it does not fit.
size_t encode(uint8_t type, uint8_t seq, const uint8_t *payload, uint8_t len, uint8_t *out,
              size_t outMax);

// Validates and parses a frame. False for anything that is not exactly our format.
bool decode(const uint8_t *data, size_t len, Frame &out);

}  // namespace RfCodec
