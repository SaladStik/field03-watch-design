// Fake hardware for the desktop simulator. Implements the same headers as the ESP32-only
// modules it replaces (controls.cpp, ir_receiver.cpp, ir_transmitter.cpp, rf_radio.cpp,
// nfc_reader.cpp, battery.cpp), so
// everything above them - UI, storage, RF receive/transmit logic and the MIPS emulator - is the
// real firmware code.
#include <fcntl.h>
#include <math.h>
#include <sys/stat.h>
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
#include "battery.h"
#include "slot_files.h"
#include "nfc_reader.h"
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

// ---- NFC: a PN532 that reads whichever card key 5 "holds" to it ----
namespace {
bool gNfcArmed = false;
bool gNfcCardPending = false;
int gNfcNext = 0;
}  // namespace

void Sim::injectNfc() {
  if (!gNfcArmed) {
    Serial.println("[sim] NFC card ignored (reader not waiting)");
    return;
  }
  gNfcCardPending = true;
}

namespace NfcReader {
bool begin() {
  Serial.println("[nfc] PN532 ready (simulated)");
  return true;
}
bool ready() { return true; }
bool start(const char *&) {
  gNfcArmed = true;
  gNfcCardPending = false;
  Serial.println("[nfc] waiting for a card (key 5 taps one)");
  return true;
}
void stop() { gNfcArmed = gNfcCardPending = false; }
Status poll(NfcCard &out, const char *&err) {
  if (!gNfcArmed || !gNfcCardPending) return Status::None;
  gNfcArmed = gNfcCardPending = false;
  NfcCard card;
  uint8_t cc = 0;
  std::vector<uint8_t> data;
  if (gNfcNext++ % 2 == 0) {  // NTAG215 sticker holding https://github.com/SaladStik
    const uint8_t uid[] = {0x04, 0xA2, 0x3B, 0x5C, 0x6D, 0x7E, 0x80};
    memcpy(card.uid, uid, sizeof(uid));
    card.uidLen = sizeof(uid);
    cc = 0x3E;
    const char *rest = "github.com/SaladStik";
    const uint8_t n = (uint8_t)strlen(rest);
    data = {0x03, (uint8_t)(n + 5), 0xD1, 0x01, (uint8_t)(n + 1), 'U', 0x04};
    data.insert(data.end(), rest, rest + n);
    data.push_back(0xFE);
  } else {  // MIFARE Classic 1K access card
    const uint8_t uid[] = {0xDE, 0xAD, 0xBE, 0xEF};
    memcpy(card.uid, uid, sizeof(uid));
    card.uidLen = sizeof(uid);
  }
  if (!NfcCardInfo::process(card, cc, data.data(), data.size())) {
    err = "MIPS decode failed";
    return Status::Error;
  }
  out = card;
  Serial.printf("[nfc] card: %s, %u-byte UID, NDEF \"%s\"\n", NfcCardInfo::typeName(card.type),
                card.uidLen, card.ndef);
  return Status::Card;
}
}  // namespace NfcReader

// ---- battery: a cell slowly running down from 4.05 V ----
namespace Battery {
uint16_t millivolts() { return (uint16_t)(4050 - millis() / 60000); }
int percent() {
  const int mv = millivolts();
  return mv >= 4200 ? 100 : mv <= 3300 ? 0 : (mv - 3300) * 100 / 900;
}
}  // namespace Battery

// ---- serial input: stdin, non-blocking ----
namespace {
int gPeek = -1;
}
int HardwareSerial::available() {
  if (gPeek >= 0) return 1;
  static bool nonBlocking = false;
  if (!nonBlocking) {
    fcntl(0, F_SETFL, fcntl(0, F_GETFL) | O_NONBLOCK);
    nonBlocking = true;
  }
  unsigned char c;
  if (::read(0, &c, 1) == 1) gPeek = c;
  return gPeek >= 0;
}
int HardwareSerial::read() {
  if (!available()) return -1;
  const int c = gPeek;
  gPeek = -1;
  return c;
}

