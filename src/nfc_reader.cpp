#include "nfc_reader.h"

#include <Adafruit_PN532.h>
#include <Wire.h>

namespace {
// The V3 board breaks out IRQ but no reset input (RSTO is an output), so no reset pin: 255
// becomes -1 inside the library, which then skips the reset pulse.
Adafruit_PN532 *gPn = nullptr;
bool gReady = false;
bool gArmed = false;

constexpr uint8_t PN532_I2C_ADDR = 0x24;
constexpr uint8_t DATA_PAGES = NFC_NDEF_MAX / 4 + 4;  // enough of the data area for the preview

// The PN532 holds SCL low while it works (clock stretching) and copes badly with the 400 kHz the
// OLED uses: commands go unacknowledged and it can wedge the whole bus. Talk to it at 100 kHz
// with a generous timeout, then hand the bus back to the screen at full speed.
struct SlowBus {
  SlowBus() {
    Wire.setClock(100000);
    Wire.setTimeOut(250);
  }
  ~SlowBus() { Wire.setClock(400000); }
};

// An ACK frame aborts the command the PN532 is running (user manual 6.2.1.3).
void abortCommand() {
  static const uint8_t kAck[] = {0x00, 0x00, 0xFF, 0x00, 0xFF, 0x00};
  Wire.beginTransmission(PN532_I2C_ADDR);
  Wire.write(kAck, sizeof(kAck));
  Wire.endTransmission();
  delay(2);
}
// InListPassiveTarget (one ISO14443A card), sent by hand. The library's version checks "ready?"
// with a 1-byte read and then reads the ACK separately; on this command the PN532 drops the ACK
// after that first peek, so the library never sees it. Reading status + ACK in one go works.
bool startDetection() {
  static const uint8_t kFrame[] = {0x00, 0x00, 0xFF, 0x04, 0xFC, 0xD4, 0x4A, 0x01, 0x00, 0xE1, 0x00};
  static const uint8_t kAckFrame[] = {0x01, 0x00, 0x00, 0xFF, 0x00, 0xFF, 0x00};  // ready + ACK
  Wire.beginTransmission(PN532_I2C_ADDR);
  Wire.write(kFrame, sizeof(kFrame));
  if (Wire.endTransmission() != 0) return false;
  for (const uint32_t t0 = millis(); millis() - t0 < 100;) {
    uint8_t b[7] = {0};
    Wire.requestFrom((int)PN532_I2C_ADDR, 7);
    for (int k = 0; k < 7 && Wire.available(); k++) b[k] = Wire.read();
    if (b[0] == 0x01) return memcmp(b, kAckFrame, sizeof(b)) == 0;
    delay(2);
  }
  return false;
}
}  // namespace

namespace NfcReader {

bool begin() {
  SlowBus slow;
  // Probe first: the library's begin() would otherwise wait on a missing chip. A PN532 that has
  // just powered up often ignores the first knock while it wakes, so try for about half a second.
  bool found = false;
  for (int i = 0; i < 6 && !found; i++) {
    if (i) delay(100);
    Wire.beginTransmission(PN532_I2C_ADDR);
    found = Wire.endTransmission() == 0;
  }
  if (!found) {
    Serial.println("[nfc] PN532 not found at 0x24 - check SDA/SCL, 3V3 and the I2C switch setting");
    Serial.print("[nfc] I2C devices seen:");  // the OLED is 0x3C / 0x3D; nothing else means the PN532 isn't on the bus
    for (uint8_t a = 1; a < 127; a++) {
      Wire.beginTransmission(a);
      if (Wire.endTransmission() == 0) Serial.printf(" 0x%02X", a);
    }
    Serial.println();
    gReady = false;
    return false;
  }
  if (!gPn) gPn = new Adafruit_PN532(PIN_NFC_IRQ, 255, &Wire);
  gPn->begin();
  const uint32_t fw = gPn->getFirmwareVersion();
  if (!fw) {
    Serial.println("[nfc] PN532 at 0x24 did not answer a firmware query");
    gReady = false;
    return false;
  }
  if (!gPn->SAMConfig()) Serial.println("[nfc] SAMConfig got no answer");
  pinMode(PIN_NFC_IRQ, INPUT_PULLUP);  // the library sets INPUT; keep the line idle-high
  Serial.printf("[nfc] PN5%02X ready, firmware %lu.%lu\n", (unsigned)(fw >> 24),
                (unsigned long)(fw >> 16 & 0xFF), (unsigned long)(fw >> 8 & 0xFF));
  gReady = true;
  return true;
}

bool ready() { return gReady; }

bool start(const char *&err) {
  if (!gReady && !begin()) {
    err = "PN532 not found";
    return false;
  }
  if (gArmed) abortCommand();
  SlowBus slow;
  gArmed = startDetection();
  if (!gArmed) {  // one more try: a command right after setup is occasionally missed
    delay(30);
    gArmed = startDetection();
  }
  if (!gArmed) {
    Serial.println("[nfc] PN532 did not accept the start-detection command");
    gReady = false;  // re-probe next time
    err = "Reader not responding";
    return false;
  }
  Serial.println("[nfc] waiting for a card");
  return true;
}

void stop() {
  SlowBus slow;
  if (gArmed) abortCommand();
  gArmed = false;
}

Status poll(NfcCard &out, const char *&err) {
  if (!gArmed || digitalRead(PIN_NFC_IRQ) == HIGH) return Status::None;  // IRQ low: card found
  gArmed = false;

  SlowBus slow;
  NfcCard card;
  if (!gPn->readDetectedPassiveTargetID(card.uid, &card.uidLen) || card.uidLen == 0 ||
      card.uidLen > sizeof(card.uid)) {
    err = "Read failed";
    return Status::Error;
  }

  // Type 2 tags (Ultralight / NTAG): page 3 is the capability container, data from page 4.
  uint8_t cc = 0;
  uint8_t page[4];
  uint8_t data[DATA_PAGES * 4];
  size_t dataLen = 0;
  if (card.uidLen == 7 && gPn->ntag2xx_ReadPage(3, page) && page[0] == 0xE1) {
    cc = page[2];
    for (uint8_t p = 0; p < DATA_PAGES && gPn->ntag2xx_ReadPage(4 + p, data + dataLen); p++) dataLen += 4;
  }
  if (!NfcCardInfo::process(card, cc, data, dataLen)) {
    err = "MIPS decode failed";
    return Status::Error;
  }
  out = card;
  Serial.printf("[nfc] card: %s, %u-byte UID, NDEF \"%s\"\n", NfcCardInfo::typeName(card.type),
                card.uidLen, card.ndef);
  return Status::Card;
}

}  // namespace NfcReader
