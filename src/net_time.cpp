#include "net_time.h"

#include <Preferences.h>
#include <WiFi.h>
#include <esp_sntp.h>
#include <time.h>

#include "clock.h"
#include "config.h"

namespace {

const NetTime::Zone kZones[] = {
    {"UTC", "UTC0"},
    {"Pacific", "PST8PDT,M3.2.0,M11.1.0"},
    {"Mountain", "MST7MDT,M3.2.0,M11.1.0"},
    // Alberta stayed on UTC-6 from 1 Nov 2026 (tz database 2026f: America/Edmonton, "CST").
    {"Mountain (AB)", "CST6"},
    {"Arizona", "MST7"},
    {"Central", "CST6CDT,M3.2.0,M11.1.0"},
    {"Saskatchewan", "CST6"},
    {"Eastern", "EST5EDT,M3.2.0,M11.1.0"},
    {"Atlantic", "AST4ADT,M3.2.0,M11.1.0"},
    {"Newfoundland", "NST3:30NDT,M3.2.0,M11.1.0"},
    {"Alaska", "AKST9AKDT,M3.2.0,M11.1.0"},
    {"Hawaii", "HST10"},
    {"UK / Ireland", "GMT0BST,M3.5.0/1,M10.5.0"},
    {"Central EU", "CET-1CEST,M3.5.0,M10.5.0/3"},
    {"Eastern EU", "EET-2EEST,M3.5.0/3,M10.5.0/4"},
    {"India", "IST-5:30"},
    {"China", "CST-8"},
    {"Japan", "JST-9"},
    {"Sydney", "AEST-10AEDT,M10.1.0,M4.1.0/3"},
    {"New Zealand", "NZST-12NZDT,M9.5.0,M4.1.0/3"},
};
constexpr int kZoneCount = sizeof(kZones) / sizeof(kZones[0]);
constexpr int MAX_SCAN = 10;

int gZone = 0;
char gSsid[33] = "";  // saved network
char gPass[65] = "";

char gScanSsid[MAX_SCAN][33];
int gScanRssi[MAX_SCAN];
bool gScanOpen[MAX_SCAN];
int gScanCount = -2;  // -2 = no scan / failed, -1 = running

NetTime::State gState = NetTime::State::Idle;
char gTrySsid[33] = "";  // network the sync in progress is using
char gTryPass[65] = "";
bool gTrySave = false;
uint32_t gPhaseMs = 0;
uint32_t gLastAttemptMs = 0;  // last sync started (for the periodic re-sync)
char gMessage[28] = "";

void applyZone() {
  setenv("TZ", kZones[gZone].tz, 1);
  tzset();
}

void radioOff() {
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
}

void finish(NetTime::State s, const char *msg) {
  gState = s;
  snprintf(gMessage, sizeof(gMessage), "%s", msg);
  radioOff();
  Serial.printf("[time] %s\n", msg);
}

}  // namespace

