#include "bt_devices.h"

namespace {
BtDevice gDev[BtDevices::MAX];
int gCount = 0;

// Bluetooth SIG company identifiers (assigned numbers) for common makers.
struct Company {
  uint16_t id;
  const char *name;
};
const Company kCompanies[] = {
    {0x004C, "Apple"},   {0x0006, "Microsoft"}, {0x0075, "Samsung"}, {0x00E0, "Google"},
    {0x0087, "Garmin"},  {0x009E, "Bose"},      {0x012D, "Sony"},    {0x038F, "Xiaomi"},
    {0x0059, "Nordic"},  {0x02E5, "Espressif"},
};

BtTracker classify(const uint8_t *mfr, size_t mfrLen, const uint16_t *svc, int nSvc) {
  // Apple Find My network accessories (AirTag and friends) advertise manufacturer data
  // 4C 00 12 ...: Apple's company id, then the "offline finding" type 0x12.
  if (mfrLen >= 3 && mfr[0] == 0x4C && mfr[1] == 0x00 && mfr[2] == 0x12) return BtTracker::FindMy;
  for (int i = 0; i < nSvc; i++) {
    if (svc[i] == 0xFEED || svc[i] == 0xFEEC) return BtTracker::Tile;  // Tile, Inc.
    if (svc[i] == 0xFD5A) return BtTracker::SmartTag;                   // Samsung SmartTag
  }
  return BtTracker::None;
}
}  // namespace

namespace BtDevices {

void clear() { gCount = 0; }
int count() { return gCount; }
const BtDevice &at(int i) { return gDev[i]; }

int find(const char *addr) {
  for (int i = 0; i < gCount; i++)
    if (!strcmp(gDev[i].addr, addr)) return i;
  return -1;
}

void seen(const char *addr, const char *name, int rssi, const uint8_t *mfr, size_t mfrLen,
          const uint16_t *svc, int nSvc, uint32_t now) {
  int i = find(addr);
  if (i < 0) {
    if (gCount < MAX) {
      i = gCount++;
    } else {  // full: reuse the one heard from longest ago
      i = 0;
      for (int j = 1; j < gCount; j++)
        if (now - gDev[j].lastSeen > now - gDev[i].lastSeen) i = j;
    }
    BtDevice &d = gDev[i];
    memset(&d, 0, sizeof(d));
    snprintf(d.addr, sizeof(d.addr), "%s", addr);
    d.rssiSmooth = (int8_t)rssi;
    d.company = 0xFFFF;
    d.firstSeen = now;
  }
  BtDevice &d = gDev[i];
  if (name && name[0]) snprintf(d.name, sizeof(d.name), "%s", name);
  d.rssi = (int8_t)rssi;
  d.rssiSmooth = (int8_t)((d.rssiSmooth * 3 + rssi) / 4);
  if (mfrLen >= 2) d.company = mfr[0] | mfr[1] << 8;
  const BtTracker t = classify(mfr, mfrLen, svc, nSvc);
  if (t != BtTracker::None) d.tracker = t;
  d.lastSeen = now;
}

void sortByRssi() {  // insertion sort: at most 40 entries, mostly sorted already
  for (int i = 1; i < gCount; i++) {
    const BtDevice d = gDev[i];
    int j = i - 1;
    while (j >= 0 && gDev[j].rssi < d.rssi) {
      gDev[j + 1] = gDev[j];
      j--;
    }
    gDev[j + 1] = d;
  }
}

const char *maker(const BtDevice &d) {
  switch (d.tracker) {
    case BtTracker::FindMy: return "Find My";
    case BtTracker::Tile: return "Tile";
    case BtTracker::SmartTag: return "SmartTag";
    case BtTracker::None: break;
  }
  for (const Company &c : kCompanies)
    if (c.id == d.company) return c.name;
  return "";
}

const char *label(const BtDevice &d) {
  if (d.name[0]) return d.name;
  const char *m = maker(d);
  return m[0] ? m : d.addr;
}

bool present(const BtDevice &d, uint32_t now) { return now - d.lastSeen < GONE_MS; }

bool following(const BtDevice &d, uint32_t now) {
  return d.tracker != BtTracker::None && present(d, now) && d.lastSeen - d.firstSeen >= FOLLOW_MS;
}

}  // namespace BtDevices
