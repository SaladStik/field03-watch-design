#include "bt.h"

#include <NimBLEDevice.h>
#include <NimBLEHIDDevice.h>

#include "battery.h"
#include "bt_devices.h"

namespace {

Bt::Mode gMode = Bt::Mode::Off;
volatile int gConnections = 0;
uint16_t gConnHandle = 0;

// ---- scan: the NimBLE task only queues results; update() files them on the main loop
struct Seen {
  char addr[18];
  char name[20];
  int8_t rssi;
  uint8_t mfr[4];  // enough for the company id and Apple's type byte
  uint8_t mfrLen;
  uint16_t svc[4];
  uint8_t nSvc;
};
QueueHandle_t gSeenQ = nullptr;

class ScanCallbacks : public NimBLEAdvertisedDeviceCallbacks {
  void onResult(NimBLEAdvertisedDevice *d) override {
    Seen s = {};
    snprintf(s.addr, sizeof(s.addr), "%s", d->getAddress().toString().c_str());
    if (d->haveName()) snprintf(s.name, sizeof(s.name), "%s", d->getName().c_str());
    s.rssi = (int8_t)d->getRSSI();
    if (d->haveManufacturerData()) {
      const std::string m = d->getManufacturerData();
      s.mfrLen = m.size() < sizeof(s.mfr) ? m.size() : sizeof(s.mfr);
      memcpy(s.mfr, m.data(), s.mfrLen);
    }
    for (int i = 0; i < d->getServiceUUIDCount() && s.nSvc < 4; i++) {
      const NimBLEUUID u = d->getServiceUUID(i);
      if (u.bitSize() == 16) s.svc[s.nSvc++] = u.getNative()->u16.value;
    }
    for (int i = 0; i < d->getServiceDataCount() && s.nSvc < 4; i++) {
      const NimBLEUUID u = d->getServiceDataUUID(i);
      if (u.bitSize() == 16) s.svc[s.nSvc++] = u.getNative()->u16.value;
    }
    xQueueSend(gSeenQ, &s, 0);  // full: drop it, the device advertises again soon
  }
} gScanCallbacks;

// ---- server (Remote and Link)
class ServerCallbacks : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer *, ble_gap_conn_desc *desc) override {
    gConnHandle = desc->conn_handle;
    gConnections = gConnections + 1;
  }
  void onDisconnect(NimBLEServer *) override {
    if (gConnections > 0) gConnections = gConnections - 1;
  }
} gServerCallbacks;

// HID report map: keyboard (report 1), consumer control (2), mouse (3).
const uint8_t kReportMap[] = {
    0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x85, 0x01,                    // keyboard
    0x05, 0x07, 0x19, 0xE0, 0x29, 0xE7, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x08, 0x81, 0x02,
    0x95, 0x01, 0x75, 0x08, 0x81, 0x01,                                // reserved byte
    0x95, 0x06, 0x75, 0x08, 0x15, 0x00, 0x25, 0x65, 0x05, 0x07, 0x19, 0x00, 0x29, 0x65, 0x81, 0x00,
    0xC0,
    0x05, 0x0C, 0x09, 0x01, 0xA1, 0x01, 0x85, 0x02,                    // consumer control
    0x15, 0x00, 0x26, 0xFF, 0x03, 0x19, 0x00, 0x2A, 0xFF, 0x03, 0x75, 0x10, 0x95, 0x01, 0x81, 0x00,
    0xC0,
    0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0x85, 0x03, 0x09, 0x01, 0xA1, 0x00,  // mouse
    0x05, 0x09, 0x19, 0x01, 0x29, 0x03, 0x15, 0x00, 0x25, 0x01, 0x95, 0x03, 0x75, 0x01, 0x81, 0x02,
    0x95, 0x01, 0x75, 0x05, 0x81, 0x03,
    0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x09, 0x38, 0x15, 0x81, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x03,
    0x81, 0x06, 0xC0, 0xC0,
};
NimBLEHIDDevice *gHid = nullptr;
NimBLECharacteristic *gKeyboard = nullptr, *gConsumer = nullptr, *gMouse = nullptr;
bool gJiggle = false;
uint32_t gLastJiggleMs = 0;
constexpr uint32_t JIGGLE_MS = 30000;

