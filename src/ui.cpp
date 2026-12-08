#include "ui.h"

#include <math.h>

#include "config.h"
#include "display.h"
#include "chrono.h"
#include "clock.h"
#include "net_time.h"
#include "nfc_reader.h"
#include "nfc_store.h"
#include "battery.h"
#include "bt.h"
#include "bt_devices.h"
#include "ir_receiver.h"
#include "ir_transmitter.h"
#include "rf_radio.h"
#include "rf_receiver.h"
#include "rf_scanner.h"
#include "rf_settings.h"
#include "rf_storage.h"
#include "rf_transmitter.h"
#include "signal_store.h"

namespace {

enum class Mode : uint8_t { Ir = 0, Rf = 1, Nfc = 2 };  // same order as the home tabs

enum class Screen : uint8_t {
  // List screens. Keep these first and contiguous: they index gMenus.
  MainMenu,    // IR / RF / NFC / hamburger tabs
  IrMenu,      // IR slots + New Recording + Back
  RfMenu,      // Scanner / Receive / Saved / Transmit / Settings / Back
  RfSaved,     // RF slots + Back
  RfTxList,    // RF slots + Test beacon + Back (selecting sends)
  RfSettings,  // frequency, modulation, rate, bandwidth, power
  RfBand,      // RF FREQUENCY: Low / Medium / High
  RfPreset,    // presets of the chosen band + Adjust
  RfRxMode,    // Packet Mode / Raw OOK Mode
  NfcMenu,     // NFC slots + Read Card + Back
  ClockMenu,   // gear: stopwatch, timer, set time, time zone, Wi-Fi, sync
  ZoneList,    // time zones
  WifiList,    // networks found by a scan + Rescan / Forget / Back
  ToolsMenu,   // hamburger: every tool
  BtMenu,      // Scanner / Trackers / Remote / Studio Link / Unpair / Back
  BtRemoteMenu,  // Media / Slides / Camera / Keyboard / Mouse jiggler / Back
  BtRemote,    // one remote's actions + Back (the encoder alone can do everything)
  BtScan,      // nearby devices, strongest first
  BtTrackers,  // item trackers nearby, flagged if following
  // Everything else.
  Editor,        // live value editor
  NoSignal,      // empty slot selected
  SlotDetails,   // saved recording; [Send] [Back]
  Transmitting,  // input ignored until the send finishes
  Notice,        // error / info message with Back
  RecWaiting,    // listening; [Cancel]
  RecDetected,   // captured something; [Save] [Retry]
  RecError,      // receive problem; [Retry] [Cancel]
  Scanning,      // frequency scanner running
  ScanStopped,   // scan paused on its peak; [Use] [Back]
  ClockSet,      // set the hour, then the minute, of the free-running clock
  StopwatchScr,  // [GO/STOP] [RESET] [BACK]
  TimerScr,      // [GO/PAUSE] [SET] [BACK]
  TimerSet,      // minutes, then seconds
  TimerAlarm,    // flashing until any input
  WifiScan,      // scanning; [Cancel]
  Keyboard,      // on-screen keyboard (Wi-Fi password, recording names)
  Syncing,       // joining Wi-Fi and getting the time; [Cancel]
  BtDevice,      // one Bluetooth device; [Find] [Back]
  BtFinder,      // hot / cold signal meter for one device
};
constexpr int LIST_SCREENS = (int)Screen::BtTrackers + 1;

enum class RemoteKind : uint8_t { Media, Slides, Camera, Keyboard, Jiggler };

// What each remote's list offers. The first row is also what TX does.
struct RemoteAction {
  const char *label;
  bool media;     // consumer control (media key) rather than a keyboard key
  uint16_t code;  // HID usage
};
const RemoteAction kMediaActions[] = {{"Play / Pause", true, Bt::MEDIA_PLAY_PAUSE}, {"Next track", true, Bt::MEDIA_NEXT},
                                      {"Previous track", true, Bt::MEDIA_PREV}, {"Volume up", true, Bt::MEDIA_VOL_UP},
                                      {"Volume down", true, Bt::MEDIA_VOL_DOWN}};
const RemoteAction kSlideActions[] = {{"Next slide", false, Bt::KEY_RIGHT}, {"Previous slide", false, Bt::KEY_LEFT},
                                      {"End the show", false, Bt::KEY_ESC}};
const RemoteAction kCameraActions[] = {{"Take photo", true, Bt::MEDIA_VOL_UP}};  // phones snap on volume up


enum class EditKind : uint8_t { Freq, Mod, Rate, Bandwidth, Power };
enum class TxPhase : uint8_t { Pending, Running, Done };

constexpr int MAX_LIST_ITEMS = 24;
static_assert(NUM_SLOTS + 2 <= MAX_LIST_ITEMS, "list buffers too small for NUM_SLOTS");

constexpr int IDX_NEW = NUM_SLOTS;  // IR menu: "+ New Recording"; RF transmit list: "Test beacon"

struct MenuState {
  int sel = 0;
  int top = 0;  // first visible row, so long lists scroll
};

Screen gScreen = Screen::MainMenu;
Mode gMode = Mode::Ir;
MenuState gMenus[LIST_SCREENS];
int gButton = 0;           // highlighted button on two-button screens (0 = left, 1 = right)
int gDetailSlot = 0;       // slot being viewed/sent; -1 = RF test beacon
Screen gListScreen = Screen::IrMenu;  // where NoSignal / SlotDetails return to
Screen gSendFrom = Screen::IrMenu;    // where Transmitting / Notice return to
Screen gRecFrom = Screen::IrMenu;     // where a cancelled recording returns to
RfBand gPresetBand = RfBand::Medium;
EditKind gEditKind = EditKind::Freq;

IrSignal gIrCaptured;      // most recent IR capture (RAM only)
NfcCard gNfcCaptured;      // most recent NFC read
RfRecording gRfCaptured;   // most recent RF capture
char gRfNoiseDetail[32] = "";  // last rejected Raw OOK attempt ("N edges, M pulses"), or empty
uint32_t gLastRawDrawMs = 0;   // paces the live activity redraw while waiting in Raw OOK mode
RfRecording gRfTxRec;      // what the RF send in progress is transmitting

const char *gNoticeTitle = "";
const char *gErrorMsg = "";
char gErrorDetail[24] = "";
TxPhase gTxPhase = TxPhase::Pending;
uint32_t gTxDoneMs = 0;
uint32_t gLastScanDrawMs = 0;
uint32_t gLastEditRotateMs = 0;
uint32_t gLastAnimDrawMs = 0;  // paces redraws of animated screens (stopwatch, alarm, syncing)
int gTimerEditMin = 5, gTimerEditSec = 0;
bool gTimerEditingMin = true;
char gWifiSsid[33] = "";       // network being joined
char gBtAddr[18] = "";         // Bluetooth device being viewed / found
Screen gBtFrom = Screen::BtScan;  // where BtDevice returns to
RemoteKind gRemote = RemoteKind::Media;
uint32_t gLastBtDrawMs = 0;
bool gDirty = true;

// ---- on-screen keyboard: 4 rows of 10 keys per page + Aa / #+ / space / delete / OK ----
// The pages together hold all 95 printable ASCII characters.
const char *const kKbPages[3] = {
    "1234567890qwertyuiopasdfghjkl;zxcvbnm,.-",
    "1234567890QWERTYUIOPASDFGHJKL:ZXCVBNM<>_",
    "1234567890!@#$%^&*()_=+[]{}\\|~`;:'\",<>/?",
};
enum : int { KB_CASE = 40, KB_SYM, KB_SPACE, KB_DEL, KB_OK, KB_KEYS };
enum class KbFor : uint8_t { WifiPass, SlotName, BtType };
struct KeyboardState {
  KbFor purpose = KbFor::SlotName;
  const char *title = "";
  char text[65] = "";
  size_t maxLen = 0;
  int sel = 0;
  int page = 0;               // 0 lower, 1 upper, 2 symbols
  Screen back = Screen::MainMenu;  // where delete-on-empty (cancel) goes
} gKb;
int gNameSlot = -1;           // SlotName: slot being renamed, or -1 = the capture being saved

MenuState &menu(Screen s) { return gMenus[(int)s]; }
bool isList(Screen s) { return (int)s < LIST_SCREENS; }

bool slotUsed(Mode m, int i) {
  return m == Mode::Ir ? SignalStore::used(i) : m == Mode::Nfc ? NfcStore::used(i) : RfStorage::used(i);
}

void goTo(Screen s) {
  gScreen = s;
  gButton = 0;
  gDirty = true;
}

void toggleButton() {
  gButton ^= 1;
  gDirty = true;
}

void setDetail(const char *msg, const char *detail) {
  gErrorMsg = msg;
  snprintf(gErrorDetail, sizeof(gErrorDetail), "%s", detail);
}

// Shows a message screen whose Back button returns to `back`.
void showNotice(const char *title, const char *msg, const char *detail, Screen back) {
  gNoticeTitle = title;
  setDetail(msg, detail);
  gSendFrom = back;
  Serial.printf("[ui] %s: %s (%s)\n", title, msg, detail);
  goTo(Screen::Notice);
}

// The current remote's actions; the jiggler has one row of its own (on / off).
int remoteActions(const RemoteAction **out) {
  switch (gRemote) {
    case RemoteKind::Media: *out = kMediaActions; return 5;
    case RemoteKind::Slides: *out = kSlideActions; return 3;
    case RemoteKind::Camera: *out = kCameraActions; return 1;
    default: *out = nullptr; return 1;
  }
}

void remoteDo(int i) {
  const RemoteAction *a;
  remoteActions(&a);
  if (!a) Bt::setJiggler(!Bt::jiggler());
  else if (a[i].media) Bt::media(a[i].code);
  else Bt::key((uint8_t)a[i].code);
  gDirty = true;
}

void leaveRemote() {
  Bt::setJiggler(false);
  goTo(Screen::BtRemoteMenu);
}

// ---------------------------------------------------------------- list screens

// Devices listed on a Bluetooth screen (indexes into BtDevices): those in range, and on the
// tracker detector only trackers. One row is kept for "< Back".
int btRows(Screen s, int *idx) {
  const uint32_t now = millis();
  int n = 0;
  for (int i = 0; i < BtDevices::count() && n < MAX_LIST_ITEMS - 1; i++) {
    const BtDevice &d = BtDevices::at(i);
    if (BtDevices::present(d, now) && (s == Screen::BtScan || d.tracker != BtTracker::None)) idx[n++] = i;
  }
  return n;
}

int listCount(Screen s) {
  switch (s) {
    case Screen::MainMenu: return 4;
    case Screen::IrMenu: return NUM_SLOTS + 2;
    case Screen::RfMenu: return 6;
    case Screen::RfSaved: return NUM_SLOTS + 1;
    case Screen::RfTxList: return NUM_SLOTS + 2;
    case Screen::RfSettings: return 6;
    case Screen::RfBand: return RF_BAND_COUNT + 1;
    case Screen::RfPreset: return rfBandInfo(gPresetBand).presetCount + 2;
    case Screen::RfRxMode: return 3;
    case Screen::NfcMenu: return NUM_SLOTS + 2;
    case Screen::ClockMenu: return 8;
    case Screen::ZoneList: return NetTime::zoneCount() + 1;
    case Screen::WifiList: return (NetTime::scanCount() > 0 ? NetTime::scanCount() : 0) + 3;
    case Screen::ToolsMenu: return 6;
    case Screen::BtMenu: return 6;
    case Screen::BtRemoteMenu: return 6;
    case Screen::BtRemote: {
      const RemoteAction *a;
      return remoteActions(&a) + 1;
    }
    case Screen::BtScan:
    case Screen::BtTrackers: {
      int idx[MAX_LIST_ITEMS];
      return btRows(s, idx) + 1;
    }
    default: return 0;
  }
}

int listRows(Screen s) { return s == Screen::MainMenu ? LIST_ROWS - 1 : LIST_ROWS; }

void ensureVisible(MenuState &m, int rows) {
  if (m.sel < m.top) m.top = m.sel;
  if (m.sel >= m.top + rows) m.top = m.sel - rows + 1;
}

void moveList(Screen s, int step) {
  MenuState &m = menu(s);
  const int n = listCount(s);
  m.sel = (m.sel + step + n) % n;  // wraps both ways
  ensureVisible(m, listRows(s));
  gDirty = true;
}

void selectRow(Screen s, int row) {
  MenuState &m = menu(s);
  m.sel = row;
  ensureVisible(m, listRows(s));
}

void slotLabel(Mode mode, int i, char *out, size_t n) {
  const char *name = nullptr;
  if (mode == Mode::Ir) {
    if (const IrSignal *s = SignalStore::get(i)) name = s->name;
  } else if (mode == Mode::Nfc) {
    if (const NfcCard *c = NfcStore::get(i)) name = c->name;
  } else {
    if (const RfRecording *r = RfStorage::get(i)) name = r->name;
  }
  if (name) snprintf(out, n, "%d %s", i + 1, name);
  else snprintf(out, n, "%d (empty)", i + 1);
}

// Suggested name for a new recording: protocol + command, or band + kind.
void defaultName(Mode mode, char *out, size_t n) {
  if (mode == Mode::Ir) {
    if (gIrCaptured.rawOnly) snprintf(out, n, "RAW %u", gIrCaptured.rawLen);
    else snprintf(out, n, "%.6s %02X", gIrCaptured.protocolName, gIrCaptured.command);
  } else if (mode == Mode::Nfc) {
    const uint8_t *u = gNfcCaptured.uid + gNfcCaptured.uidLen - 2;  // last two UID bytes
    snprintf(out, n, "%.7s %02X%02X", NfcCardInfo::typeShort(gNfcCaptured.type), u[0], u[1]);
  } else {
    snprintf(out, n, "%s %.2f", gRfCaptured.kind == RfKind::RawOok ? "OOK" : "PKT", gRfCaptured.params.freqMHz);
  }
}

const char *listTitle(Screen s) {
  static char presetTitle[24];
  switch (s) {
    case Screen::MainMenu: return FW_TITLE;
    case Screen::IrMenu: return "IR TOOLS";
    case Screen::RfMenu: return "RF TOOLS";
    case Screen::RfSaved: return "SAVED SIGNALS";
    case Screen::RfTxList: return "TRANSMIT";
    case Screen::RfSettings: return "RF SETTINGS";
    case Screen::RfBand: return "RF FREQUENCY";
    case Screen::RfPreset:
      snprintf(presetTitle, sizeof(presetTitle), "PRESETS: %s", rfBandInfo(gPresetBand).name);
      return presetTitle;
    case Screen::RfRxMode: return "RECEIVE MODE";
    case Screen::NfcMenu: return "NFC TOOLS";
    case Screen::ClockMenu: return "CLOCK";
    case Screen::ZoneList: return "TIME ZONE";
    case Screen::WifiList: return "WI-FI NETWORKS";
    case Screen::ToolsMenu: return "ALL TOOLS";
    case Screen::BtMenu: return "BLUETOOTH";
    case Screen::BtRemoteMenu: return Bt::connected() ? "REMOTE: PAIRED" : "REMOTE: NOT PAIRED";
    case Screen::BtRemote: {
      static const char *const kTitles[] = {"MEDIA", "SLIDES", "CAMERA", "", "JIGGLER"};
      static char t[24];
      snprintf(t, sizeof(t), "%s: %s", kTitles[(int)gRemote], Bt::connected() ? "PAIRED" : "NOT PAIRED");
      return t;
    }
    case Screen::BtScan:
    case Screen::BtTrackers: {
      static char t[24];
      int idx[MAX_LIST_ITEMS];
      snprintf(t, sizeof(t), "%s (%d)", s == Screen::BtScan ? "NEARBY" : "TRACKERS", btRows(s, idx));
      return t;
    }
    default: return "";
  }
}

void listLabel(Screen s, int i, char *out, size_t n) {
  const RfSettings &cfg = RfSettingsStore::get();
  switch (s) {
    case Screen::MainMenu:
      snprintf(out, n, "%s", i == 0 ? "IR Tools" : i == 1 ? "RF Tools" : i == 2 ? "NFC Tools" : "All Tools");
      break;
    case Screen::ToolsMenu: {
      static const char *const kItems[] = {"IR Tools", "RF Tools", "NFC Tools", "Bluetooth", "Clock & Wi-Fi", "< Back"};
      snprintf(out, n, "%s", kItems[i]);
      break;
    }
    case Screen::BtMenu:
      if (i == 3) {
        snprintf(out, n, "Studio Link: %s", Bt::mode() != Bt::Mode::Link ? "Off" : Bt::connected() ? "Live" : "On");
      } else {
        static const char *const kItems[] = {"Scanner", "Tracker Detector", "Remote & Keyboard", "", "Unpair All", "< Back"};
        snprintf(out, n, "%s", kItems[i]);
      }
      break;
    case Screen::BtRemoteMenu: {
      static const char *const kItems[] = {"Media Controls", "Slide Clicker", "Camera Shutter",
                                           "Type on Device", "Mouse Jiggler", "< Back"};
      snprintf(out, n, "%s", kItems[i]);
      break;
    }
    case Screen::BtRemote: {
      const RemoteAction *a;
      const int count = remoteActions(&a);
      if (i >= count) snprintf(out, n, "< Back");
      else if (!a) snprintf(out, n, "Jiggler: %s", Bt::jiggler() ? "On" : "Off");
      else snprintf(out, n, "%s", a[i].label);
      break;
    }
    case Screen::BtScan:
    case Screen::BtTrackers: {
      int idx[MAX_LIST_ITEMS];
      const int rows = btRows(s, idx);
      if (i >= rows) {
        snprintf(out, n, "< Back");
      } else if (s == Screen::BtScan) {
        const BtDevice &d = BtDevices::at(idx[i]);
        snprintf(out, n, "%-13.13s%4d", BtDevices::label(d), d.rssi);
      } else {
        const BtDevice &d = BtDevices::at(idx[i]);
        const uint32_t now = millis();
        snprintf(out, n, "%c%-8.8s%4d %2lum", BtDevices::following(d, now) ? '!' : ' ', BtDevices::maker(d),
                 d.rssi, (unsigned long)((d.lastSeen - d.firstSeen) / 60000));
      }
      break;
    }
    case Screen::IrMenu:
      if (i < NUM_SLOTS) slotLabel(Mode::Ir, i, out, n);
      else snprintf(out, n, "%s", i == IDX_NEW ? "+ New Recording" : "< Back");
      break;
    case Screen::NfcMenu:
      if (i < NUM_SLOTS) slotLabel(Mode::Nfc, i, out, n);
      else snprintf(out, n, "%s", i == IDX_NEW ? "+ Read Card" : "< Back");
      break;
    case Screen::RfMenu: {
      static const char *const kItems[] = {"Frequency Scanner", "Receive / Record", "Saved Signals",
                                           "Transmit",           "RF Settings",      "< Back"};
      snprintf(out, n, "%s", kItems[i]);
      break;
    }
    case Screen::RfSaved:
      if (i < NUM_SLOTS) slotLabel(Mode::Rf, i, out, n);
      else snprintf(out, n, "< Back");
      break;
    case Screen::RfTxList:
      if (i < NUM_SLOTS) slotLabel(Mode::Rf, i, out, n);
      else snprintf(out, n, "%s", i == IDX_NEW ? "Test beacon" : "< Back");
      break;
    case Screen::RfSettings:
      switch (i) {
        case 0: snprintf(out, n, "Freq: %.2f MHz", cfg.freqMHz); break;
        case 1: snprintf(out, n, "Mod: %s", rfModulationName(cfg.modulation)); break;
        case 2: snprintf(out, n, "Rate: %.1f kbps", cfg.bitRateKbps); break;
        case 3: snprintf(out, n, "RX BW: %.0f kHz", cfg.rxBwKHz); break;
        case 4: snprintf(out, n, "TX pwr: %d dBm", cfg.powerDbm); break;
        default: snprintf(out, n, "< Back"); break;
      }
      break;
    case Screen::RfBand:
      if (i < RF_BAND_COUNT) {
        const RfBandInfo &b = rfBandInfo((RfBand)i);
        snprintf(out, n, "%-6s %s MHz", b.name, b.rangeText);
      } else {
        snprintf(out, n, "< Back");
      }
      break;
    case Screen::RfPreset: {
      const RfBandInfo &b = rfBandInfo(gPresetBand);
      if (i < b.presetCount) snprintf(out, n, "%.2f MHz", b.presets[i]);
      else snprintf(out, n, "%s", i == b.presetCount ? "Adjust frequency" : "< Back");
      break;
    }
    case Screen::RfRxMode:
      snprintf(out, n, "%s", i == 0 ? "Packet Mode" : i == 1 ? "Raw OOK Mode" : "< Back");
      break;
    case Screen::ClockMenu:
      switch (i) {
        case 0: snprintf(out, n, "Stopwatch%s", Stopwatch::running() ? " *" : ""); break;
        case 1: snprintf(out, n, "Timer%s", Countdown::running() ? " *" : ""); break;
        case 2: snprintf(out, n, "Set Time%s", Clock::synced() ? " (synced)" : ""); break;
        case 3: snprintf(out, n, "TZ: %s", NetTime::zoneAt(NetTime::zone()).name); break;
        case 4: snprintf(out, n, "Wi-Fi: %.12s", NetTime::hasNetwork() ? NetTime::savedSsid() : "not set"); break;
        case 5: snprintf(out, n, "Sync Now"); break;
        case 6: snprintf(out, n, "Format: %s", Clock::hour12() ? "12h" : "24h"); break;
        default: snprintf(out, n, "< Back"); break;
      }
      break;
    case Screen::ZoneList:
      if (i < NetTime::zoneCount()) snprintf(out, n, "%s", NetTime::zoneAt(i).name);
      else snprintf(out, n, "< Back");
      break;
    case Screen::WifiList: {
      const int nets = NetTime::scanCount() > 0 ? NetTime::scanCount() : 0;
      if (i < nets) snprintf(out, n, "%c%-12.12s%4d", NetTime::scanOpen(i) ? ' ' : '*', NetTime::scanSsid(i),
                             NetTime::scanRssi(i));
      else snprintf(out, n, "%s", i == nets ? "Rescan" : i == nets + 1 ? "Forget saved" : "< Back");
      break;
    }
    default:
      out[0] = '\0';
  }
}

// ---------------------------------------------------------------- recording / scanning

// ---------------------------------------------------------------- clock setting

enum class ClockField : uint8_t { Hour, Minute };
ClockField gClockField = ClockField::Hour;
uint8_t gClockEditH = 0, gClockEditM = 0;

void startClockEdit() {
  char now[6];
  Clock::format(now, sizeof(now));
  gClockEditH = (now[0] - '0') * 10 + (now[1] - '0');  // "HH:MM" (no sscanf: it costs ~16 KB)
  gClockEditM = (now[3] - '0') * 10 + (now[4] - '0');
  gClockField = ClockField::Hour;
  goTo(Screen::ClockSet);
}

void startListening() {
  if (gMode == Mode::Nfc) {
    gRecFrom = Screen::NfcMenu;
    const char *err = "";
    if (NfcReader::start(err)) {
      goTo(Screen::RecWaiting);
    } else {
      setDetail(err, "Check wiring/power");
      goTo(Screen::RecError);
    }
    return;
  }
  if (gMode == Mode::Ir) {
    gRecFrom = Screen::IrMenu;
    IrRx::start();
    goTo(Screen::RecWaiting);
    return;
  }
  gRecFrom = Screen::RfMenu;
  gRfNoiseDetail[0] = '\0';  // clear any rejection left over from a previous attempt
  const char *err = "";
  if (RfRx::start(RfSettingsStore::get().rxMode, err)) {
    goTo(Screen::RecWaiting);
  } else {
    setDetail(err, "Check wiring/power");
    Serial.printf("[ui] RF receive unavailable: %s\n", err);
    goTo(Screen::RecError);
  }
}

void stopListening() {
  if (gMode == Mode::Ir) IrRx::stop();
  else if (gMode == Mode::Nfc) NfcReader::stop();
  else RfRx::stop();
}

void leaveRecording() {
  stopListening();
  goTo(gRecFrom);
}

void startScan() {
  const char *err = "";
  if (RfScan::start(RfSettingsStore::get().band, err)) {
    gLastScanDrawMs = 0;
    goTo(Screen::Scanning);
  } else {
    showNotice("SCAN ERROR", err, "Check wiring/power", Screen::RfMenu);
  }
}

// ---------------------------------------------------------------- sending

// Validates and switches to the Transmitting screen. The frame itself goes out from update()
// on a later loop, after the screen has been drawn. gDetailSlot picks the source (-1 = beacon).
void requestSend(Screen from) {
  gSendFrom = from;
  if (gMode == Mode::Nfc) {
    showNotice("CANNOT SEND", "NFC cards are read only", "", from);
    return;
  }

  if (gMode == Mode::Ir) {
    const IrSignal *s = SignalStore::get(gDetailSlot);
    const char *reason = "No valid signal";
    if (!s) {
      showNotice("CANNOT SEND", reason, "Slot is empty", from);
      return;
    }
    if (!IrTx::canReplay(*s, reason)) {
      showNotice("CANNOT SEND", reason, s->protocolName, from);
      return;
    }
  } else {
    if (gDetailSlot >= 0) {
      const RfRecording *r = RfStorage::get(gDetailSlot);
      if (!r) {
        showNotice("CANNOT SEND", "No valid signal", "Slot is empty", from);
        return;
      }
      gRfTxRec = *r;
    } else {
      RfTx::buildTestBeacon(gRfTxRec);
    }
    // Refuse early, with a clear message, if this frequency/power is not enabled for TX.
    int8_t power = gRfTxRec.params.powerDbm;
    if (power > RF_TX_POWER_MAX_DBM) power = RF_TX_POWER_MAX_DBM;
    const char *reason = "";
    if (!RfSettingsStore::txAllowed(gRfTxRec.params.freqMHz, power, reason)) {
      char detail[24];
      snprintf(detail, sizeof(detail), "%.2f MHz", gRfTxRec.params.freqMHz);
      showNotice("TX BLOCKED", reason, detail, from);
      return;
    }
    if (!RfRadio::ready() && !RfRadio::begin()) {
      showNotice("CANNOT SEND", "CC1101 not found", "Check wiring/power", from);
      return;
    }
  }
  gTxPhase = TxPhase::Pending;
  goTo(Screen::Transmitting);
}

void finishSend() {
  gTxPhase = TxPhase::Done;
  gTxDoneMs = millis();
}

void updateTransmit() {
  if (gTxPhase == TxPhase::Done) {
    if (millis() - gTxDoneMs >= TX_SCREEN_MIN_MS) goTo(gSendFrom);
    return;
  }

  if (gMode == Mode::Ir) {
    const IrSignal *s = SignalStore::get(gDetailSlot);
    const bool ok = s && IrTx::send(*s);  // blocks ~70-110 ms for one frame
    if (ok) finishSend();
    else showNotice("CANNOT SEND", "Send failed", s ? s->protocolName : "?", gSendFrom);
    return;
  }

  // RF: start, then poll until the radio reports it finished. (A raw OOK replay runs to
  // completion inside start(); it is short and capped by RF_RAW_MAX_TX_MS.)
  if (gTxPhase == TxPhase::Pending) {
    const char *err = "";
    if (!RfTx::start(gRfTxRec, err)) {
      showNotice("CANNOT SEND", err, "RF send failed", gSendFrom);
      return;
    }
    gTxPhase = TxPhase::Running;
    return;
  }
  switch (RfTx::poll()) {
    case RfTx::State::Done: finishSend(); break;
    case RfTx::State::Failed:
      showNotice("CANNOT SEND", "Radio error", "RF send failed", gSendFrom);
      break;
    case RfTx::State::Busy: break;
  }
}

// ---------------------------------------------------------------- editors

int indexOf(const float *list, int n, float v) {
  int best = 0;
  for (int i = 1; i < n; i++) {
    if (fabsf(list[i] - v) < fabsf(list[best] - v)) best = i;
  }
  return best;
}

void openEditor(EditKind k) {
  gEditKind = k;
  goTo(Screen::Editor);
}

void editAdjust(int step) {
  RfSettings &s = RfSettingsStore::get();
  switch (gEditKind) {
    case EditKind::Freq: {
      // Fast spinning takes bigger steps: 0.01 / 0.1 / 0.5 MHz.
      const uint32_t now = millis();
      const uint32_t dt = now - gLastEditRotateMs;
      gLastEditRotateMs = now;
      const float mult = dt < 35 ? 50.0f : dt < 90 ? 10.0f : 1.0f;
      RfSettingsStore::setFrequency(s.freqMHz + step * 0.01f * mult);
      break;
    }
    case EditKind::Mod:
      s.modulation = (s.modulation == RfModulation::Ook) ? RfModulation::Fsk2 : RfModulation::Ook;
      break;
    case EditKind::Rate: {
      int i = indexOf(kRfBitRates, kRfBitRateCount, s.bitRateKbps) + step;
      i = constrain(i, 0, kRfBitRateCount - 1);
      s.bitRateKbps = kRfBitRates[i];
      break;
    }
    case EditKind::Bandwidth: {
      int i = indexOf(kRfRxBandwidths, kRfRxBandwidthCount, s.rxBwKHz) + step;
      i = constrain(i, 0, kRfRxBandwidthCount - 1);
      s.rxBwKHz = kRfRxBandwidths[i];
      break;
    }
    case EditKind::Power: {
      int cur = 0;
      for (int i = 0; i < rfPowerCount(); i++) {
        if (kRfPowers[i] == s.powerDbm) cur = i;
      }
      cur = constrain(cur + step, 0, rfPowerCount() - 1);
      s.powerDbm = kRfPowers[cur];
      break;
    }
  }
  gDirty = true;
}

void editorText(char *title, char *value, char *info, size_t n) {
  const RfSettings &s = RfSettingsStore::get();
  switch (gEditKind) {
    case EditKind::Freq: {
      const RfBandInfo &b = rfBandInfo(s.band);
      snprintf(title, n, "FREQUENCY");
      snprintf(value, n, "%.2f", s.freqMHz);
      snprintf(info, n, "MHz  %s %s", b.name, b.rangeText);
      break;
    }
    case EditKind::Mod:
      snprintf(title, n, "MODULATION");
      snprintf(value, n, "%s", rfModulationName(s.modulation));
      snprintf(info, n, "Rotate: OOK / 2-FSK");
      break;
    case EditKind::Rate:
      snprintf(title, n, "DATA RATE");
      snprintf(value, n, "%.1f", s.bitRateKbps);
      snprintf(info, n, "kbps");
      break;
    case EditKind::Bandwidth:
      snprintf(title, n, "RX BANDWIDTH");
      snprintf(value, n, "%.0f", s.rxBwKHz);
      snprintf(info, n, "kHz");
      break;
    case EditKind::Power:
      snprintf(title, n, "TX POWER");
      snprintf(value, n, "%d", s.powerDbm);
      snprintf(info, n, "dBm  (limit %d)", RF_TX_POWER_MAX_DBM);
      break;
  }
}

// ---------------------------------------------------------------- keyboard

void openKeyboard(KbFor purpose, const char *title, const char *initial, size_t maxLen, Screen back) {
  gKb.purpose = purpose;
  gKb.title = title;
  snprintf(gKb.text, sizeof(gKb.text), "%s", initial);
  gKb.maxLen = maxLen < sizeof(gKb.text) - 1 ? maxLen : sizeof(gKb.text) - 1;
  gKb.page = 0;
  gKb.sel = initial[0] ? KB_OK : 10;  // a suggestion: one press accepts it; otherwise start on 'q'
  gKb.back = back;
  goTo(Screen::Keyboard);
}

void saveCapture(const char *name);
void startSyncScreen(const char *ssid, const char *pass, bool save);

void keyboardDone() {
  if (gKb.purpose == KbFor::BtType) {
    if (!Bt::connected()) {
      showNotice("NOT PAIRED", "Pair \"MIMIC MK1\"", "in its Bluetooth menu", Screen::BtRemoteMenu);
      return;
    }
    Bt::type(gKb.text[0] ? gKb.text : "\n");  // OK on an empty line presses Enter
    gKb.text[0] = '\0';                       // stay on the keyboard for the next line
    gDirty = true;
    return;
  }
  if (gKb.purpose == KbFor::WifiPass) {
    startSyncScreen(gWifiSsid, gKb.text, true);
  } else if (gNameSlot < 0) {
    saveCapture(gKb.text);
  } else {
    char name[SLOT_NAME_MAX + 1];
    snprintf(name, sizeof(name), "%.*s", SLOT_NAME_MAX, gKb.text[0] ? gKb.text : "Unnamed");
    if (gMode == Mode::Ir) SignalStore::rename(gNameSlot, name);
    else if (gMode == Mode::Nfc) NfcStore::rename(gNameSlot, name);
    else RfStorage::rename(gNameSlot, name);
    Serial.printf("[ui] slot %d renamed \"%s\"\n", gNameSlot + 1, name);
    goTo(Screen::SlotDetails);
  }
}

// Saves the current capture under `name` (the suggestion if empty) and shows it in its list.
void saveCapture(const char *name) {
  char def[SLOT_NAME_MAX + 1];
  defaultName(gMode, def, sizeof(def));
  if (!name[0]) name = def;
  if (gMode == Mode::Ir) {
    snprintf(gIrCaptured.name, sizeof(gIrCaptured.name), "%.*s", SLOT_NAME_MAX, name);
    const int slot = SignalStore::save(gIrCaptured);
    Serial.printf("[ui] saved \"%s\" to IR slot %d\n", name, slot + 1);
    selectRow(Screen::IrMenu, slot);  // land the cursor on the new recording
    goTo(Screen::IrMenu);
  } else if (gMode == Mode::Nfc) {
    snprintf(gNfcCaptured.name, sizeof(gNfcCaptured.name), "%.*s", SLOT_NAME_MAX, name);
    const int slot = NfcStore::save(gNfcCaptured);
    Serial.printf("[ui] saved \"%s\" to NFC slot %d\n", name, slot + 1);
    selectRow(Screen::NfcMenu, slot);
    goTo(Screen::NfcMenu);
  } else {
    snprintf(gRfCaptured.name, sizeof(gRfCaptured.name), "%.*s", SLOT_NAME_MAX, name);
    const int slot = RfStorage::save(gRfCaptured);
    Serial.printf("[ui] saved \"%s\" to RF slot %d\n", name, slot + 1);
    selectRow(Screen::RfSaved, slot);
    goTo(Screen::RfSaved);
  }
}

// ---------------------------------------------------------------- clock menu

void startWifiScan() {
  NetTime::startScan();
  goTo(Screen::WifiScan);
}

void startSyncScreen(const char *ssid, const char *pass, bool save) {
  NetTime::startSync(ssid, pass, save);
  goTo(Screen::Syncing);
}

// "MM:SS" (or "H:MM" past an hour) and the smaller suffix after it.
void chronoText(uint32_t ms, bool hundredths, char *big, char *small, size_t n) {
  const uint32_t s = ms / 1000;
  if (s >= 3600) {
    snprintf(big, n, "%lu:%02lu", (unsigned long)(s / 3600), (unsigned long)(s / 60 % 60));
    snprintf(small, n, ":%02lu", (unsigned long)(s % 60));
  } else {
    snprintf(big, n, "%02lu:%02lu", (unsigned long)(s / 60), (unsigned long)(s % 60));
    if (hundredths) snprintf(small, n, ".%02lu", (unsigned long)(ms / 10 % 100));
    else small[0] = '\0';
  }
}

// The timer went off: show the alarm whatever is on screen (stopping a capture or scan).
void timerAlarm() {
  Serial.println("[timer] done");
  if (gScreen == Screen::RecWaiting) stopListening();
  if (gScreen == Screen::Scanning) RfScan::stop();
  goTo(Screen::TimerAlarm);
}

// ---------------------------------------------------------------- list actions

const char *const kModeNames[] = {"IR", "RF", "NFC"};

void openSlot(Mode mode, Screen from, int slot) {
  gMode = mode;
  gListScreen = from;
  gDetailSlot = slot;
  if (slotUsed(mode, slot)) {
    Serial.printf("[ui] %s slot %d details\n", kModeNames[(int)mode], slot + 1);
    goTo(Screen::SlotDetails);
  } else {
    Serial.printf("[ui] %s slot %d empty\n", kModeNames[(int)mode], slot + 1);
    goTo(Screen::NoSignal);
  }
}

void listSelect(Screen s, int i) {
  switch (s) {
    case Screen::ToolsMenu:
      if (i < 3) listSelect(Screen::MainMenu, i);
      else if (i == 3) goTo(Screen::BtMenu);
      else if (i == 4) goTo(Screen::ClockMenu);
      else goTo(Screen::MainMenu);
      break;

    case Screen::BtMenu:
      switch (i) {
        case 0:
        case 1:
          if (Bt::mode() != Bt::Mode::Scan) Bt::startScan();
          menu(i == 0 ? Screen::BtScan : Screen::BtTrackers) = MenuState();
          goTo(i == 0 ? Screen::BtScan : Screen::BtTrackers);
          break;
        case 2:
          if (Bt::mode() != Bt::Mode::Remote) Bt::startRemote();
          goTo(Screen::BtRemoteMenu);
          break;
        case 3:
          if (Bt::mode() == Bt::Mode::Link) Bt::stop();
          else Bt::startLink();
          gDirty = true;
          break;
        case 4:
          Bt::unpairAll();
          showNotice("BLUETOOTH", "Pairings forgotten", "Pair again to use", Screen::BtMenu);
          break;
        default:
          if (Bt::mode() == Bt::Mode::Scan || Bt::mode() == Bt::Mode::Remote) Bt::stop();  // the link stays
          goTo(Screen::ToolsMenu);
          break;
      }
      break;

    case Screen::BtScan:
    case Screen::BtTrackers: {
      int idx[MAX_LIST_ITEMS];
      const int rows = btRows(s, idx);
      if (i < rows) {
        snprintf(gBtAddr, sizeof(gBtAddr), "%s", BtDevices::at(idx[i]).addr);
        gBtFrom = s;
        goTo(Screen::BtDevice);
      } else {
        Bt::stop();
        goTo(Screen::BtMenu);
      }
      break;
    }

    case Screen::BtRemote: {
      const RemoteAction *a;
      if (i >= remoteActions(&a)) leaveRemote();
      else if (!Bt::connected() && a) showNotice("NOT PAIRED", "Pair \"MIMIC MK1\"", "in its Bluetooth menu", Screen::BtRemote);
      else remoteDo(i);
      break;
    }

    case Screen::BtRemoteMenu:
      if (i == 5) {
        Bt::stop();
        goTo(Screen::BtMenu);
      } else if (i == (int)RemoteKind::Keyboard) {
        gRemote = RemoteKind::Keyboard;
        openKeyboard(KbFor::BtType, "TYPE (OK SENDS)", "", 64, Screen::BtRemoteMenu);
      } else {
        gRemote = (RemoteKind)i;
        menu(Screen::BtRemote) = MenuState();
        goTo(Screen::BtRemote);
      }
      break;

    case Screen::MainMenu:
      if (i == 3) {  // the hamburger: every tool
        goTo(Screen::ToolsMenu);
        break;
      }
      gMode = static_cast<Mode>(i);
      Serial.printf("[ui] mode: %s Tools\n", kModeNames[i]);
      if (gMode == Mode::Rf && !RfRadio::ready()) RfRadio::begin();  // retry a missing CC1101
      goTo(i == 0 ? Screen::IrMenu : i == 1 ? Screen::RfMenu : Screen::NfcMenu);
      break;

    case Screen::IrMenu:
      gMode = Mode::Ir;
      if (i < NUM_SLOTS) openSlot(Mode::Ir, Screen::IrMenu, i);
      else if (i == IDX_NEW) startListening();
      else goTo(Screen::MainMenu);
      break;

    case Screen::NfcMenu:
      gMode = Mode::Nfc;
      if (i < NUM_SLOTS) openSlot(Mode::Nfc, Screen::NfcMenu, i);
      else if (i == IDX_NEW) startListening();
      else goTo(Screen::MainMenu);
      break;

    case Screen::RfMenu:
      gMode = Mode::Rf;
      switch (i) {
        case 0: startScan(); break;
        case 1: goTo(Screen::RfRxMode); break;
        case 2: goTo(Screen::RfSaved); break;
        case 3: goTo(Screen::RfTxList); break;
        case 4: goTo(Screen::RfSettings); break;
        default: goTo(Screen::MainMenu); break;
      }
      break;

    case Screen::RfSaved:
      gMode = Mode::Rf;
      if (i < NUM_SLOTS) openSlot(Mode::Rf, Screen::RfSaved, i);
      else goTo(Screen::RfMenu);
      break;

    case Screen::RfTxList:
      gMode = Mode::Rf;
      if (i < NUM_SLOTS) {
        if (RfStorage::used(i)) {
          gDetailSlot = i;
          requestSend(Screen::RfTxList);
        } else {
          showNotice("CANNOT SEND", "No signal saved", "Slot is empty", Screen::RfTxList);
        }
      } else if (i == IDX_NEW) {
        Serial.println("[ui] sending RF test beacon");
        gDetailSlot = -1;
        requestSend(Screen::RfTxList);
      } else {
        goTo(Screen::RfMenu);
      }
      break;

    case Screen::RfSettings:
      switch (i) {
        case 0:
          selectRow(Screen::RfBand, (int)RfSettingsStore::get().band);
          goTo(Screen::RfBand);
          break;
        case 1: openEditor(EditKind::Mod); break;
        case 2: openEditor(EditKind::Rate); break;
        case 3: openEditor(EditKind::Bandwidth); break;
        case 4: openEditor(EditKind::Power); break;
        default: goTo(Screen::RfMenu); break;
      }
      break;

    case Screen::RfBand:
      if (i < RF_BAND_COUNT) {
        RfSettingsStore::setBand((RfBand)i);
        RfSettingsStore::save();
        gPresetBand = (RfBand)i;
        menu(Screen::RfPreset) = MenuState();
        goTo(Screen::RfPreset);
      } else {
        goTo(Screen::RfSettings);
      }
      break;

    case Screen::RfPreset: {
      const RfBandInfo &b = rfBandInfo(gPresetBand);
      if (i < b.presetCount) {
        RfSettingsStore::setFrequency(b.presets[i]);
        RfSettingsStore::save();
        goTo(Screen::RfSettings);
      } else if (i == b.presetCount) {
        openEditor(EditKind::Freq);
      } else {
        goTo(Screen::RfBand);
      }
      break;
    }

    case Screen::RfRxMode:
      if (i < 2) {
        RfSettingsStore::get().rxMode = (i == 0) ? RfRxMode::Packet : RfRxMode::RawOok;
        RfSettingsStore::save();
        gMode = Mode::Rf;
        startListening();
      } else {
        goTo(Screen::RfMenu);
      }
      break;

    case Screen::ClockMenu:
      switch (i) {
        case 0: goTo(Screen::StopwatchScr); break;
        case 1: goTo(Screen::TimerScr); break;
        case 2: startClockEdit(); break;
        case 3:
          selectRow(Screen::ZoneList, NetTime::zone());
          goTo(Screen::ZoneList);
          break;
        case 4: startWifiScan(); break;
        case 5:
          if (NetTime::hasNetwork()) startSyncScreen(nullptr, nullptr, false);
          else showNotice("NO WI-FI", "Set up Wi-Fi first", "Clock > Wi-Fi", Screen::ClockMenu);
          break;
        case 6:
          Clock::setHour12(!Clock::hour12());
          gDirty = true;
          break;
        default: goTo(Screen::ToolsMenu); break;
      }
      break;

    case Screen::ZoneList:
      if (i < NetTime::zoneCount()) NetTime::setZone(i);
      goTo(Screen::ClockMenu);
      break;

    case Screen::WifiList: {
      const int nets = NetTime::scanCount() > 0 ? NetTime::scanCount() : 0;
      if (i < nets) {
        snprintf(gWifiSsid, sizeof(gWifiSsid), "%s", NetTime::scanSsid(i));
        if (NetTime::scanOpen(i)) {
          startSyncScreen(gWifiSsid, "", true);
        } else {
          static char title[22];
          snprintf(title, sizeof(title), "%.12s PASSWORD", gWifiSsid);
          openKeyboard(KbFor::WifiPass, title, "", 63, Screen::WifiList);
        }
      } else if (i == nets) {
        startWifiScan();
      } else if (i == nets + 1) {
        if (NetTime::hasNetwork()) {
          NetTime::forget();
          showNotice("WI-FI", "Saved network removed", "", Screen::ClockMenu);
        } else {
          showNotice("WI-FI", "No network saved", "", Screen::WifiList);
        }
      } else {
        goTo(Screen::ClockMenu);
      }
      break;
    }

    default:
      break;
  }
}

// Receive button on a list screen: start receiving in the current/highlighted mode.
void listReceiveButton(Screen s) {
  if (s == Screen::BtRemote) {  // shortcut: back
    leaveRemote();
    return;
  }
  if (s == Screen::MainMenu) {
    if (menu(s).sel > 2) return;  // the hamburger has nothing to receive
    gMode = static_cast<Mode>(menu(s).sel);
  } else if (s == Screen::IrMenu) gMode = Mode::Ir;
  else if (s == Screen::NfcMenu) gMode = Mode::Nfc;
  else if (s == Screen::RfMenu) gMode = Mode::Rf;
  else return;
  startListening();
}

// Transmit button on a list screen: replay the highlighted recording.
void listTransmitButton(Screen s) {
  if (s == Screen::BtRemote) {  // shortcut: the remote's main action
    if (Bt::connected()) remoteDo(0);
    return;
  }
  const int sel = menu(s).sel;
  if (s == Screen::RfMenu) {  // no recording highlighted here: open the transmit list instead
    goTo(Screen::RfTxList);
    return;
  }
  if (s != Screen::IrMenu && s != Screen::RfSaved && s != Screen::RfTxList) return;

  const Mode mode = (s == Screen::IrMenu) ? Mode::Ir : Mode::Rf;
  gMode = mode;
  if (sel < NUM_SLOTS) {
    if (!slotUsed(mode, sel)) {
      showNotice("CANNOT SEND", "No signal saved", "Slot is empty", s);
      return;
    }
    gDetailSlot = sel;
    requestSend(s);
  } else if (s == Screen::RfTxList && sel == IDX_NEW) {
    gDetailSlot = -1;
    requestSend(s);
  } else if (s == Screen::IrMenu && sel == IDX_NEW) {
    showNotice("CANNOT SEND", "Pick a saved slot", "to transmit", s);
  }
}

// ---------------------------------------------------------------- screen text

void irLines(const IrSignal &s, char *l1, char *l2, char *l3, size_t n) {
  snprintf(l1, n, "Protocol: %s", s.protocolName);
  if (s.rawOnly) {
    snprintf(l2, n, "Pulses: %u", s.rawLen);
    snprintf(l3, n, "Replay: raw timing");
  } else {
    snprintf(l2, n, "Address: 0x%02X", s.address);
    snprintf(l3, n, "Command: 0x%02X", s.command);
  }
}

// Three lines for an RF recording (packet or raw pulses). `saved` adds the recording number.
void rfLines(const RfRecording &r, bool saved, char *l1, char *l2, char *l3, size_t n) {
  snprintf(l1, n, "%.2f MHz %s", r.params.freqMHz, rfModulationName(r.params.modulation));
  if (r.kind == RfKind::RawOok) snprintf(l2, n, "Pulses: %u  raw", r.pulseCount);
  else snprintf(l2, n, "Len: %u B  %s", r.len, r.framed ? "framed" : "raw");
  if (saved) snprintf(l3, n, "Rec #%lu  %d dBm", (unsigned long)r.seq, r.rssiDbm);
  else snprintf(l3, n, "RSSI: %d dBm", r.rssiDbm);
}

void nfcLines(const NfcCard &c, char *l1, char *l2, char *l3, size_t n) {
  snprintf(l1, n, "%s", NfcCardInfo::typeName(c.type));
  if (!NfcCardInfo::uidText(c, l2, n)) snprintf(l2, n, "UID: %u bytes", c.uidLen);
  snprintf(l3, n, "%.*s", (int)n - 1, c.ndef[0] ? c.ndef : "No NDEF record");
}

}  // namespace

