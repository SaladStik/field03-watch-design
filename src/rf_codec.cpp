#include "rf_codec.h"

namespace RfCodec {

size_t encode(uint8_t type, uint8_t seq, const uint8_t *payload, uint8_t len, uint8_t *out,
              size_t outMax) {
  const size_t total = OVERHEAD + len;
  if (total > outMax || total > RF_MAX_PACKET) return 0;

  out[0] = MAGIC;
  out[1] = VERSION;
  out[2] = type;
  out[3] = seq;
  out[4] = len;
  for (uint8_t i = 0; i < len; i++) out[HEADER_LEN + i] = payload[i];

  uint8_t sum = 0;
  for (size_t i = 0; i < total - 1; i++) sum += out[i];
  out[total - 1] = (uint8_t)(0 - sum);
  return total;
}

bool decode(const uint8_t *data, size_t len, Frame &out) {
  if (len < OVERHEAD) return false;
  if (data[0] != MAGIC || data[1] != VERSION) return false;
  const uint8_t n = data[4];
  if (len != OVERHEAD + n || n > RF_MAX_PACKET) return false;

  uint8_t sum = 0;
  for (size_t i = 0; i < len; i++) sum += data[i];
  if (sum != 0) return false;

  out.type = data[2];
  out.seq = data[3];
  out.len = n;
  for (uint8_t i = 0; i < n; i++) out.payload[i] = data[HEADER_LEN + i];
  return true;
}

}  // namespace RfCodec