// Link: Nordic UART Service UUIDs (the de facto BLE serial port).
const char *const NUS = "6E400001-B5A3-F393-E0A9-E50E24DCCA9E";
const char *const NUS_RX = "6E400002-B5A3-F393-E0A9-E50E24DCCA9E";  // Studio writes here
const char *const NUS_TX = "6E400003-B5A3-F393-E0A9-E50E24DCCA9E";  // we notify here
NimBLECharacteristic *gLinkTx = nullptr;
QueueHandle_t gLinkQ = nullptr;

class LinkRxCallbacks : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic *c) override {
    const std::string v = c->getValue();
    for (char ch : v) xQueueSend(gLinkQ, &ch, 0);
  }
} gLinkRxCallbacks;

// Waits (briefly) for the stack to have buffers free, so back-to-back notifications are not
// dropped: they would corrupt a file transfer or a keystroke.
void waitForBuffers() {
  const uint32_t start = millis();
  while (os_msys_num_free() < 4 && millis() - start < 300) delay(2);
}

void notify(NimBLECharacteristic *c, const uint8_t *data, size_t n) {
  if (!c || !gConnections) return;
  waitForBuffers();
  c->setValue(data, n);
  c->notify();
}

bool radioOn() {
  Bt::stop();
  NimBLEDevice::init(Bt::NAME);
  NimBLEDevice::setPower(ESP_PWR_LVL_N0);  // 0 dBm: plenty for a room, and far smaller current spikes than +9
  return true;
}

void advertise(const NimBLEUUID &uuid, uint16_t appearance) {
  NimBLEAdvertising *adv = NimBLEDevice::getAdvertising();
  adv->addServiceUUID(uuid);
  if (appearance) adv->setAppearance(appearance);
  adv->start();
}

}  // namespace

