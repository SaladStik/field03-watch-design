#pragma once
#include "nfc_card.h"

// PN532 NFC reader on the shared I2C bus (address 0x24, next to the OLED at 0x3C). Reading is
// non-blocking: start() arms card detection, poll() checks the IRQ line each loop.
namespace NfcReader {

// Probes the PN532. False (logged) if it doesn't answer; start() retries.
bool begin();
bool ready();

// Arms detection of one ISO14443A card. False with a reason if the reader is missing.
bool start(const char *&err);
// Cancels a pending detection.
void stop();

enum class Status : uint8_t { None, Card, Error };
// Card: `out` is filled (UID, type, NDEF text if it is a type 2 tag). One card per start().
Status poll(NfcCard &out, const char *&err);

}  // namespace NfcReader
