#include "rf_codec.h"

#include "mips_vm.h"

// The frame logic itself is MIPS32 assembly (rf_encode / rf_decode in mips_program.h), run by
// the emulator. This file only moves the buffers in and out of emulator memory.
namespace RfCodec {

size_t encode(uint8_t type, uint8_t seq, const uint8_t *payload, uint8_t len, uint8_t *out,
              size_t outMax) {
  const size_t room = outMax < RF_MAX_PACKET ? outMax : RF_MAX_PACKET;  // never writes more
  const uint32_t pIn = Mips::put(payload, len);
  const uint32_t pOut = Mips::reserve(room);
  uint32_t total = 0;
  if (!pIn || !pOut ||
      !Mips::call("rf_encode", {type, seq, pIn, len, pOut, (uint32_t)(outMax > 0xFFFF ? 0xFFFF : outMax)},
                  total))
    return 0;
  Mips::get(pOut, out, total);
  return total;
}

bool decode(const uint8_t *data, size_t len, Frame &out) {
  if (len > OVERHEAD + 255) return false;  // the length byte can't describe more than this
  uint8_t frame[3 + 255];                  // type, seq, len, payload (layout used by rf_decode)
  const uint32_t pIn = Mips::put(data, len);
  const uint32_t pFrame = Mips::reserve(sizeof(frame));
  uint32_t ok = 0;
  if (!pIn || !pFrame || !Mips::call("rf_decode", {pIn, (uint32_t)len, pFrame}, ok) || !ok) return false;
  Mips::get(pFrame, frame, sizeof(frame));
  out.type = frame[0];
  out.seq = frame[1];
  out.len = frame[2];
  memcpy(out.payload, frame + 3, out.len);  // rf_decode guarantees len <= RF_MAX_PACKET
  return true;
}

}  // namespace RfCodec
