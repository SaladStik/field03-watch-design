#include "slot_files.h"

#include <stdio.h>
#include <string.h>

#include "config.h"
#include "ir_signal.h"
#include "nfc_card.h"
#include "rf_types.h"

static_assert(sizeof(IrSignal) + SlotFiles::HEADER <= SlotFiles::MAX_FILE, "IR record too big");
static_assert(sizeof(RfRecording) + SlotFiles::HEADER <= SlotFiles::MAX_FILE, "RF record too big");
static_assert(sizeof(NfcCard) + SlotFiles::HEADER <= SlotFiles::MAX_FILE, "NFC record too big");

namespace {
void path(SlotKind k, int slot, char *out, size_t n) {
  snprintf(out, n, "/%s%d.bin", SlotFiles::kindName(k), slot + 1);
}
bool slotOk(int slot) { return slot >= 0 && slot < NUM_SLOTS; }
}  // namespace

namespace SlotFiles {

bool begin() { return FsIo::begin(); }

const char *kindName(SlotKind k) {
  static const char *const kNames[] = {"ir", "rf", "nfc"};
  return kNames[(int)k];
}

size_t recordSize(SlotKind k) {
  switch (k) {
    case SlotKind::Ir: return sizeof(IrSignal);
    case SlotKind::Rf: return sizeof(RfRecording);
    default: return sizeof(NfcCard);
  }
}

bool parseName(const char *name, SlotKind &k, int &slot) {
  for (int i = 0; i < SLOT_KINDS; i++) {
    const char *kn = kindName((SlotKind)i);
    const size_t len = strlen(kn);
    if (strncmp(name, kn, len) == 0 && name[len] >= '1' && name[len] < '1' + NUM_SLOTS && !name[len + 1]) {
      k = (SlotKind)i;
      slot = name[len] - '1';
      return true;
    }
  }
  return false;
}

const char *check(SlotKind k, const uint8_t *buf, size_t n) {
  if (n < HEADER) return "too short";
  uint32_t magic;
  uint16_t format, size;
  memcpy(&magic, buf, 4);
  memcpy(&format, buf + 4, 2);
  memcpy(&size, buf + 6, 2);
  if (magic != MAGIC) return "not a MIMIC file";
  if (format != FORMAT || size != recordSize(k) || n != HEADER + size) return "made by another firmware version";
  if (!buf[HEADER]) return "empty record";  // every record starts with its `valid` flag
  return nullptr;
}

size_t readFile(SlotKind k, int slot, uint8_t *buf, size_t max) {
  if (!slotOk(slot)) return 0;
  char p[16];
  path(k, slot, p, sizeof(p));
  const long n = FsIo::read(p, buf, max);
  return n > 0 ? (size_t)n : 0;
}

bool writeFile(SlotKind k, int slot, const uint8_t *buf, size_t n) {
  if (!slotOk(slot) || check(k, buf, n)) return false;
  char p[16];
  path(k, slot, p, sizeof(p));
  return FsIo::write(p, buf, n);
}

void remove(SlotKind k, int slot) {
  if (!slotOk(slot)) return;
  char p[16];
  path(k, slot, p, sizeof(p));
  FsIo::remove(p);
}

bool save(SlotKind k, int slot, const void *rec, size_t n) {
  static uint8_t buf[MAX_FILE];
  if (n != recordSize(k)) return false;
  const uint16_t size = (uint16_t)n;
  memcpy(buf, &MAGIC, 4);
  memcpy(buf + 4, &FORMAT, 2);
  memcpy(buf + 6, &size, 2);
  memcpy(buf + HEADER, rec, n);
  const bool ok = writeFile(k, slot, buf, HEADER + n);
  if (!ok) Serial.printf("[files] could not save %s%d\n", kindName(k), slot + 1);
  return ok;
}

bool load(SlotKind k, int slot, void *rec, size_t n) {
  static uint8_t buf[MAX_FILE];
  const size_t got = readFile(k, slot, buf, sizeof(buf));
  if (!got) return false;
  if (const char *why = check(k, buf, got)) {
    Serial.printf("[files] ignoring %s%d: %s\n", kindName(k), slot + 1, why);
    return false;
  }
  memcpy(rec, buf + HEADER, n);
  return true;
}

}  // namespace SlotFiles
