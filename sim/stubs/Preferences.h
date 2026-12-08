#pragma once
// Flash (NVS) stand-in. Values live in memory for the run and are written to sim_flash.bin in
// the working directory so settings survive restarts like on the device.
#include <stddef.h>
#include <stdint.h>
#include <string.h>

class Preferences {
 public:
  bool begin(const char *ns, bool readOnly);
  void end() {}
  size_t putUInt(const char *key, uint32_t v) { return putBytes(key, &v, sizeof(v)); }
  uint32_t getUInt(const char *key, uint32_t def) {
    uint32_t v;
    return getBytes(key, &v, sizeof(v)) == sizeof(v) ? v : def;
  }
  size_t putBytes(const char *key, const void *v, size_t n);
  size_t getBytes(const char *key, void *v, size_t n);
  size_t getBytesLength(const char *key);
  size_t putString(const char *key, const char *v) { return putBytes(key, v, strlen(v) + 1); }
  // Copies the string (with its terminator) into `v`; 0 if missing or it doesn't fit.
  size_t getString(const char *key, char *v, size_t maxLen) { return getBytes(key, v, maxLen); }
  bool remove(const char *key);

 private:
  char ns_[16] = "";
};
