// Fake hardware for the desktop simulator. Implements the same headers as the ESP32-only
// modules it replaces (controls.cpp, ir_receiver.cpp, ir_transmitter.cpp, rf_radio.cpp), so
// everything above them - UI, storage, RF receive/transmit logic and the MIPS emulator - is the
// real firmware code.
#include <math.h>
#include <unistd.h>

#include <chrono>
#include <deque>
#include <map>
#include <string>
#include <thread>
#include <vector>

#include <Arduino.h>
#include <Preferences.h>
#include <WiFi.h>
#include <esp_sntp.h>
#include <Wire.h>

#include "config.h"
#include "ir_receiver.h"
#include "ir_transmitter.h"
#include "rf_codec.h"
#include "rf_radio.h"
#include "rf_settings.h"
#include "sim.h"

HardwareSerial Serial;
TwoWire Wire;

// ---- time ----
// SIM_SPEED scales simulated time against real time (0.5 = everything at half speed, handy for
// watching animations; 2 = double speed). Default 1.
static const auto kStart = std::chrono::steady_clock::now();
static double speed() {
  static const double v = [] {
    const char *e = getenv("SIM_SPEED");
    const double d = e ? atof(e) : 1.0;
    return d > 0 ? d : 1.0;
  }();
  return v;
}
uint32_t micros() {
  const double realUs = (double)std::chrono::duration_cast<std::chrono::microseconds>(
                            std::chrono::steady_clock::now() - kStart).count();
  return (uint32_t)(uint64_t)(realUs * speed());
}
uint32_t millis() { return micros() / 1000; }
void delay(uint32_t ms) { std::this_thread::sleep_for(std::chrono::microseconds((int64_t)(ms * 1000 / speed()))); }
void delayMicroseconds(uint32_t us) { std::this_thread::sleep_for(std::chrono::microseconds((int64_t)(us / speed()))); }

// ---- flash (Preferences) ----
namespace {
std::map<std::string, std::vector<uint8_t>> gFlash;
bool gFlashLoaded = false;
const char *flashPath() {
  const char *p = getenv("SIM_FLASH");
  return p ? p : "sim_flash.bin";
}
void flashLoad() {
  gFlashLoaded = true;
  FILE *f = fopen(flashPath(), "rb");
  if (!f) return;
  uint32_t kl, vl;
  while (fread(&kl, 4, 1, f) == 1 && kl < 256) {
    std::string k(kl, 0);
    if (fread(&k[0], 1, kl, f) != kl || fread(&vl, 4, 1, f) != 1 || vl > 65536) break;
    std::vector<uint8_t> v(vl);
    if (vl && fread(v.data(), 1, vl, f) != vl) break;
    gFlash[k] = v;
  }
  fclose(f);
}
void flashSave() {
  FILE *f = fopen(flashPath(), "wb");
  if (!f) return;
  for (auto &kv : gFlash) {
    const uint32_t kl = kv.first.size(), vl = kv.second.size();
    fwrite(&kl, 4, 1, f);
    fwrite(kv.first.data(), 1, kl, f);
    fwrite(&vl, 4, 1, f);
    fwrite(kv.second.data(), 1, vl, f);
  }
  fclose(f);
}
}  // namespace

bool Preferences::begin(const char *ns, bool) {
  if (!gFlashLoaded) flashLoad();
  snprintf(ns_, sizeof(ns_), "%s", ns);
  return true;
}
size_t Preferences::putBytes(const char *key, const void *v, size_t n) {
  gFlash[std::string(ns_) + "/" + key].assign((const uint8_t *)v, (const uint8_t *)v + n);
  flashSave();
  return n;
}
size_t Preferences::getBytes(const char *key, void *v, size_t n) {
  auto it = gFlash.find(std::string(ns_) + "/" + key);
  if (it == gFlash.end() || it->second.size() > n) return 0;
  memcpy(v, it->second.data(), it->second.size());
  return it->second.size();
}
bool Preferences::remove(const char *key) {
  const bool had = gFlash.erase(std::string(ns_) + "/" + key) > 0;
  if (had) flashSave();
  return had;
}
size_t Preferences::getBytesLength(const char *key) {
  auto it = gFlash.find(std::string(ns_) + "/" + key);
  return it == gFlash.end() ? 0 : it->second.size();
}

// ---- encoder + buttons ----
namespace {
std::deque<Controls::Event> gEvents;
}
void Sim::pushEvent(Controls::Event e) { gEvents.push_back(e); }