namespace NetTime {

int zoneCount() { return kZoneCount; }
const Zone &zoneAt(int i) { return kZones[i]; }
int zone() { return gZone; }

void setZone(int i) {
  if (i < 0 || i >= kZoneCount) return;
  gZone = i;
  applyZone();
  Preferences p;
  if (p.begin("flipper", false)) {
    p.putString("tzName", kZones[i].name);  // by name, so adding zones never shifts a saved one
    p.end();
  }
  Serial.printf("[time] zone: %s (%s)\n", kZones[i].name, kZones[i].tz);
}

void begin() {
  Preferences p;
  if (p.begin("flipper", true)) {
    char name[16] = "";
    gZone = 0;  // UTC unless a saved zone is found
    if (p.getString("tzName", name, sizeof(name))) {
      for (int i = 0; i < kZoneCount; i++)
        if (strcmp(kZones[i].name, name) == 0) gZone = i;
    }
    if (!p.getString("wifiSsid", gSsid, sizeof(gSsid))) gSsid[0] = '\0';
    if (!p.getString("wifiPass", gPass, sizeof(gPass))) gPass[0] = '\0';
    p.end();
  }
  applyZone();
  WiFi.mode(WIFI_OFF);  // off unless syncing
  if (hasNetwork()) startSync(nullptr, nullptr, false);
}

bool hasNetwork() { return gSsid[0] != '\0'; }
const char *savedSsid() { return gSsid; }

void forget() {
  gSsid[0] = gPass[0] = '\0';
  Preferences p;
  if (p.begin("flipper", false)) {
    p.remove("wifiSsid");
    p.remove("wifiPass");
    p.end();
  }
  Serial.println("[time] saved network forgotten");
}

// Wi-Fi on at reduced transmit power: scanning and fetching the time work fine at 8.5 dBm, and
// the radio's current spikes are much smaller, so a weak USB / battery supply doesn't brown out.
void radioOn() {
  WiFi.mode(WIFI_STA);
  WiFi.setTxPower(WIFI_POWER_8_5dBm);
}

void startScan() {
  radioOn();
  WiFi.disconnect();
  gScanCount = WiFi.scanNetworks(true) == WIFI_SCAN_FAILED ? -2 : -1;
}

int scanCount() { return gScanCount; }
const char *scanSsid(int i) { return gScanSsid[i]; }
int scanRssi(int i) { return gScanRssi[i]; }
bool scanOpen(int i) { return gScanOpen[i]; }

void startSync(const char *ssid, const char *pass, bool save) {
  snprintf(gTrySsid, sizeof(gTrySsid), "%s", ssid ? ssid : gSsid);
  snprintf(gTryPass, sizeof(gTryPass), "%s", ssid ? pass : gPass);
  gTrySave = save;
  if (!gTrySsid[0]) {
    finish(State::Failed, "No network saved");
    return;
  }
  gLastAttemptMs = millis();
  radioOn();
  WiFi.begin(gTrySsid, gTryPass);
  gState = State::Connecting;
  gPhaseMs = millis();
  snprintf(gMessage, sizeof(gMessage), "Joining %.17s", gTrySsid);
  Serial.printf("[time] joining \"%s\"\n", gTrySsid);
}

void cancel() {
  if (gState == State::Connecting || gState == State::GettingTime) finish(State::Idle, "Cancelled");
}

State state() { return gState; }
const char *message() { return gMessage; }

void update() {
  // Re-sync in the background every NTP_RESYNC_MS while a network is saved: the ESP32's clock
  // drifts a second or two a day, and this also retries a boot sync that failed.
  if (hasNetwork() && gState != State::Connecting && gState != State::GettingTime && gScanCount != -1 &&
      millis() - gLastAttemptMs >= NTP_RESYNC_MS) {
    Serial.println("[time] periodic re-sync");
    startSync(nullptr, nullptr, false);
  }

  if (gScanCount == -1) {
    const int n = WiFi.scanComplete();
    if (n == WIFI_SCAN_FAILED) {
      gScanCount = -2;
    } else if (n >= 0) {
      gScanCount = n < MAX_SCAN ? n : MAX_SCAN;
      for (int i = 0; i < gScanCount; i++) {
        snprintf(gScanSsid[i], sizeof(gScanSsid[i]), "%s", WiFi.SSID(i).c_str());
        gScanRssi[i] = WiFi.RSSI(i);
        gScanOpen[i] = WiFi.encryptionType(i) == WIFI_AUTH_OPEN;
      }
      WiFi.scanDelete();
      if (gState != State::Connecting && gState != State::GettingTime) WiFi.mode(WIFI_OFF);
      Serial.printf("[time] scan: %d networks\n", gScanCount);
    }
  }

  if (gState == State::Connecting) {
    const wl_status_t st = WiFi.status();
    if (st == WL_CONNECTED) {
      // Wait for a real server reply, not just a plausible clock: after the first sync the clock
      // already reads a valid date, and that must not count as a fresh sync. IMMED sets the time
      // the moment the reply arrives (no slow slewing), so it is right to the second.
      sntp_set_sync_mode(SNTP_SYNC_MODE_IMMED);
      sntp_set_sync_status(SNTP_SYNC_STATUS_RESET);
      configTzTime(kZones[gZone].tz, "pool.ntp.org", "time.google.com");
      gState = State::GettingTime;
      gPhaseMs = millis();
      snprintf(gMessage, sizeof(gMessage), "Getting the time...");
    } else if (st == WL_CONNECT_FAILED) {
      finish(State::Failed, "Wrong password?");
    } else if (st == WL_NO_SSID_AVAIL && millis() - gPhaseMs > 3000) {
      finish(State::Failed, "Network not found");
    } else if (millis() - gPhaseMs > WIFI_CONNECT_TIMEOUT_MS) {
      finish(State::Failed, "Could not connect");
    }
  } else if (gState == State::GettingTime) {
    struct tm t;
    if (sntp_get_sync_status() == SNTP_SYNC_STATUS_COMPLETED && getLocalTime(&t, 0) && t.tm_year + 1900 >= 2024) {
      Clock::followSystemTime();
      if (gTrySave) {
        snprintf(gSsid, sizeof(gSsid), "%s", gTrySsid);
        snprintf(gPass, sizeof(gPass), "%s", gTryPass);
        Preferences p;
        if (p.begin("flipper", false)) {
          p.putString("wifiSsid", gSsid);
          p.putString("wifiPass", gPass);
          p.end();
        }
      }
      char msg[28];
      snprintf(msg, sizeof(msg), "Synced %02d:%02d:%02d", t.tm_hour, t.tm_min, t.tm_sec);
      finish(State::Done, msg);
    } else if (millis() - gPhaseMs > NTP_TIMEOUT_MS) {
      finish(State::Failed, "No time server reply");
    }
  }
}

}  // namespace NetTime
