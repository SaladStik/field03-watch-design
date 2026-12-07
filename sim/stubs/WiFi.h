#pragma once
// Simulated ESP32 Wi-Fi + SNTP, just the calls src/net_time.cpp makes. See sim_hw.cpp:
//   - a scan finds a few made-up networks after about a second
//   - secured networks accept any password of 8+ characters (shorter ones fail, to test errors)
//   - "NTP" is this computer's clock, with the time zone applied through the TZ variable
#include <stdint.h>
#include <time.h>

#include "Arduino.h"

#define WIFI_OFF 0
#define WIFI_STA 1
#define WIFI_SCAN_RUNNING (-1)
#define WIFI_SCAN_FAILED (-2)
#define WIFI_POWER_8_5dBm 34

enum wl_status_t {
  WL_IDLE_STATUS = 0,
  WL_NO_SSID_AVAIL = 1,
  WL_CONNECTED = 3,
  WL_CONNECT_FAILED = 4,
  WL_DISCONNECTED = 6,
};
enum wifi_auth_mode_t { WIFI_AUTH_OPEN = 0, WIFI_AUTH_WPA2_PSK = 3 };

class WiFiClass {
 public:
  bool mode(int m);
  bool setTxPower(int) { return true; }
  int16_t scanNetworks(bool async = false);
  int16_t scanComplete();
  void scanDelete() {}
  String SSID(uint8_t i);
  int32_t RSSI(uint8_t i);
  wifi_auth_mode_t encryptionType(uint8_t i);
  wl_status_t begin(const char *ssid, const char *pass);
  wl_status_t status();
  bool disconnect(bool wifiOff = false);
};
extern WiFiClass WiFi;

void configTzTime(const char *tz, const char *server1, const char *server2 = nullptr,
                  const char *server3 = nullptr);
bool getLocalTime(struct tm *info, uint32_t ms = 5000);