namespace Controls {
void begin() { Serial.println("[ctrl] simulated: arrows/wheel = rotate, Enter = press, R/T = buttons"); }
Event poll() {
  if (gEvents.empty()) return Event::None;
  const Event e = gEvents.front();
  gEvents.pop_front();
  return e;
}
}  // namespace Controls

// ---- IR ----
namespace {
bool gIrListening = false;
bool gIrPending = false;
uint8_t gIrCommand = 0x10;
}  // namespace

void Sim::injectIr() {
  if (!gIrListening) {
    Serial.println("[sim] IR signal ignored: not recording (IR Tools > New Recording first)");
    return;
  }
  gIrPending = true;
}

namespace IrRx {
void start() {
  gIrListening = true;
  gIrPending = false;
  Serial.println("[ir] listening (simulated)");
}
void stop() { gIrListening = false; }
Status poll(IrSignal &out, const char *&) {
  if (!gIrPending) return Status::None;
  gIrPending = false;
  IrSignal s;
  s.protocolId = 8;
  snprintf(s.protocolName, sizeof(s.protocolName), "NEC");
  s.address = 0x04;
  s.command = gIrCommand++;
  s.bitCount = 32;
  // NEC: address, ~address, command, ~command, LSB first.
  s.rawData = (uint64_t)s.address | (uint64_t)(uint8_t)~s.address << 8 | (uint64_t)s.command << 16 |
              (uint64_t)(uint8_t)~s.command << 24;
  uint16_t n = 0;
  s.rawTimings[n++] = 9000;
  s.rawTimings[n++] = 4500;
  for (int i = 0; i < 32; i++) {
    s.rawTimings[n++] = 560;
    s.rawTimings[n++] = (s.rawData >> i) & 1 ? 1690 : 560;
  }
  s.rawTimings[n++] = 560;
  s.rawLen = n;
  out = s;
  Serial.printf("[ir] frame: protocol=NEC addr=0x%X cmd=0x%X bits=32 (simulated)\n", s.address, s.command);
  return Status::Signal;
}
}  // namespace IrRx

namespace IrTx {
void begin() { Serial.printf("[tx] transmitter on GPIO%d (simulated)\n", PIN_IR_TX); }
bool canReplay(const IrSignal &sig, const char *&reason) {
  if (!sig.valid) {
    reason = "Empty slot";
    return false;
  }
  return true;
}
bool send(const IrSignal &sig) {
  if (!sig.valid) return false;
  Serial.printf("[tx] (simulated) sent %s addr=0x%X cmd=0x%X\n", sig.protocolName, sig.address, sig.command);
  delay(70);
  return true;
}
}  // namespace IrTx

// ---- CC1101 ----
namespace {
enum class RadioMode { Idle, Packet, Rssi, Raw };
RadioMode gMode = RadioMode::Idle;
RfParams gParams;
std::vector<uint8_t> gPacket;
bool gPacketPending = false;
uint8_t gPeerSeq = 0;
uint32_t gTxDoneMs = 0;
bool gTxBusy = false;
std::vector<uint32_t> gEdgeUs;
std::vector<uint8_t> gEdgeLevel;
bool gRawReady = false;

// Pretend transmitters for the scanner: frequency (MHz) and strength (dBm).
struct Emitter { float mhz, dbm; };
const Emitter kEmitters[] = {{315.00f, -68}, {433.92f, -48}, {868.35f, -60}, {915.00f, -75}};

void addEdge(uint32_t &t, uint32_t durUs, uint8_t levelAfter) {
  if (gEdgeUs.size() > RF_RAW_MAX_PULSES) return;  // real capture buffer is RF_RAW_MAX_PULSES + 1
  gEdgeUs.push_back(t);
  gEdgeLevel.push_back(levelAfter);
  t += durUs;
}
}  // namespace

void Sim::injectRfPacket() {
  if (gMode != RadioMode::Packet) {
    Serial.println("[sim] RF packet ignored: not listening in Packet Mode");
    return;
  }
  static const uint8_t kPayload[] = {'P', 'I', 'N', 'G'};
  uint8_t buf[RF_MAX_PACKET];
  // The other device frames its packet with the same codec (which runs in the MIPS emulator).
  const size_t n = RfCodec::encode(RfCodec::TYPE_TEST, gPeerSeq++, kPayload, sizeof(kPayload), buf, sizeof(buf));
  gPacket.assign(buf, buf + n);
  gPacketPending = true;
}