namespace Ui {

void invalidate() { gDirty = true; }

bool update() {
  if (Countdown::expired()) {
    timerAlarm();
    return true;
  }
  // Animated screens redraw on a timer.
  uint32_t every = 0;
  if (gScreen == Screen::StopwatchScr && Stopwatch::running()) every = CHRONO_REDRAW_MS;
  if (gScreen == Screen::TimerScr && Countdown::running()) every = 100;
  if (gScreen == Screen::TimerAlarm) every = 250;
  if (gScreen == Screen::Syncing || gScreen == Screen::WifiScan || gScreen == Screen::Keyboard) every = 300;
  if (every && millis() - gLastAnimDrawMs >= every) {
    gLastAnimDrawMs = millis();
    gDirty = true;
  }
  if (gScreen == Screen::WifiScan) {
    const int n = NetTime::scanCount();
    if (n >= 0) {
      menu(Screen::WifiList) = MenuState();
      goTo(Screen::WifiList);
    } else if (n == -2) {
      showNotice("WI-FI ERROR", "Scan failed", "Try again", Screen::ClockMenu);
    }
    return false;
  }
  if (gScreen == Screen::Syncing) {
    if (NetTime::state() == NetTime::State::Done) {
      showNotice("TIME SYNCED", NetTime::message(), NetTime::zoneAt(NetTime::zone()).name, Screen::ClockMenu);
    } else if (NetTime::state() == NetTime::State::Failed) {
      showNotice("SYNC FAILED", NetTime::message(), "Check Wi-Fi/password", Screen::ClockMenu);
    }
    return false;
  }

  if (gScreen == Screen::BtScan || gScreen == Screen::BtTrackers) {
    if (millis() - gLastBtDrawMs >= 1000) {  // re-sort once a second, keeping the highlight on its device
      gLastBtDrawMs = millis();
      MenuState &m = menu(gScreen);
      int idx[MAX_LIST_ITEMS];
      int n = btRows(gScreen, idx);
      const bool onBack = m.sel >= n;
      char addr[18] = "";
      if (!onBack) snprintf(addr, sizeof(addr), "%s", BtDevices::at(idx[m.sel]).addr);
      BtDevices::sortByRssi();
      n = btRows(gScreen, idx);
      m.sel = n;  // "< Back" unless the device is still listed
      if (!onBack)
        for (int i = 0; i < n; i++)
          if (!strcmp(BtDevices::at(idx[i]).addr, addr)) m.sel = i;
      ensureVisible(m, listRows(gScreen));
      gDirty = true;
    }
    return false;
  }
  if (gScreen == Screen::BtFinder || gScreen == Screen::BtDevice || gScreen == Screen::BtRemote ||
      gScreen == Screen::BtMenu || gScreen == Screen::BtRemoteMenu) {
    if (millis() - gLastBtDrawMs >= 250) {  // live signal, pairing state
      gLastBtDrawMs = millis();
      gDirty = true;
    }
    return false;
  }

  if (gScreen == Screen::MainMenu) {
    // Redraw every whale animation step, and the instant the second changes so the colon and
    // seconds bar flip right on the second.
    static uint32_t lastClockDrawMs = 0;
    static int lastSecond = -1;
    if (millis() - lastClockDrawMs >= WHALE_TICK_MS || Clock::second() != lastSecond) {
      lastSecond = Clock::second();
      lastClockDrawMs = millis();
      gDirty = true;
    }
  }

  if (gScreen == Screen::Transmitting) {
    updateTransmit();
    return false;
  }

  if (gScreen == Screen::Scanning) {
    const bool changed = RfScan::update();
    if (!RfScan::state().running) {  // the radio failed mid-scan
      RfScan::stop();  // no-op on the running flag now, but restores normal packet mode
      showNotice("SCAN ERROR", "Radio error", "Check wiring/power", Screen::RfMenu);
      return false;
    }
    if (changed && millis() - gLastScanDrawMs >= RF_SCAN_REDRAW_MS) {
      gLastScanDrawMs = millis();
      gDirty = true;
    }
    return false;
  }

  if (gScreen != Screen::RecWaiting) return false;

  if (gMode == Mode::Nfc) {
    const char *err = "";
    switch (NfcReader::poll(gNfcCaptured, err)) {
      case NfcReader::Status::Card: goTo(Screen::RecDetected); break;
      case NfcReader::Status::Error:
        setDetail(err, "Try again or cancel");
        goTo(Screen::RecError);
        break;
      case NfcReader::Status::None: break;
    }
  } else if (gMode == Mode::Ir) {
    const char *err = "";
    switch (IrRx::poll(gIrCaptured, err)) {
      case IrRx::Status::Signal:
        IrRx::stop();  // one frame per recording: later repeats can't make a second one
        goTo(Screen::RecDetected);
        break;
      case IrRx::Status::Error:
        IrRx::stop();
        setDetail(err, "Try again or cancel");
        goTo(Screen::RecError);
        break;
      case IrRx::Status::None:
        break;
    }
  } else {
    const char *err = "";
    switch (RfRx::poll(gRfCaptured, err)) {
      case RfRx::Status::Packet:
        RfRx::stop();
        goTo(Screen::RecDetected);
        break;
      case RfRx::Status::Noise:
        // Not an error: a capture attempt arrived but didn't look like a real signal in
        // this mode/band. Show the detail and keep listening - the user can tell at a
        // glance that the radio is reacting, without a bogus recording being saved.
        snprintf(gRfNoiseDetail, sizeof(gRfNoiseDetail), "%s", err);
        gDirty = true;
        break;
      case RfRx::Status::Error:
        RfRx::stop();
        setDetail(err, "Check wiring/power");
        goTo(Screen::RecError);
        break;
      case RfRx::Status::None:
        break;
    }
    // Live activity counter: redraw periodically even with no event, so the edge count
    // visibly ticks up while something is arriving (same spirit as the scanner's RSSI bar).
    if (RfSettingsStore::get().rxMode == RfRxMode::RawOok &&
        millis() - gLastRawDrawMs >= RF_RAW_REDRAW_MS) {
      gLastRawDrawMs = millis();
      gDirty = true;
    }
  }
  return false;
}

void storageChanged() {
  if (gScreen == Screen::SlotDetails || gScreen == Screen::NoSignal) goTo(gListScreen);
  gDirty = true;
}

bool keepAwake() {
  return gScreen == Screen::TimerAlarm || gScreen == Screen::Syncing || gScreen == Screen::BtFinder;
}

void handle(Controls::Event e) {
  using Controls::Event;
  if (e == Event::None) return;
  const bool rotate = (e == Event::Up || e == Event::Down);
  const int step = (e == Event::Down) ? 1 : -1;

  if (isList(gScreen)) {
    if (rotate) moveList(gScreen, step);
    else if (e == Event::Press) listSelect(gScreen, menu(gScreen).sel);
    else if (e == Event::RxButton) listReceiveButton(gScreen);
    else if (e == Event::TxButton) listTransmitButton(gScreen);
    return;
  }

  switch (gScreen) {
    case Screen::Editor:
      if (rotate) {
        editAdjust(step);
      } else if (e == Event::Press) {
        RfSettingsStore::save();  // keep the change across restarts
        goTo(Screen::RfSettings);
      }
      break;

    case Screen::ClockSet: {
      uint8_t &val = (gClockField == ClockField::Hour) ? gClockEditH : gClockEditM;
      const uint8_t wrap = (gClockField == ClockField::Hour) ? 24 : 60;
      if (rotate) {
        val = (val + step + wrap) % wrap;
        gDirty = true;
      } else if (e == Event::Press) {
        if (gClockField == ClockField::Hour) {
          gClockField = ClockField::Minute;
          gDirty = true;
        } else {
          Clock::setTime(gClockEditH, gClockEditM);
          goTo(Screen::ClockMenu);
        }
      }
      break;
    }

    case Screen::StopwatchScr:
    case Screen::TimerScr:
      if (rotate) {
        gButton = (gButton + step + 3) % 3;
        gDirty = true;
      } else if (e == Event::Press) {
        const bool sw = gScreen == Screen::StopwatchScr;
        if (gButton == 2) {
          goTo(Screen::ClockMenu);
        } else if (sw) {
          if (gButton == 0) Stopwatch::startStop();
          else Stopwatch::reset();
          gDirty = true;
        } else if (gButton == 0) {
          Countdown::startPause();
          gDirty = true;
        } else {  // SET
          gTimerEditMin = Countdown::duration() / 60000;
          gTimerEditSec = Countdown::duration() / 1000 % 60;
          gTimerEditingMin = true;
          goTo(Screen::TimerSet);
        }
      }
      break;

    case Screen::TimerSet: {
      int &val = gTimerEditingMin ? gTimerEditMin : gTimerEditSec;
      const int wrap = gTimerEditingMin ? 100 : 60;
      if (rotate) {
        val = (val + step + wrap) % wrap;
        gDirty = true;
      } else if (e == Event::Press) {
        if (gTimerEditingMin) {
          gTimerEditingMin = false;
          gDirty = true;
        } else {
          Countdown::set((uint32_t)(gTimerEditMin * 60 + gTimerEditSec) * 1000);
          goTo(Screen::TimerScr);
        }
      }
      break;
    }

    case Screen::TimerAlarm:
      goTo(Screen::TimerScr);  // any input dismisses it
      break;

    case Screen::WifiScan:
      if (e == Event::Press) goTo(Screen::ClockMenu);
      break;

    case Screen::Keyboard: {
      if (rotate) {
        // Fast spinning takes bigger steps across the 45 keys.
        const uint32_t now = millis();
        const int mult = now - gLastEditRotateMs < 40 ? 3 : 1;
        gLastEditRotateMs = now;
        gKb.sel = ((gKb.sel + step * mult) % KB_KEYS + KB_KEYS) % KB_KEYS;
        gDirty = true;
        break;
      }
      const size_t len = strlen(gKb.text);
      int key = gKb.sel;
      if (e == Event::RxButton) key = KB_DEL;      // shortcuts: Receive deletes, Transmit is OK
      else if (e == Event::TxButton) key = KB_OK;
      else if (e != Event::Press) break;
      if (key < 40 || key == KB_SPACE) {
        if (len < gKb.maxLen) {
          gKb.text[len] = key == KB_SPACE ? ' ' : kKbPages[gKb.page][key];
          gKb.text[len + 1] = '\0';
        }
      } else if (key == KB_CASE) {
        gKb.page = gKb.page == 1 ? 0 : 1;
      } else if (key == KB_SYM) {
        gKb.page = gKb.page == 2 ? 0 : 2;
      } else if (key == KB_DEL) {
        if (len == 0) {  // delete on an empty field cancels
          goTo(gKb.back);
          break;
        }
        gKb.text[len - 1] = '\0';
      } else {
        keyboardDone();
        break;
      }
      gDirty = true;
      break;
    }

    case Screen::Syncing:
      if (e == Event::Press) {
        NetTime::cancel();
        goTo(Screen::ClockMenu);
      }
      break;

    case Screen::BtDevice:
      if (rotate) toggleButton();
      else if (e == Event::Press && gButton == 0) goTo(Screen::BtFinder);
      else if (e == Event::Press || e == Event::RxButton) goTo(gBtFrom);
      break;

    case Screen::BtFinder:
      if (e == Event::Press || e == Event::RxButton) goTo(Screen::BtDevice);
      break;

    case Screen::NoSignal:
      if (e == Event::Press) goTo(gListScreen);
      break;

    case Screen::Notice:
      if (e == Event::Press) goTo(gSendFrom);
      break;

    case Screen::SlotDetails:
      if (gMode == Mode::Nfc) {  // [Rename] [Back]: a read card can't be sent
        if (rotate) {
          toggleButton();
        } else if (e == Event::Press && gButton == 0) {
          gNameSlot = gDetailSlot;
          openKeyboard(KbFor::SlotName, "RENAME", NfcStore::get(gDetailSlot)->name, SLOT_NAME_MAX,
                       Screen::SlotDetails);
        } else if (e == Event::Press) {
          goTo(gListScreen);
        }
        break;
      }
      if (rotate) {
        gButton = (gButton + step + 3) % 3;
        gDirty = true;
      } else if (e == Event::Press) {
        if (gButton == 0) {
          requestSend(Screen::SlotDetails);  // Send
        } else if (gButton == 1) {           // Rename
          const char *name = gMode == Mode::Ir ? SignalStore::get(gDetailSlot)->name
                                               : RfStorage::get(gDetailSlot)->name;
          gNameSlot = gDetailSlot;
          openKeyboard(KbFor::SlotName, "RENAME", name, SLOT_NAME_MAX, Screen::SlotDetails);
        } else {
          goTo(gListScreen);  // Back
        }
      } else if (e == Event::TxButton) {
        requestSend(Screen::SlotDetails);
      }
      break;

    case Screen::Transmitting:
      break;  // ignore everything until the frame is out: a held button can't re-send

    case Screen::RecWaiting:  // only item: Cancel
      if (e == Event::Press) {
        Serial.println("[ui] recording cancelled");
        leaveRecording();
      }
      break;

    case Screen::RecDetected:
      if (rotate) {
        toggleButton();
      } else if (e == Event::Press && gButton == 0) {  // Save: name it first
        char def[SLOT_NAME_MAX + 1];
        defaultName(gMode, def, sizeof(def));
        gNameSlot = -1;
        openKeyboard(KbFor::SlotName, "NAME RECORDING", def, SLOT_NAME_MAX, Screen::RecDetected);
      } else if ((e == Event::Press && gButton == 1) || e == Event::RxButton) {  // Retry
        Serial.println("[ui] retry");
        startListening();
      }
      break;

    case Screen::RecError:
      if (rotate) {
        toggleButton();
      } else if ((e == Event::Press && gButton == 0) || e == Event::RxButton) {  // Retry
        Serial.println("[ui] retry");
        startListening();
      } else if (e == Event::Press) {  // Cancel
        Serial.println("[ui] recording cancelled");
        leaveRecording();
      }
      break;

    case Screen::Scanning:
      if (e == Event::Press) {  // stop and offer the strongest frequency found
        RfScan::stop();
        goTo(Screen::ScanStopped);
      } else if (e == Event::RxButton) {  // restart, clearing the peak
        RfScan::stop();
        startScan();
      }
      break;

    case Screen::ScanStopped:
      if (rotate) {
        toggleButton();
      } else if (e == Event::RxButton) {
        startScan();
      } else if (e == Event::Press) {
        const RfScan::State &st = RfScan::state();
        if (gButton == 0 && st.peakValid) {  // Use: adopt the peak as the working frequency
          RfSettingsStore::setFrequency(st.peakFreqMHz);
          RfSettingsStore::save();
          Serial.printf("[ui] frequency set to %.2f MHz from scan peak\n",
                        RfSettingsStore::get().freqMHz);
        }
        goTo(Screen::RfMenu);
      }
      break;

    default:
      break;
  }
}

void render() {
  if (!gDirty) return;
  gDirty = false;

  char l1[26], l2[26], l3[26];
  switch (gScreen) {
    case Screen::MainMenu:
    case Screen::IrMenu:
    case Screen::RfMenu:
    case Screen::RfSaved:
    case Screen::RfTxList:
    case Screen::RfSettings:
    case Screen::RfBand:
    case Screen::RfPreset:
    case Screen::RfRxMode:
    case Screen::NfcMenu:
    case Screen::ClockMenu:
    case Screen::ZoneList:
    case Screen::WifiList:
    case Screen::ToolsMenu:
    case Screen::BtMenu:
    case Screen::BtRemoteMenu:
    case Screen::BtRemote:
    case Screen::BtScan:
    case Screen::BtTrackers: {
      char text[MAX_LIST_ITEMS][24];
      const char *labels[MAX_LIST_ITEMS];
      const int n = listCount(gScreen);
      for (int i = 0; i < n && i < MAX_LIST_ITEMS; i++) {
        listLabel(gScreen, i, text[i], sizeof(text[i]));
        labels[i] = text[i];
      }
      const MenuState &m = menu(gScreen);
      if (gScreen == Screen::MainMenu) {
        static const char *const kTabs[] = {"IR", "RF", "NFC", Display::ICON_MENU};  // same order as listLabel()
        char clockStr[6];
        const char ampm = Clock::formatDisplay(clockStr, sizeof(clockStr));
        Display::drawHome(FW_TITLE, clockStr, Clock::second(), kTabs, 4, m.sel, "SELECT TOOL",
                          millis() / WHALE_TICK_MS, Battery::percent(), Bt::mode() != Bt::Mode::Off, ampm);
      } else {
        Display::drawList(listTitle(gScreen), labels, n, m.sel, m.top, nullptr);
      }
      break;
    }

    case Screen::Editor: {
      char title[24], value[24], info[26];
      editorText(title, value, info, sizeof(title));
      Display::drawEditor(title, value, info, "Done");
      break;
    }

    case Screen::ClockSet: {
      const bool editingHour = gClockField == ClockField::Hour;
      char value[6];
      snprintf(value, sizeof(value), "%02u", editingHour ? gClockEditH : gClockEditM);
      Display::drawEditor("SET CLOCK", value, editingHour ? "Hour (0-23)" : "Minute (0-59)",
                          editingHour ? "Next" : "Done");
      break;
    }

    case Screen::StopwatchScr: {
      const uint32_t ms = Stopwatch::elapsedMs();
      char big[12], small[8];
      chronoText(ms, true, big, small, sizeof(small));
      const char *tabs[] = {Stopwatch::running() ? "STOP" : "GO", "RESET", "BACK"};
      Display::drawChrono("STOPWATCH", big, small, ms % 60000, 60000, tabs, 3, gButton,
                          Stopwatch::running() ? "RUNNING" : ms ? "PAUSED" : "READY", false);
      break;
    }

    case Screen::TimerScr:
    case Screen::TimerAlarm: {
      const bool alarm = gScreen == Screen::TimerAlarm;
      const uint32_t left = Countdown::remainingMs();
      char big[12], small[8];
      chronoText(left + 999, false, big, small, sizeof(small));  // round up: 00:01 until done
      const char *tabs[] = {Countdown::running() ? "PAUSE" : "GO", "SET", "BACK"};
      const char *hint = alarm ? "TIME IS UP" : Countdown::running() ? "COUNTING DOWN"
                         : left == Countdown::duration() ? "READY" : left ? "PAUSED" : "DONE";
      Display::drawChrono("TIMER", big, small, left, Countdown::duration(), tabs, 3, alarm ? -1 : gButton,
                          hint, alarm && (millis() / 250) % 2);
      break;
    }

    case Screen::TimerSet: {
      char value[6];
      snprintf(value, sizeof(value), "%02d", gTimerEditingMin ? gTimerEditMin : gTimerEditSec);
      Display::drawEditor("SET TIMER", value, gTimerEditingMin ? "Minutes (0-99)" : "Seconds (0-59)",
                          gTimerEditingMin ? "Next" : "Done");
      break;
    }

    case Screen::WifiScan:
      Display::drawReceiverWaiting("WI-FI", (millis() / 300) % 2 ? "Scanning..." : "Scanning", "for networks");
      break;

    case Screen::Keyboard: {
      static const char *const kSpecial[3][5] = {
          {"Aa", "#+", "spc", "\x1B", "OK"},  // lower case
          {"aA", "#+", "spc", "\x1B", "OK"},  // upper case
          {"Aa", "ab", "spc", "\x1B", "OK"},  // symbols
      };
      Display::drawKeyboard(gKb.title, gKb.text, kKbPages[gKb.page], kSpecial[gKb.page], gKb.sel,
                            (millis() / 300) % 2);
      break;
    }

    case Screen::Syncing:
      Display::drawReceiverWaiting("SYNCING TIME", NetTime::message(),
                                   (millis() / 300) % 4 == 0 ? "" : (millis() / 300) % 4 == 1 ? "."
                                   : (millis() / 300) % 4 == 2 ? ". ." : ". . .");
      break;

    case Screen::BtDevice:
    case Screen::BtFinder: {
      const int i = BtDevices::find(gBtAddr);
      const uint32_t now = millis();
      if (i < 0) {
        Display::drawInfo("BLUETOOTH", "Device gone");
        break;
      }
      const BtDevice &d = BtDevices::at(i);
      const bool here = BtDevices::present(d, now);
      if (gScreen == Screen::BtDevice) {
        const char *maker = BtDevices::maker(d);
        snprintf(l1, sizeof(l1), "%s%s", maker[0] ? maker : "Unknown maker",
                 BtDevices::following(d, now) ? "  FOLLOWING?" : "");
        snprintf(l2, sizeof(l2), "%s", d.addr);
        if (here) snprintf(l3, sizeof(l3), "%d dBm, near %lu min", d.rssi, (unsigned long)((now - d.firstSeen) / 60000));
        else snprintf(l3, sizeof(l3), "Out of range");
        Display::drawSignal(BtDevices::label(d), l1, l2, l3, "Find", "Back", gButton);
      } else {
        // Closeness 0-99 from the smoothed signal (-100 dBm far .. -30 dBm touching). The
        // chrono fonts are upper case / digits only, hence the upper-cased name.
        char title[24], big[8];
        snprintf(title, sizeof(title), "%.16s", BtDevices::label(d));
        for (char *c = title; *c; c++) *c = toupper((unsigned char)*c);
        const int strength = here ? constrain(d.rssiSmooth + 100, 0, 70) : 0;
        snprintf(big, sizeof(big), "%02d", strength * 99 / 70);
        const char *hint = !here ? "SIGNAL LOST" : d.rssiSmooth > -50 ? "RIGHT HERE" : d.rssiSmooth > -65 ? "VERY CLOSE"
                           : d.rssiSmooth > -78 ? "GETTING WARMER" : "FAR AWAY";
        static const char *const kTabs[] = {"BACK"};
        Display::drawChrono(title, big, "", strength, 70, kTabs, 1, 0, hint, false);
      }
      break;
    }

    case Screen::NoSignal:
      snprintf(l1, sizeof(l1), "SLOT %d", gDetailSlot + 1);
      Display::drawInfo(l1, gMode == Mode::Nfc ? "No card saved" : "No signal saved");
      break;

    case Screen::SlotDetails:
      strcpy(l1, "?");
      l2[0] = l3[0] = '\0';
      if (gMode == Mode::Nfc) {
        const NfcCard *c = NfcStore::get(gDetailSlot);
        if (c) nfcLines(*c, l1, l2, l3, sizeof(l1));
        Display::drawSignal(c ? c->name : "NFC CARD", l1, l2, l3, "Rename", "Back", gButton);
      } else if (gMode == Mode::Ir) {
        const IrSignal *s = SignalStore::get(gDetailSlot);
        if (s) irLines(*s, l1, l2, l3, sizeof(l1));
        Display::drawSignal(s ? s->name : "IR SIGNAL", l1, l2, l3, "Send", "Rename", gButton, "Back");
      } else {
        const RfRecording *r = RfStorage::get(gDetailSlot);
        if (r) rfLines(*r, true, l1, l2, l3, sizeof(l1));
        Display::drawSignal(r ? r->name : "RF SIGNAL", l1, l2, l3, "Send", "Rename", gButton, "Back");
      }
      break;

    case Screen::Transmitting:
      Display::drawTransmitting(gMode == Mode::Ir ? "Sending IR signal"
                                                  : (gRfTxRec.kind == RfKind::RawOok
                                                         ? "Sending RF pulses"
                                                         : "Sending RF packet"));
      break;

    case Screen::Notice:
      Display::drawInfo(gNoticeTitle, gErrorMsg, gErrorDetail);
      break;

    case Screen::RecWaiting:
      if (gMode == Mode::Nfc) {
        Display::drawReceiverWaiting("NFC READER", "Waiting for card...", "Hold card to reader");
      } else if (gMode == Mode::Ir) {
        Display::drawReceiverWaiting("IR RECEIVER", "Waiting for signal...", "Point remote here");
      } else if (RfSettingsStore::get().rxMode == RfRxMode::RawOok) {
        snprintf(l1, sizeof(l1), "Raw OOK  %.2f MHz", RfSettingsStore::get().freqMHz);
        snprintf(l2, sizeof(l2), "Activity: %u edges", RfRadio::rawEdgeCount());
        if (gRfNoiseDetail[0]) snprintf(l3, sizeof(l3), "Rejected: %s", gRfNoiseDetail);
        else snprintf(l3, sizeof(l3), "Waiting for pulses");
        Display::drawRawWaiting(l1, l2, l3);
      } else {
        snprintf(l1, sizeof(l1), "Packet  %.2f MHz", RfSettingsStore::get().freqMHz);
        Display::drawReceiverWaiting("RF RECEIVER", l1, "Waiting for packet");
      }
      break;

    case Screen::RecDetected:
      if (gMode == Mode::Nfc) {
        nfcLines(gNfcCaptured, l1, l2, l3, sizeof(l1));
        Display::drawSignal("CARD READ", l1, l2, l3, "Save", "Retry", gButton);
      } else if (gMode == Mode::Ir) {
        irLines(gIrCaptured, l1, l2, l3, sizeof(l1));
        Display::drawSignal("SIGNAL DETECTED", l1, l2, l3, "Save", "Retry", gButton);
      } else {
        rfLines(gRfCaptured, false, l1, l2, l3, sizeof(l1));
        Display::drawSignal(gRfCaptured.kind == RfKind::RawOok ? "RF PULSES" : "RF PACKET", l1, l2,
                            l3, "Save", "Retry", gButton);
      }
      break;

    case Screen::RecError:
      Display::drawReceiverError(gErrorMsg, gErrorDetail, gButton);
      break;

    case Screen::Scanning: {
      const RfScan::State &st = RfScan::state();
      char title[24];
      snprintf(title, sizeof(title), "SCAN: %s", rfBandInfo(st.band).name);
      Display::drawScanner(title, st.freqMHz, st.rssiDbm, st.progress, st.peakValid,
                           st.peakFreqMHz, st.peakRssiDbm, RfScan::activityDetected());
      break;
    }

    case Screen::ScanStopped: {
      const RfScan::State &st = RfScan::state();
      snprintf(l1, sizeof(l1), "Peak: %.2f MHz", st.peakFreqMHz);
      snprintf(l2, sizeof(l2), "RSSI: %.0f dBm", st.peakRssiDbm);
      snprintf(l3, sizeof(l3), "%s", "RSSI only, no decode");
      Display::drawSignal("SCAN STOPPED", st.peakValid ? l1 : "No reading", l2, l3, "Use", "Back",
                          gButton);
      break;
    }
  }
}

}  // namespace Ui