// ---- flash file system: files in sim/sim_files/ ----
namespace FsIo {
static std::string full(const char *path) { return std::string("sim_files") + path; }
bool begin() {
  mkdir("sim_files", 0755);
  return true;
}
long read(const char *path, uint8_t *buf, size_t max) {
  FILE *f = fopen(full(path).c_str(), "rb");
  if (!f) return -1;
  const long n = (long)fread(buf, 1, max, f);
  fclose(f);
  return n;
}
bool write(const char *path, const uint8_t *buf, size_t n) {
  FILE *f = fopen(full(path).c_str(), "wb");
  if (!f) return false;
  const bool ok = fwrite(buf, 1, n, f) == n;
  fclose(f);
  return ok;
}
void remove(const char *path) { ::remove(full(path).c_str()); }
}  // namespace FsIo

// ---------------------------------------------------------------- Bluetooth (fake)
// A handful of made-up neighbours whose signal wanders, including a Find My tracker that has
// "been following" for 11 minutes, and a phone that pairs 1.5 s after the remote starts.
#include "bt.h"
#include "bt_devices.h"

namespace {
Bt::Mode gBtMode = Bt::Mode::Off;
uint32_t gBtSince = 0, gBtLastAdv = 0;
bool gBtJiggle = false;
}  // namespace

namespace Bt {
Mode mode() { return gBtMode; }
static bool start(Mode m) {
  gBtMode = m;
  gBtSince = millis();
  Serial.printf("[bt] sim mode %d\n", (int)m);
  return true;
}
bool startScan() { return start(Mode::Scan); }
bool startRemote() { return start(Mode::Remote); }
bool startLink() { return start(Mode::Link); }
void stop() { gBtMode = Mode::Off; gBtJiggle = false; }
bool connected() { return gBtMode == Mode::Remote && millis() - gBtSince > 1500; }

void update() {
  if (gBtMode != Mode::Scan || millis() - gBtLastAdv < 400) return;
  gBtLastAdv = millis();
  struct Fake { const char *addr, *name; int rssi; uint8_t mfr[3]; uint8_t mfrLen; uint16_t svc; };
  static const Fake kFakes[] = {
      {"4c:1a:22:90:aa:01", "Nick's iPhone", -48, {0x4C, 0x00, 0x10}, 3, 0},
      {"f0:9e:4a:11:22:33", "", -63, {0x4C, 0x00, 0x12}, 3, 0},           // Find My tracker
      {"c8:3f:26:44:55:66", "Galaxy Buds2", -71, {0x75, 0x00, 0x01}, 3, 0},
      {"d4:f5:13:77:88:99", "", -80, {0}, 0, 0xFEED},                     // Tile
      {"a0:b7:65:00:11:22", "[TV] Samsung", -66, {0x75, 0x00, 0x42}, 3, 0},
      {"24:0a:c4:aa:bb:cc", "ESP32-thing", -88, {0xE5, 0x02, 0x00}, 3, 0},
  };
  const uint32_t now = millis();
  for (const Fake &f : kFakes) {
    const int jitter = (int)((now / 97 + f.rssi * 7) % 9) - 4;
    // The tracker's first sighting is backdated 11 minutes, so the detector flags it.
    const bool tracker = f.mfrLen == 3 && f.mfr[2] == 0x12;
    const uint32_t when = tracker && BtDevices::find(f.addr) < 0 ? now - 11UL * 60 * 1000 : now;
    BtDevices::seen(f.addr, f.name, f.rssi + jitter, f.mfr, f.mfrLen, &f.svc, f.svc ? 1 : 0, when);
    if (tracker && when != now) BtDevices::seen(f.addr, f.name, f.rssi, f.mfr, f.mfrLen, nullptr, 0, now);
  }
}

void key(uint8_t usage, uint8_t modifiers) { Serial.printf("[bt] key 0x%02X mods 0x%02X\n", usage, modifiers); }
void type(const char *text) { Serial.printf("[bt] type \"%s\"\n", text); }
void media(uint16_t usage) { Serial.printf("[bt] media 0x%02X\n", usage); }
void mouseMove(int8_t dx, int8_t dy) { Serial.printf("[bt] mouse %d,%d\n", dx, dy); }
void setJiggler(bool on) { gBtJiggle = on; }
bool jiggler() { return gBtJiggle; }
void unpairAll() { Serial.println("[bt] all pairings forgotten"); }
int linkRead() { return -1; }  // the simulator talks to MIMIC Studio over stdin instead
void linkWrite(const char *, size_t) {}
}  // namespace Bt
