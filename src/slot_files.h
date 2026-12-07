#pragma once
#include <stddef.h>
#include <stdint.h>

// Saved recordings as files in flash (LittleFS on the "spiffs" partition), one per slot:
// /ir1.bin ... /nfc5.bin. Each file is a header (magic, format version, record size) plus the
// record struct, so a file from a firmware with a different record layout is refused rather
// than misread. The same bytes are what the USB link exports and imports (usb_link.h).
enum class SlotKind : uint8_t { Ir, Rf, Nfc };
constexpr int SLOT_KINDS = 3;

namespace SlotFiles {

constexpr uint32_t MAGIC = 0x314B4D4D;  // "MMK1"
constexpr uint16_t FORMAT = 1;
constexpr size_t HEADER = 8;            // magic u32, format u16, record size u16
constexpr size_t MAX_FILE = 2048;       // header + the largest record

// Mounts the file system (formatting it the first time). False if flash is unusable.
bool begin();

const char *kindName(SlotKind k);  // "ir", "rf", "nfc"
size_t recordSize(SlotKind k);
// "ir1" .. "nfc5" -> kind and slot index. False for anything else.
bool parseName(const char *name, SlotKind &k, int &slot);

// Record <-> file.
bool save(SlotKind k, int slot, const void *rec, size_t n);
bool load(SlotKind k, int slot, void *rec, size_t n);
void remove(SlotKind k, int slot);

// Whole files, header included (for the USB link). readFile returns 0 if there is none.
size_t readFile(SlotKind k, int slot, uint8_t *buf, size_t max);
// nullptr if `buf` is a valid file for kind k, otherwise why not.
const char *check(SlotKind k, const uint8_t *buf, size_t n);
bool writeFile(SlotKind k, int slot, const uint8_t *buf, size_t n);

}  // namespace SlotFiles

// Platform file I/O under slot_files (fs_io.cpp on the ESP32, sim_hw.cpp in the simulator).
namespace FsIo {
bool begin();
long read(const char *path, uint8_t *buf, size_t max);  // bytes read, -1 if missing
bool write(const char *path, const uint8_t *buf, size_t n);
void remove(const char *path);
}  // namespace FsIo