void Sim::injectOok() {
  if (gMode != RadioMode::Raw) {
    Serial.println("[sim] OOK signal ignored: not listening in Raw OOK Mode");
    return;
  }
  // PT2262-style: 24 bits (0 = short mark/long space, 1 = long mark/short space), then a sync
  // gap; sent 3 times like a real remote.
  const uint32_t code = 0xA5C3F0, T = 350;
  gEdgeUs.clear();
  gEdgeLevel.clear();
  uint32_t t = micros();
  for (int frame = 0; frame < 3; frame++) {
    for (int b = 23; b >= 0; b--) {
      const bool one = (code >> b) & 1;
      addEdge(t, one ? 3 * T : T, 1);
      addEdge(t, one ? T : 3 * T, 0);
    }
    addEdge(t, T, 1);        // sync mark
    addEdge(t, 31 * T, 0);   // sync gap (under RF_RAW_IDLE_US, so the capture continues)
  }
  gRawReady = true;
}

void Sim::injectNoise() {
  if (gMode != RadioMode::Raw) {
    Serial.println("[sim] noise ignored: not listening in Raw OOK Mode");
    return;
  }
  gEdgeUs.clear();
  gEdgeLevel.clear();
  uint32_t t = micros();
  for (int i = 0; i < 6; i++) {
    addEdge(t, 20 + rand() % 40, 1);
    addEdge(t, 30 + rand() % 200, 0);
  }
  gRawReady = true;
}

namespace RfRadio {
RfParams defaults() { return RfSettingsStore::toParams(); }
bool begin() {
  Serial.println("[rf] CC1101 ready (simulated)");
  return true;
}
bool ready() { return true; }
bool apply(const RfParams &p) {
  gParams = p;
  return true;
}
void standby() { gMode = RadioMode::Idle; }
bool tune(float f) {
  gParams.freqMHz = f;
  return true;
}
float rssi() {
  if (gMode != RadioMode::Rssi) return -58;
  float best = -100 + (rand() % 60) / 10.0f;  // noise floor with a little jitter
  for (const Emitter &e : kEmitters) {
    const float df = (gParams.freqMHz - e.mhz) / 0.25f;
    const float lvl = -100 + (e.dbm + 100) * expf(-df * df) + (rand() % 30) / 10.0f;
    if (lvl > best) best = lvl;
  }
  return best;
}
bool startRssiSampling() {
  gMode = RadioMode::Rssi;
  return true;
}
void stopRssiSampling() { gMode = RadioMode::Idle; }
bool startReceive() {
  gMode = RadioMode::Packet;
  gPacketPending = false;
  return true;
}
bool packetPending() { return gMode == RadioMode::Packet && gPacketPending; }
RxResult readPacket(uint8_t *buf, uint8_t &len, float &rssiDbm, uint8_t &lqi) {
  gPacketPending = false;
  len = (uint8_t)gPacket.size();
  memcpy(buf, gPacket.data(), len);
  rssiDbm = -58;
  lqi = 40;
  return RxResult::Packet;
}
bool startTransmit(const uint8_t *data, uint8_t len) {
  Serial.printf("[rf] (simulated) TX %u bytes on %.2f MHz:", len, gParams.freqMHz);
  for (uint8_t i = 0; i < len; i++) Serial.printf(" %02X", data[i]);
  Serial.println();
  gTxBusy = true;
  gTxDoneMs = millis() + 30;
  return true;
}
TxState pollTransmit() {
  if (!gTxBusy) return TxState::Failed;
  if (millis() < gTxDoneMs) return TxState::Busy;
  gTxBusy = false;
  return TxState::Done;
}
bool startRawReceive() {
  gMode = RadioMode::Raw;
  gRawReady = false;
  gEdgeUs.clear();
  gEdgeLevel.clear();
  return true;
}
bool rawPoll(uint32_t *edgeUs, uint8_t *level, uint16_t &count) {
  if (!gRawReady) return false;
  gRawReady = false;
  count = (uint16_t)gEdgeUs.size();
  memcpy(edgeUs, gEdgeUs.data(), count * sizeof(uint32_t));
  memcpy(level, gEdgeLevel.data(), count);
  gEdgeUs.clear();
  gEdgeLevel.clear();
  return true;
}
void stopRawReceive() { gMode = RadioMode::Idle; }
uint16_t rawEdgeCount() { return (uint16_t)gEdgeUs.size(); }
bool rawTransmit(const uint16_t *d, uint16_t count) {
  uint32_t total = 0;
  for (uint16_t i = 0; i < count; i++) total += d[i];
  Serial.printf("[rf] (simulated) raw TX %u pulses, %lu us on %.2f MHz\n", count, (unsigned long)total,
                gParams.freqMHz);
  delay(total / 1000 < RF_RAW_MAX_TX_MS ? total / 1000 : RF_RAW_MAX_TX_MS);
  return true;
}
}  // namespace RfRadio

