#pragma once
#include <stddef.h>
#include <stdint.h>

#include "config.h"

// One NFC card as read by the PN532 (ISO14443A: MIFARE Classic, Ultralight, NTAG...).
// The processing (UID text, type, NDEF decode) is MIPS32 assembly in asm/nfc.asm.

// Same order as nfc_classify in asm/nfc.asm.
enum NfcType : uint8_t {
  NFC_TYPE_UNKNOWN,
  NFC_TYPE_CLASSIC,
  NFC_TYPE_ULTRALIGHT,
  NFC_TYPE_NTAG213,
  NFC_TYPE_NTAG215,
  NFC_TYPE_NTAG216,
  NFC_TYPE_TYPE2,
  NFC_TYPE_COUNT
};

struct NfcCard {
  uint8_t uid[10] = {};
  uint8_t uidLen = 0;
  uint8_t type = NFC_TYPE_UNKNOWN;
  char ndef[NFC_NDEF_MAX + 1] = "";   // first URI/text record, or empty
  char name[SLOT_NAME_MAX + 1] = "";  // given when saved (keyboard)
  bool valid = false;
};

namespace NfcCardInfo {

// Long and short (fits a slot name) type names.
const char *typeName(uint8_t type);
const char *typeShort(uint8_t type);

// Fills type and ndef from the raw reads, via asm/nfc.asm. `cc` is the capability-container
// size byte (0 if the tag isn't a type 2 tag); `data` is the data area from page 4 (may be empty).
bool process(NfcCard &card, uint8_t cc, const uint8_t *data, size_t dataLen);

// "04:A2:3B:..." into out (needs 3 * uidLen bytes). False if the emulator failed.
bool uidText(const NfcCard &card, char *out, size_t n);

}  // namespace NfcCardInfo