namespace Bt {

Mode mode() { return gMode; }
bool connected() { return gConnections > 0; }

void stop() {
  if (gMode == Mode::Off) return;
  if (gMode == Mode::Scan) NimBLEDevice::getScan()->stop();
  delete gHid;
  gHid = nullptr;
  gKeyboard = gConsumer = gMouse = gLinkTx = nullptr;
  gJiggle = false;
  NimBLEDevice::deinit(true);
  gConnections = 0;
  gMode = Mode::Off;
  Serial.println("[bt] off");
}

bool startScan() {
  radioOn();
  if (!gSeenQ) gSeenQ = xQueueCreate(32, sizeof(Seen));
  NimBLEScan *scan = NimBLEDevice::getScan();
  scan->setAdvertisedDeviceCallbacks(&gScanCallbacks, true);  // every advert: live RSSI
  scan->setActiveScan(true);  // ask for scan responses too (that's where many names are)
  scan->setInterval(100);
  scan->setWindow(90);
  scan->setMaxResults(0);     // we keep our own table, not NimBLE's
  scan->start(0, nullptr, false);
  gMode = Mode::Scan;
  Serial.println("[bt] scanning");
  return true;
}

bool startRemote() {
  radioOn();
  NimBLEDevice::setSecurityAuth(true, false, true);  // bond, "just works" pairing
  NimBLEDevice::setSecurityIOCap(BLE_HS_IO_NO_INPUT_OUTPUT);
  NimBLEServer *server = NimBLEDevice::createServer();
  server->setCallbacks(&gServerCallbacks);
  gHid = new NimBLEHIDDevice(server);
  gKeyboard = gHid->inputReport(1);
  gConsumer = gHid->inputReport(2);
  gMouse = gHid->inputReport(3);
  gHid->manufacturer()->setValue("MIMIC");
  gHid->pnp(0x02, 0xE502, 0xA111, 0x0210);
  gHid->hidInfo(0x00, 0x01);
  gHid->reportMap((uint8_t *)kReportMap, sizeof(kReportMap));
  gHid->startServices();
  const int pct = Battery::percent();
  gHid->setBatteryLevel(pct >= 0 ? pct : 100);
  advertise(gHid->hidService()->getUUID(), 0x03C1);  // appearance: keyboard
  gMode = Mode::Remote;
  Serial.println("[bt] remote: pair \"MIMIC MK1\" in the phone's Bluetooth settings");
  return true;
}

bool startLink() {
  radioOn();
  if (!gLinkQ) gLinkQ = xQueueCreate(1024, 1);
  xQueueReset(gLinkQ);
  NimBLEDevice::setMTU(185);
  NimBLEServer *server = NimBLEDevice::createServer();
  server->setCallbacks(&gServerCallbacks);
  NimBLEService *svc = server->createService(NUS);
  gLinkTx = svc->createCharacteristic(NUS_TX, NIMBLE_PROPERTY::NOTIFY);
  NimBLECharacteristic *rx = svc->createCharacteristic(NUS_RX, NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR);
  rx->setCallbacks(&gLinkRxCallbacks);
  svc->start();
  advertise(svc->getUUID(), 0);
  gMode = Mode::Link;
  Serial.println("[bt] studio link: waiting for MIMIC Studio");
  return true;
}

void update() {
  if (gMode == Mode::Scan && gSeenQ) {
    Seen s;
    while (xQueueReceive(gSeenQ, &s, 0) == pdTRUE)
      BtDevices::seen(s.addr, s.name, s.rssi, s.mfr, s.mfrLen, s.svc, s.nSvc, millis());
  }
  if (gMode == Mode::Remote && gJiggle && connected() && millis() - gLastJiggleMs >= JIGGLE_MS) {
    gLastJiggleMs = millis();
    mouseMove(4, 0);
    delay(30);
    mouseMove(-4, 0);
  }
}

void key(uint8_t usage, uint8_t modifiers) {
  uint8_t r[8] = {modifiers, 0, usage, 0, 0, 0, 0, 0};
  notify(gKeyboard, r, sizeof(r));
  memset(r, 0, sizeof(r));
  notify(gKeyboard, r, sizeof(r));
}

void type(const char *text) {
  static const char kPlain[] = "-=[]\\;'`,./", kShifted[] = "_+{}|:\"~<>?", kShiftDigits[] = "!@#$%^&*()";
  static const uint8_t kPunct[] = {0x2D, 0x2E, 0x2F, 0x30, 0x31, 0x33, 0x34, 0x35, 0x36, 0x37, 0x38};
  for (const char *p = text; *p; p++) {
    const char c = *p;
    uint8_t usage = 0, mods = 0;
    const char *at;
    if (c >= 'a' && c <= 'z') usage = 0x04 + c - 'a';
    else if (c >= 'A' && c <= 'Z') usage = 0x04 + c - 'A', mods = 0x02;  // left shift
    else if (c >= '1' && c <= '9') usage = 0x1E + c - '1';
    else if (c == '0') usage = 0x27;
    else if (c == ' ') usage = 0x2C;
    else if (c == '\n') usage = KEY_ENTER;
    else if ((at = strchr(kPlain, c))) usage = kPunct[at - kPlain];
    else if ((at = strchr(kShifted, c))) usage = kPunct[at - kShifted], mods = 0x02;
    else if ((at = strchr(kShiftDigits, c))) usage = 0x1E + (at - kShiftDigits), mods = 0x02;
    if (usage) key(usage, mods);
  }
}

void media(uint16_t usage) {
  uint8_t r[2] = {(uint8_t)usage, (uint8_t)(usage >> 8)};
  notify(gConsumer, r, sizeof(r));
  r[0] = r[1] = 0;
  notify(gConsumer, r, sizeof(r));
}

void mouseMove(int8_t dx, int8_t dy) {
  uint8_t r[4] = {0, (uint8_t)dx, (uint8_t)dy, 0};
  notify(gMouse, r, sizeof(r));
}

void setJiggler(bool on) {
  gJiggle = on;
  gLastJiggleMs = millis() - JIGGLE_MS;  // first nudge right away, so it visibly works
}
bool jiggler() { return gJiggle; }

void unpairAll() {
  const Mode was = gMode;
  if (was == Mode::Off) NimBLEDevice::init(NAME);
  NimBLEDevice::deleteAllBonds();
  if (was == Mode::Off) NimBLEDevice::deinit(true);
  Serial.println("[bt] all pairings forgotten");
}

int linkRead() {
  char c;
  return gLinkQ && gMode == Mode::Link && xQueueReceive(gLinkQ, &c, 0) == pdTRUE ? (uint8_t)c : -1;
}

void linkWrite(const char *data, size_t n) {
  if (gMode != Mode::Link || !gLinkTx || !gConnections) return;
  const uint16_t mtu = NimBLEDevice::getServer()->getPeerMTU(gConnHandle);
  const size_t chunk = mtu > 3 ? mtu - 3 : 20;  // one notification carries MTU - 3 bytes
  for (size_t off = 0; off < n; off += chunk)
    notify(gLinkTx, (const uint8_t *)data + off, n - off < chunk ? n - off : chunk);
}

}  // namespace Bt
