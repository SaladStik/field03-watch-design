#include "ui.h"

#include <math.h>

#include "config.h"
#include "display.h"
#include "clock.h"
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

enum class Mode : uint8_t { Ir = 0, Rf = 1 };

enum class Screen : uint8_t {
  // List screens. Keep these first and contiguous: they index gMenus.
  MainMenu,    // IR Tools / RF Tools
  IrMenu,      // IR slots + New Recording + Back
  RfMenu,      // Scanner / Receive / Saved / Transmit / Settings / Back
  RfSaved,     // RF slots + Back
  RfTxList,    // RF slots + Test beacon + Back (selecting sends)
  RfSettings,  // frequency, modulation, rate, bandwidth, power
  RfBand,      // RF FREQUENCY: Low / Medium / High
  RfPreset,    // presets of the chosen band + Adjust
  RfRxMode,    // Packet Mode / Raw OOK Mode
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
};
constexpr int LIST_SCREENS = (int)Screen::RfRxMode + 1;

enum class EditKind : uint8_t { Freq, Mod, Rate, Bandwidth, Power };
enum class TxPhase : uint8_t { Pending, Running, Done };

constexpr int MAX_LIST_ITEMS = 8;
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
bool gDirty = true;

MenuState &menu(Screen s) { return gMenus[(int)s]; }
bool isList(Screen s) { return (int)s < LIST_SCREENS; }

bool slotUsed(Mode m, int i) { return m == Mode::Ir ? SignalStore::used(i) : RfStorage::used(i); }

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

// ---------------------------------------------------------------- list screens

