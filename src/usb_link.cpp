#include "usb_link.h"

#include <Arduino.h>
#include <stdarg.h>

#include "battery.h"
#include "bt.h"
#include "bt_devices.h"
#include "clock.h"
#include "config.h"
#include "display.h"
#include "net_time.h"
#include "nfc_store.h"
#include "rf_settings.h"
#include "rf_storage.h"
#include "signal_store.h"
#include "slot_files.h"
#include "ui.h"

namespace {

// An import in progress.
bool gPutting = false;
SlotKind gPutKind;
int gPutSlot = 0;
size_t gPutSize = 0, gPutGot = 0;
uint32_t gPutLastMs = 0;
uint8_t gBuf[SlotFiles::MAX_FILE];
constexpr uint32_t PUT_TIMEOUT_MS = 3000;

// Replies go back the way the command came: the USB serial port or Bluetooth (Bt link).
enum class Sink : uint8_t { Usb, Ble };
Sink gSink = Sink::Usb;

void out(const char *fmt, ...) {
  char buf[320];
  va_list ap;
  va_start(ap, fmt);
  int n = vsnprintf(buf, sizeof(buf), fmt, ap);
  va_end(ap);
  if (n <= 0) return;
  if (n >= (int)sizeof(buf)) n = sizeof(buf) - 1;
  if (gSink == Sink::Ble) Bt::linkWrite(buf, n);
  else Serial.write((const uint8_t *)buf, n);
}

// A command line being collected, one per source.
struct LineIn {
  char text[2 * 64 + 16];
  size_t len = 0;
  bool overflow = false;
};
LineIn gUsbIn, gBleIn;

Controls::Event gKeys[8];  // remote presses waiting for the UI (a small FIFO)
uint8_t gKeyHead = 0, gKeyCount = 0;
uint32_t gLastFrame = 0xFFFFFFFF;

void sendHex(const uint8_t *buf, size_t n) {
  static const char kHex[] = "0123456789ABCDEF";
  char line[3 + 128 + 2] = "#d ";
  for (size_t off = 0; off < n; off += 64) {
    size_t len = 3;
    for (size_t i = off; i < n && i < off + 64; i++) {
      line[len++] = kHex[buf[i] >> 4];
      line[len++] = kHex[buf[i] & 15];
    }
    line[len++] = '\n';
    line[len] = '\0';
    out("%s", line);
  }
  out("#end\n");
}

void reloadStores() {
  SignalStore::load();
  RfStorage::load();
  NfcStore::load();
}

int hexVal(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

void sendFile(const char *name) {
  SlotKind k;
  int slot;
  size_t n = 0;
  if (!SlotFiles::parseName(name, k, slot) || !(n = SlotFiles::readFile(k, slot, gBuf, sizeof(gBuf)))) {
    out("#err no such slot\n");
    return;
  }
  sendHex(gBuf, n);
}

// One-line summary of a saved slot and its name, for MIMIC Studio's file list.
bool describe(SlotKind k, int s, char *detail, size_t n, const char *&name) {
  if (k == SlotKind::Ir) {
    const IrSignal *r = SignalStore::get(s);
    if (!r) return false;
    if (r->rawOnly) snprintf(detail, n, "Raw, %u pulses", r->rawLen);
    else snprintf(detail, n, "%s 0x%02X", r->protocolName, r->command);
    name = r->name;
  } else if (k == SlotKind::Rf) {
    const RfRecording *r = RfStorage::get(s);
    if (!r) return false;
    snprintf(detail, n, "%.2f MHz %s", r->params.freqMHz, r->kind == RfKind::RawOok ? "OOK" : "packet");
    name = r->name;
  } else {
    const NfcCard *c = NfcStore::get(s);
    if (!c) return false;
    snprintf(detail, n, "%s", NfcCardInfo::typeName(c->type));
    name = c->name;
  }
  return true;
}

void list() {
  for (int k = 0; k < SLOT_KINDS; k++) {
    for (int s = 0; s < NUM_SLOTS; s++) {
      const size_t n = SlotFiles::readFile((SlotKind)k, s, gBuf, sizeof(gBuf));
      char detail[32];
      const char *name = "";
      if (n && !SlotFiles::check((SlotKind)k, gBuf, n) && describe((SlotKind)k, s, detail, sizeof(detail), name)) {
        out("#f %s%d %u %s\t%s\n", SlotFiles::kindName((SlotKind)k), s + 1, (unsigned)n, detail, name);
      }
    }
  }
  out("#end\n");
}

// ---- settings (#cfg / #set / #wscan / #wlist), so MIMIC Studio can change them without the
// watch's own menus. Same stores and rules as the menus use.
void sendConfig() {
  const RfSettings &s = RfSettingsStore::get();
  char t[6];
  Clock::format(t, sizeof(t));
  out("#c band %d\n#c freq %.2f\n#c mod %s\n#c rate %.1f\n#c bw %.0f\n#c power %d\n#c rxmode %s\n",
                (int)s.band, s.freqMHz, s.modulation == RfModulation::Ook ? "ook" : "fsk", s.bitRateKbps,
                s.rxBwKHz, s.powerDbm, s.rxMode == RfRxMode::RawOok ? "raw" : "packet");
  out("#c hour12 %d\n", Clock::hour12());
  out("#c zone %d\n#c time %s\n#c synced %d\n#c wifi %s\n#c wifistate %d %s\n", NetTime::zone(), t,
                Clock::synced(), NetTime::savedSsid(), (int)NetTime::state(), NetTime::message());
  out("#o band");  // name:min:max:preset/preset
  for (int i = 0; i < RF_BAND_COUNT; i++) {
    const RfBandInfo &b = rfBandInfo((RfBand)i);
    out(" %s:%.0f:%.0f:%.2f", b.name, b.minMHz, b.maxMHz, b.presets[0]);
    if (b.presetCount > 1) out("/%.2f", b.presets[1]);
  }
  out("\n#o rate");
  for (int i = 0; i < kRfBitRateCount; i++) out(" %.1f", kRfBitRates[i]);
  out("\n#o bw");
  for (int i = 0; i < kRfRxBandwidthCount; i++) out(" %.0f", kRfRxBandwidths[i]);
  out("\n#o power");
  for (int i = 0; i < rfPowerCount(); i++) out(" %d", kRfPowers[i]);
  out("\n#o zone ");
  for (int i = 0; i < NetTime::zoneCount(); i++) out("%s%s", i ? "|" : "", NetTime::zoneAt(i).name);
  out("\n#end\n");
}

bool oneOf(const float *list, int n, float v) {
  for (int i = 0; i < n; i++)
    if (fabsf(list[i] - v) < 0.01f) return true;
  return false;
}

// Applies one setting. Returns nullptr when done, else why not.
const char *setConfig(const char *key, char *val) {
  RfSettings &s = RfSettingsStore::get();
  bool rf = true;
  if (!strcmp(key, "band")) {
    const int b = atoi(val);
    if (b < 0 || b >= RF_BAND_COUNT) return "not a band";
    RfSettingsStore::setBand((RfBand)b);
  } else if (!strcmp(key, "freq")) {
    RfBand b;
    const float f = atof(val);
    if (!rfBandOf(f, b)) return "outside the radio's bands (300-348, 387-464, 779-928 MHz)";
    s.band = b;
    RfSettingsStore::setFrequency(f);
  } else if (!strcmp(key, "mod")) {
    if (strcmp(val, "ook") && strcmp(val, "fsk")) return "use fsk or ook";
    s.modulation = !strcmp(val, "ook") ? RfModulation::Ook : RfModulation::Fsk2;
  } else if (!strcmp(key, "rate")) {
    if (!oneOf(kRfBitRates, kRfBitRateCount, atof(val))) return "not a supported value";
    s.bitRateKbps = atof(val);
  } else if (!strcmp(key, "bw")) {
    if (!oneOf(kRfRxBandwidths, kRfRxBandwidthCount, atof(val))) return "not a supported value";
    s.rxBwKHz = atof(val);
  } else if (!strcmp(key, "power")) {
    const int p = atoi(val);
    bool ok = false;
    for (int i = 0; i < rfPowerCount(); i++) ok |= kRfPowers[i] == p;
    if (!ok) return "not allowed by the power limit in config.h";
    s.powerDbm = (int8_t)p;
  } else if (!strcmp(key, "rxmode")) {
    if (strcmp(val, "raw") && strcmp(val, "packet")) return "use packet or raw";
    s.rxMode = !strcmp(val, "raw") ? RfRxMode::RawOok : RfRxMode::Packet;
  } else {
    rf = false;
    if (!strcmp(key, "hour12")) {
      if (strcmp(val, "0") && strcmp(val, "1")) return "use 0 (24-hour) or 1 (12-hour)";
      Clock::setHour12(val[0] == '1');
    } else if (!strcmp(key, "zone")) {
      const int z = atoi(val);
      if (z < 0 || z >= NetTime::zoneCount()) return "not a time zone";
      NetTime::setZone(z);
    } else if (!strcmp(key, "time")) {
      char *colon = strchr(val, ':');  // HH:MM (no sscanf: it costs ~16 KB of flash)
      const int h = atoi(val), m = colon ? atoi(colon + 1) : -1;
      if (!colon || !isdigit((unsigned char)val[0]) || h > 23 || m < 0 || m > 59) return "use HH:MM, 00:00 to 23:59";
      Clock::setTime((uint8_t)h, (uint8_t)m);
    } else if (!strcmp(key, "wifi")) {  // "<ssid>\t<password>": join, sync, and save the network
      char *pass = strchr(val, '\t');
      if (pass) *pass++ = '\0';
      if (!*val || strlen(val) > 32 || (pass && strlen(pass) > 64)) return "bad network name or password";
      NetTime::startSync(val, pass ? pass : "", true);
    } else if (!strcmp(key, "sync")) {
      if (!NetTime::hasNetwork()) return "no Wi-Fi network saved";
      NetTime::startSync(nullptr, nullptr, false);
    } else if (!strcmp(key, "forget")) {
      NetTime::forget();
    } else {
      return "unknown setting";
    }
  }
  if (rf) RfSettingsStore::save();
  Ui::invalidate();  // redraw, in case the watch is showing what changed
  return nullptr;
}

// Returns true if the slots changed.
// #bt: Bluetooth mode, then the devices in range (strongest first).
// #bt scan | off | unpair: change it first. Refused over Studio Link: it would cut the link.
void sendBt(const char *arg) {
  if (arg) {
    if (gSink == Sink::Ble) {
      out("#err use the USB cable to change Bluetooth (it carries this connection)\n");
      return;
    }
    if (!strcmp(arg, "scan")) Bt::startScan();
    else if (!strcmp(arg, "off")) Bt::stop();
    else if (!strcmp(arg, "unpair")) Bt::unpairAll();
    else {
      out("#err unknown Bluetooth command\n");
      return;
    }
    Ui::invalidate();
  }
  static const char *const kModes[] = {"off", "scan", "remote", "link"};
  out("#b %s %d\n", kModes[(int)Bt::mode()], Bt::connected());
  BtDevices::sortByRssi();
  const uint32_t now = millis();
  for (int i = 0; i < BtDevices::count(); i++) {
    const BtDevice &d = BtDevices::at(i);
    if (!BtDevices::present(d, now)) continue;
    out("#v %d %d %d %lu %s\t%s\t%s\n", d.rssi, d.tracker != BtTracker::None, BtDevices::following(d, now),
        (unsigned long)((d.lastSeen - d.firstSeen) / 60000), d.addr, BtDevices::maker(d), d.name);
  }
  out("#end\n");
}

bool command(char *line) {
  char *arg = strchr(line, ' ');
  if (arg) *arg++ = '\0';

  if (gPutting) {
    gPutLastMs = millis();
    if (!strcmp(line, "#d") && arg) {
      for (const char *p = arg; p[0] && p[1]; p += 2) {
        const int hi = hexVal(p[0]), lo = hexVal(p[1]);
        if (hi < 0 || lo < 0 || gPutGot >= gPutSize) {
          gPutting = false;
          out("#err bad data\n");
          return false;
        }
        gBuf[gPutGot++] = (uint8_t)(hi << 4 | lo);
      }
      out("#k\n");
      return false;
    }
    gPutting = false;
    if (strcmp(line, "#end") != 0) {
      out("#err import interrupted\n");
      return false;
    }
    const char *why = gPutGot != gPutSize ? "size mismatch" : SlotFiles::check(gPutKind, gBuf, gPutGot);
    if (why || !SlotFiles::writeFile(gPutKind, gPutSlot, gBuf, gPutGot)) {
      out("#err %s\n", why ? why : "flash write failed");
      return false;
    }
    Serial.printf("[usb] imported %s%d\n", SlotFiles::kindName(gPutKind), gPutSlot + 1);
    out("#ok\n");
    return true;
  }

  if (!strcmp(line, "#hello")) {
    out("#mimic %u %d %s %d\n", SlotFiles::FORMAT, NUM_SLOTS, FW_VERSION, Battery::percent());
  } else if (!strcmp(line, "#ls")) {
    list();
  } else if (!strcmp(line, "#get") && arg) {
    sendFile(arg);
  } else if (!strcmp(line, "#put") && arg) {
    char *size = strchr(arg, ' ');
    if (size) *size++ = '\0';
    const long n = size ? atol(size) : 0;
    if (!SlotFiles::parseName(arg, gPutKind, gPutSlot)) {
      out("#err bad slot name\n");
    } else if (n != (long)(SlotFiles::HEADER + SlotFiles::recordSize(gPutKind))) {
      out("#err made by another firmware version\n");
    } else {
      gPutting = true;
      gPutSize = (size_t)n;
      gPutGot = 0;
      gPutLastMs = millis();
      out("#k\n");
    }
  } else if (!strcmp(line, "#del") && arg) {
    SlotKind k;
    int slot;
    if (!SlotFiles::parseName(arg, k, slot)) {
      out("#err bad slot name\n");
    } else {
      SlotFiles::remove(k, slot);
      Serial.printf("[usb] deleted %s\n", arg);
      out("#ok\n");
      return true;
    }
  } else if (!strcmp(line, "#screen")) {
    uint32_t count;
    bool off;
    const uint8_t *fb = Display::frame(count, off);
    if (off) out("#off\n");
    else if (count == gLastFrame) out("#same\n");
    else sendHex(fb, OLED_WIDTH * OLED_HEIGHT / 8);
    gLastFrame = off ? 0xFFFFFFFF : count;
  } else if (!strcmp(line, "#key") && arg && arg[0] && !arg[1] && strchr("udprt", arg[0])) {
    using Controls::Event;
    const Event e = arg[0] == 'u' ? Event::Up : arg[0] == 'd' ? Event::Down : arg[0] == 'p' ? Event::Press
                  : arg[0] == 'r' ? Event::RxButton : Event::TxButton;
    if (gKeyCount < 8) gKeys[(gKeyHead + gKeyCount++) % 8] = e;
    out("#ok\n");
  } else if (!strcmp(line, "#cfg")) {
    sendConfig();
  } else if (!strcmp(line, "#set") && arg) {
    char *val = strchr(arg, ' ');
    if (val) *val++ = '\0';
    const char *why = setConfig(arg, val ? val : (char *)"");
    if (why) out("#err %s\n", why);
    else out("#ok\n");
  } else if (!strcmp(line, "#wscan")) {
    NetTime::startScan();
    out("#ok\n");
  } else if (!strcmp(line, "#wlist")) {
    const int n = NetTime::scanCount();
    if (n == -1) out("#busy\n");
    else if (n < 0) out("#err scan failed\n");
    else {
      for (int i = 0; i < n; i++) out("#w %d %d %s\n", NetTime::scanRssi(i), NetTime::scanOpen(i), NetTime::scanSsid(i));
      out("#end\n");
    }
  } else if (!strcmp(line, "#bt")) {
    sendBt(arg);
  } else if (!strcmp(line, "#ren") && arg) {
    char *text = strchr(arg, ' ');
    if (text) *text++ = '\0';
    SlotKind k;
    int slot;
    bool printable = text && *text;
    for (const char *p = text; printable && *p; p++) printable = *p >= 32 && *p < 127;
    if (!SlotFiles::parseName(arg, k, slot) || !printable) {
      out("#err bad slot or name\n");
    } else {
      char name[SLOT_NAME_MAX + 1];
      snprintf(name, sizeof(name), "%.*s", SLOT_NAME_MAX, text);
      const char *ignored;
      char detail[32];
      if (!describe(k, slot, detail, sizeof(detail), ignored)) {
        out("#err no such slot\n");
        return false;
      }
      if (k == SlotKind::Ir) SignalStore::rename(slot, name);
      else if (k == SlotKind::Rf) RfStorage::rename(slot, name);
      else NfcStore::rename(slot, name);
      out("#ok\n");
      return true;
    }
  } else {
    out("#err unknown command\n");
  }
  return false;
}
// Feeds one byte to a source's line; runs the command when the line is complete.
bool feed(LineIn &in, int c) {
  if (c == '\r') return false;
  if (c != '\n') {
    if (in.len < sizeof(in.text) - 1) in.text[in.len++] = (char)c;
    else in.overflow = true;
    return false;
  }
  in.text[in.len] = '\0';
  bool changed = false;
  if (in.overflow) out("#err line too long\n");
  else if (in.text[0] == '#') changed = command(in.text);
  in.len = 0;
  in.overflow = false;
  return changed;
}

}  // namespace

namespace UsbLink {

bool poll() {
  bool changed = false;
  if (gPutting && millis() - gPutLastMs > PUT_TIMEOUT_MS) {
    gPutting = false;
    out("#err import timed out\n");
  }
  gSink = Sink::Usb;
  while (Serial.available() > 0) {
    const int c = Serial.read();
    if (c < 0) break;
    changed |= feed(gUsbIn, c);
  }
  gSink = Sink::Ble;
  for (int c; (c = Bt::linkRead()) >= 0;) changed |= feed(gBleIn, c);
  gSink = Sink::Usb;
  if (changed) reloadStores();
  return changed;
}

Controls::Event remoteKey() {
  if (!gKeyCount) return Controls::Event::None;
  const Controls::Event e = gKeys[gKeyHead];
  gKeyHead = (gKeyHead + 1) % 8;
  gKeyCount--;
  return e;
}

}  // namespace UsbLink
