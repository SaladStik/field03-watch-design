#pragma once
#include <Arduino.h>

// Wi-Fi time sync: scan for networks, join one, get the time over NTP in the chosen time zone,
// then switch Wi-Fi off again (it is only on while syncing). The network name, password and
// time zone are kept in flash; with a network saved, every boot syncs in the background.
// After a sync the Clock follows the real time (see Clock::followSystemTime()).
namespace NetTime {

struct Zone {
  const char *name;  // shown in menus (13 chars max)
  const char *tz;    // POSIX TZ rule, including daylight saving
};
int zoneCount();
const Zone &zoneAt(int i);
int zone();             // current zone index
void setZone(int i);    // applies immediately (the clock shifts if synced) and saves

// Loads the saved settings, applies the time zone, and starts a background sync if a network
// is saved. Call once at boot.
void begin();
// Advances a scan or sync in progress. Call every loop().
void update();

bool hasNetwork();          // a network is saved
const char *savedSsid();    // "" if none
void forget();              // deletes the saved network and password

// Scan: startScan(), then scanCount() until it is >= 0 (-1 = still scanning, -2 = failed).
void startScan();
int scanCount();
const char *scanSsid(int i);
int scanRssi(int i);
bool scanOpen(int i);       // no password needed

enum class State : uint8_t { Idle, Connecting, GettingTime, Done, Failed };
// Joins `ssid` (nullptr = the saved network) and syncs. `save` stores the network on success.
void startSync(const char *ssid, const char *pass, bool save);
void cancel();
State state();
const char *message();      // what is happening / why it failed, for the screen

}  // namespace NetTime