int listCount(Screen s) {
  switch (s) {
    case Screen::MainMenu: return 3;
    case Screen::IrMenu: return NUM_SLOTS + 2;
    case Screen::RfMenu: return 6;
    case Screen::RfSaved: return NUM_SLOTS + 1;
    case Screen::RfTxList: return NUM_SLOTS + 2;
    case Screen::RfSettings: return 6;
    case Screen::RfBand: return RF_BAND_COUNT + 1;
    case Screen::RfPreset: return rfBandInfo(gPresetBand).presetCount + 2;
    case Screen::RfRxMode: return 3;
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
  if (mode == Mode::Ir) {
    const IrSignal *s = SignalStore::get(i);
    if (s) snprintf(out, n, "Slot %d: %.7s", i + 1, s->protocolName);
    else snprintf(out, n, "Slot %d: Empty", i + 1);
  } else {
    const RfRecording *r = RfStorage::get(i);
    if (r) snprintf(out, n, "Slot %d: %.1f %s", i + 1, r->params.freqMHz,
                    r->kind == RfKind::RawOok ? "OOK" : "PKT");
    else snprintf(out, n, "Slot %d: Empty", i + 1);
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
    default: return "";
  }
}

void listLabel(Screen s, int i, char *out, size_t n) {
  const RfSettings &cfg = RfSettingsStore::get();
  switch (s) {
    case Screen::MainMenu:
      snprintf(out, n, "%s", i == 0 ? "IR Tools" : i == 1 ? "RF Tools" : "Set Clock");
      break;
    case Screen::IrMenu:
      if (i < NUM_SLOTS) slotLabel(Mode::Ir, i, out, n);
      else snprintf(out, n, "%s", i == IDX_NEW ? "+ New Recording" : "< Back");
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
  sscanf(now, "%hhu:%hhu", &gClockEditH, &gClockEditM);
  gClockField = ClockField::Hour;
  goTo(Screen::ClockSet);
}

void startListening() {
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

// ---------------------------------------------------------------- list actions

void openSlot(Mode mode, Screen from, int slot) {
  gMode = mode;
  gListScreen = from;
  gDetailSlot = slot;
  if (slotUsed(mode, slot)) {
    Serial.printf("[ui] %s slot %d details\n", mode == Mode::Ir ? "IR" : "RF", slot + 1);
    goTo(Screen::SlotDetails);
  } else {
    Serial.printf("[ui] %s slot %d empty\n", mode == Mode::Ir ? "IR" : "RF", slot + 1);
    goTo(Screen::NoSignal);
  }
}

void listSelect(Screen s, int i) {
  switch (s) {
    case Screen::MainMenu:
      if (i == 2) {  // Set Clock
        startClockEdit();
        break;
      }
      gMode = static_cast<Mode>(i);
      Serial.printf("[ui] mode: %s\n", i == 0 ? "IR Tools" : "RF Tools");
      if (gMode == Mode::Rf && !RfRadio::ready()) RfRadio::begin();  // retry a missing CC1101
      goTo(i == 0 ? Screen::IrMenu : Screen::RfMenu);
      break;

    case Screen::IrMenu:
      gMode = Mode::Ir;
      if (i < NUM_SLOTS) openSlot(Mode::Ir, Screen::IrMenu, i);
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

    default:
      break;
  }
}

// Receive button on a list screen: start receiving in the current/highlighted mode.
void listReceiveButton(Screen s) {
  if (s == Screen::MainMenu) gMode = static_cast<Mode>(menu(s).sel);
  else if (s == Screen::IrMenu) gMode = Mode::Ir;
  else if (s == Screen::RfMenu) gMode = Mode::Rf;
  else return;
  startListening();
}

// Transmit button on a list screen: replay the highlighted recording.
void listTransmitButton(Screen s) {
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

}  // namespace

namespace Ui {

void invalidate() { gDirty = true; }

void update() {
  if (gScreen == Screen::MainMenu) {
    // Redraw every whale animation step (which also keeps the clock current).
    static uint32_t lastClockDrawMs = 0;
    if (millis() - lastClockDrawMs >= WHALE_TICK_MS) {
      lastClockDrawMs = millis();
      gDirty = true;
    }
  }

  if (gScreen == Screen::Transmitting) {
    updateTransmit();
    return;
  }

  if (gScreen == Screen::Scanning) {
    const bool changed = RfScan::update();
    if (!RfScan::state().running) {  // the radio failed mid-scan
      RfScan::stop();  // no-op on the running flag now, but restores normal packet mode
      showNotice("SCAN ERROR", "Radio error", "Check wiring/power", Screen::RfMenu);
      return;
    }
    if (changed && millis() - gLastScanDrawMs >= RF_SCAN_REDRAW_MS) {
      gLastScanDrawMs = millis();
      gDirty = true;
    }
    return;
  }

  if (gScreen != Screen::RecWaiting) return;

  if (gMode == Mode::Ir) {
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
          goTo(Screen::MainMenu);
        }
      }
      break;
    }

    case Screen::NoSignal:
      if (e == Event::Press) goTo(gListScreen);
      break;

    case Screen::Notice:
      if (e == Event::Press) goTo(gSendFrom);
      break;

    case Screen::SlotDetails:
      if (rotate) {
        toggleButton();
      } else if (e == Event::Press) {
        if (gButton == 0) requestSend(Screen::SlotDetails);  // Send
        else goTo(gListScreen);                               // Back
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
      } else if (e == Event::Press && gButton == 0) {  // Save
        if (gMode == Mode::Ir) {
          const int slot = SignalStore::save(gIrCaptured);
          Serial.printf("[ui] saved to IR slot %d (RAM only)\n", slot + 1);
          selectRow(Screen::IrMenu, slot);  // land the cursor on the new recording
          goTo(Screen::IrMenu);
        } else {
          const int slot = RfStorage::save(gRfCaptured);
          Serial.printf("[ui] saved to RF slot %d (RAM only)\n", slot + 1);
          selectRow(Screen::RfSaved, slot);
          goTo(Screen::RfSaved);
        }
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
    case Screen::RfRxMode: {
      char text[MAX_LIST_ITEMS][24];
      const char *labels[MAX_LIST_ITEMS];
      const int n = listCount(gScreen);
      for (int i = 0; i < n && i < MAX_LIST_ITEMS; i++) {
        listLabel(gScreen, i, text[i], sizeof(text[i]));
        labels[i] = text[i];
      }
      const MenuState &m = menu(gScreen);
      if (gScreen == Screen::MainMenu) {
        static const char *const kTabs[] = {"IR", "RF", "CLOCK"};  // same order as listLabel()
        char clockStr[6];
        Clock::format(clockStr, sizeof(clockStr));
        Display::drawHome(FW_TITLE, clockStr, Clock::second(), kTabs, 3, m.sel, "SELECT TOOL",
                          millis() / WHALE_TICK_MS);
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

    case Screen::NoSignal:
      snprintf(l1, sizeof(l1), "SLOT %d", gDetailSlot + 1);
      Display::drawInfo(l1, "No signal saved");
      break;

    case Screen::SlotDetails:
      strcpy(l1, "?");
      l2[0] = l3[0] = '\0';
      if (gMode == Mode::Ir) {
        const IrSignal *s = SignalStore::get(gDetailSlot);
        if (s) irLines(*s, l1, l2, l3, sizeof(l1));
        Display::drawSignal("IR SIGNAL", l1, l2, l3, "Send", "Back", gButton);
      } else {
        const RfRecording *r = RfStorage::get(gDetailSlot);
        if (r) rfLines(*r, true, l1, l2, l3, sizeof(l1));
        Display::drawSignal("RF SIGNAL", l1, l2, l3, "Send", "Back", gButton);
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
      if (gMode == Mode::Ir) {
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
      if (gMode == Mode::Ir) {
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
