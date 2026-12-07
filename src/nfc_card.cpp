#include "nfc_card.h"

#include <string.h>

#include "mips_vm.h"

// Moves buffers in and out of the emulator; the logic is asm/nfc.asm.
namespace NfcCardInfo {

const char *typeName(uint8_t type) {
  static const char *const kNames[NFC_TYPE_COUNT] = {
      "Unknown ISO14443A", "MIFARE Classic", "MF Ultralight", "NTAG213", "NTAG215", "NTAG216",
      "NFC Type 2 tag"};
  return kNames[type < NFC_TYPE_COUNT ? type : 0];
}

const char *typeShort(uint8_t type) {
  static const char *const kShort[NFC_TYPE_COUNT] = {"CARD", "CLASSIC", "ULTRA", "NTAG213",
                                                     "NTAG215", "NTAG216", "TYPE2"};
  return kShort[type < NFC_TYPE_COUNT ? type : 0];
}

bool process(NfcCard &card, uint8_t cc, const uint8_t *data, size_t dataLen) {
  uint32_t type = 0;
  if (!Mips::call("nfc_classify", {card.uidLen, cc}, type)) return false;
  card.type = (uint8_t)type;
  card.ndef[0] = '\0';
  if (!dataLen) return true;
  const uint32_t pIn = Mips::put(data, dataLen);
  const uint32_t pOut = Mips::reserve(sizeof(card.ndef));
  uint32_t len = 0;
  if (!pIn || !pOut || !Mips::call("nfc_ndef_text", {pIn, (uint32_t)dataLen, pOut, sizeof(card.ndef)}, len))
    return false;
  Mips::get(pOut, card.ndef, sizeof(card.ndef));
  card.ndef[sizeof(card.ndef) - 1] = '\0';
  return true;
}

bool uidText(const NfcCard &card, char *out, size_t n) {
  out[0] = '\0';
  if (n < 3u * card.uidLen) return false;
  const uint32_t pIn = Mips::put(card.uid, card.uidLen);
  const uint32_t pOut = Mips::reserve(3u * card.uidLen + 1);
  uint32_t len = 0;
  if (!pIn || !pOut || !Mips::call("nfc_uid_hex", {pIn, card.uidLen, pOut}, len)) return false;
  Mips::get(pOut, out, len + 1 <= n ? len + 1 : n);
  out[n - 1] = '\0';
  return true;
}

}  // namespace NfcCardInfo