// ---- Wi-Fi + SNTP ----
WiFiClass WiFi;
namespace {
struct FakeNet { const char *ssid; int32_t rssi; bool secured; };
const FakeNet kNets[] = {{"RetroNet", -48, true}, {"MIMIC-LAB", -61, true}, {"Coffee_Free", -72, false},
                         {"Neighbour5G", -84, true}};
constexpr int kNetCount = sizeof(kNets) / sizeof(kNets[0]);
uint32_t gScanDoneMs = 0;
bool gScanning = false;
wl_status_t gWifiStatus = WL_DISCONNECTED;
uint32_t gConnectDoneMs = 0;
wl_status_t gConnectResult = WL_DISCONNECTED;
uint32_t gNtpReadyMs = 0;
bool gNtpStarted = false;
}  // namespace

bool WiFiClass::mode(int m) {
  if (m == WIFI_OFF) gWifiStatus = WL_DISCONNECTED;
  return true;
}
int16_t WiFiClass::scanNetworks(bool async) {
  gScanning = true;
  gScanDoneMs = millis() + 1200;
  if (!async) {
    while (millis() < gScanDoneMs) delay(10);
    return scanComplete();
  }
  return WIFI_SCAN_RUNNING;
}
int16_t WiFiClass::scanComplete() {
  if (!gScanning) return WIFI_SCAN_FAILED;
  return millis() < gScanDoneMs ? WIFI_SCAN_RUNNING : kNetCount;
}
String WiFiClass::SSID(uint8_t i) { return i < kNetCount ? kNets[i].ssid : ""; }
int32_t WiFiClass::RSSI(uint8_t i) { return i < kNetCount ? kNets[i].rssi : -127; }
wifi_auth_mode_t WiFiClass::encryptionType(uint8_t i) {
  return i < kNetCount && kNets[i].secured ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
}
wl_status_t WiFiClass::begin(const char *ssid, const char *pass) {
  gConnectResult = WL_NO_SSID_AVAIL;
  for (const FakeNet &n : kNets) {
    if (strcmp(n.ssid, ssid) == 0) gConnectResult = (!n.secured || strlen(pass) >= 8) ? WL_CONNECTED : WL_CONNECT_FAILED;
  }
  Serial.printf("[sim] Wi-Fi: joining \"%s\" (%s)\n", ssid,
                gConnectResult == WL_CONNECTED ? "will succeed" : "will fail");
  gWifiStatus = WL_IDLE_STATUS;
  gConnectDoneMs = millis() + 1500;
  return gWifiStatus;
}
wl_status_t WiFiClass::status() {
  if (gWifiStatus == WL_IDLE_STATUS && millis() >= gConnectDoneMs) gWifiStatus = gConnectResult;
  return gWifiStatus;
}
bool WiFiClass::disconnect(bool) {
  gWifiStatus = WL_DISCONNECTED;
  return true;
}

void configTzTime(const char *tz, const char *, const char *, const char *) {
  setenv("TZ", tz, 1);
  tzset();
  gNtpStarted = true;
  gNtpReadyMs = millis() + 800;  // the "server" answers after a moment
}
void sntp_set_sync_mode(sntp_sync_mode_t) {}
void sntp_set_sync_status(sntp_sync_status_t st) {
  if (st == SNTP_SYNC_STATUS_RESET) gNtpStarted = false;
}
sntp_sync_status_t sntp_get_sync_status() {
  if (!gNtpStarted || millis() < gNtpReadyMs) return SNTP_SYNC_STATUS_RESET;
  gNtpStarted = false;  // reading "completed" resets it, like ESP-IDF
  return SNTP_SYNC_STATUS_COMPLETED;
}
bool getLocalTime(struct tm *info, uint32_t) {
  const time_t now = time(nullptr);
  localtime_r(&now, info);
  return true;
}
