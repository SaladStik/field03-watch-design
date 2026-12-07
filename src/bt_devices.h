#pragma once
#include <Arduino.h>

// Nearby Bluetooth LE devices seen by the scanner (bt.h), with who made them and whether they
// are an item tracker (AirTag / Find My, Tile, SmartTag). Plain data, no radio code, so the
// simulator and tests share it. Everything here runs on the main loop.

enum class BtTracker : uint8_t { None, FindMy, Tile, SmartTag };

struct BtDevice {
  char addr[18];       // "aa:bb:cc:dd:ee:ff"
  char name[20];       // advertised name, or ""
  int8_t rssi;         // latest signal strength (dBm)
  int8_t rssiSmooth;   // averaged, for the signal finder
  uint16_t company;    // Bluetooth SIG company id from the manufacturer data, 0xFFFF if none
  BtTracker tracker;
  uint32_t firstSeen;  // millis()
  uint32_t lastSeen;
};

namespace BtDevices {

constexpr int MAX = 40;                     // oldest are dropped past this
constexpr uint32_t FOLLOW_MS = 10UL * 60 * 1000;  // a tracker around for this long is flagged
constexpr uint32_t GONE_MS = 60UL * 1000;   // not heard from for this long: out of range

void clear();

// One advertisement. `mfr` is the raw manufacturer data (company id first, little endian),
// `svc` the 16-bit service UUIDs it lists or carries data for. `now` is millis().
void seen(const char *addr, const char *name, int rssi, const uint8_t *mfr, size_t mfrLen,
          const uint16_t *svc, int nSvc, uint32_t now);

int count();
const BtDevice &at(int i);
int find(const char *addr);  // -1 if not seen
void sortByRssi();           // strongest first

// "Apple", "Find My", "Tile", ... or "" when unknown.
const char *maker(const BtDevice &d);
// Name if it has one, else the maker, else the address.
const char *label(const BtDevice &d);
// In range now (heard in the last GONE_MS).
bool present(const BtDevice &d, uint32_t now);
// A tracker that has stayed near you for FOLLOW_MS and is still here.
bool following(const BtDevice &d, uint32_t now);

}  // namespace BtDevices
