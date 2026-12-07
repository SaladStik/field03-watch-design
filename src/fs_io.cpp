#include <LittleFS.h>

#include "slot_files.h"

// LittleFS on the partition labelled "spiffs" (896 KB in huge_app.csv).
namespace FsIo {

bool begin() {
  if (LittleFS.begin(true)) return true;  // true: format the partition the first time
  Serial.println("[files] flash file system unavailable: recordings will not be kept");
  return false;
}

long read(const char *path, uint8_t *buf, size_t max) {
  if (!LittleFS.exists(path)) return -1;
  File f = LittleFS.open(path, "r");
  if (!f) return -1;
  const long n = f.read(buf, max);
  f.close();
  return n;
}

bool write(const char *path, const uint8_t *buf, size_t n) {
  File f = LittleFS.open(path, "w");
  if (!f) return false;
  const bool ok = f.write(buf, n) == n;
  f.close();
  return ok;
}

void remove(const char *path) {
  if (LittleFS.exists(path)) LittleFS.remove(path);
}

}  // namespace FsIo
