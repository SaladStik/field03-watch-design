#include <Arduino.h>
#if defined(ARDUINO_ARCH_ESP32)
#include "soc/rtc_cntl_reg.h"
#include "soc/soc.h"
#endif

#include "clock.h"
#include "config.h"
#include "controls.h"
#include "display.h"
#include "mips_vm.h"
#include "net_time.h"
#include "nfc_reader.h"
#include "bt.h"
#include "battery.h"
#include "nfc_store.h"
#include "rf_storage.h"
#include "signal_store.h"
#include "slot_files.h"
#include "usb_link.h"
#include "ir_transmitter.h"
#include "rf_radio.h"
#include "rf_settings.h"
#include "ui.h"

// Main menu (IR / RF / NFC / clock), IR record+replay, CC1101 RF record+replay, PN532 NFC reads.
// Recordings are saved to flash (slot_files.h). RF codec, pulse processing and all drawing run as MIPS32
// assembly (asm/) in the on-device emulator (mips_vm.h), and so does NFC card decoding.

namespace {
bool oledOk = false;
uint32_t lastRetryMs = 0;
constexpr uint32_t OLED_RETRY_MS = 3000;
bool screenOff = false;
uint32_t lastInputMs = 0;

// The loading screen: one line per real init step below, with its actual result.
constexpr int BOOT_STEPS = 10;
int gBootStep = 0;
void bootStep(const char *name, const char *result) {
  Serial.printf("[boot] %s: %s\n", name, result);
  if (oledOk) Display::loadStep(gBootStep, BOOT_STEPS, name, result);
  gBootStep++;
}
}  // namespace

void setup() {
#if defined(ARDUINO_ARCH_ESP32)
  if (DISABLE_BROWNOUT_RESET) WRITE_PERI_REG(RTC_CNTL_BROWN_OUT_REG, 0);  // see config.h
#endif
  Serial.begin(115200);
  delay(200);
  Serial.println();
  Serial.printf("[boot] %s\n", FW_TITLE);
  if (DISABLE_BROWNOUT_RESET) Serial.println("[boot] brownout reset OFF (config.h): fix the supply, then turn it back on");

  // Display first, so the loading screen can report the rest. (Assembles the MIPS program too:
  // every pixel is drawn by it.)
  oledOk = Display::begin();
  if (!oledOk) Serial.println("[boot] OLED not found - check wiring; will keep retrying");

  bootStep("MIPS32 CORE", Mips::ready() ? "OK" : "FAIL");
  const bool files = SlotFiles::begin();  // saved IR / RF / NFC slots
  SignalStore::load();
  RfStorage::load();
  NfcStore::load();
  bootStep("SAVED SLOTS", files ? "OK" : "FAIL");
  RfSettingsStore::load();  // persisted RF settings (or defaults)
  bootStep("RF CONFIG", "OK");
  Clock::begin();           // last time set, or 00:00 - NOT RTC/NTP-synced, see clock.h
  bootStep("CLOCK", "OK");
  Controls::begin();
  bootStep("CONTROLS", "OK");
  IrTx::begin();  // TX pin idles low; harmless if no LED is connected
  bootStep("IR EMITTER", "OK");
  // Try the CC1101 once at boot. A missing module only logs: IR and the menus still work,
  // and RF mode retries the init when you use it.
  const bool radio = RfRadio::begin();
  RfRadio::standby();
  bootStep("CC1101 RADIO", radio ? "OK" : "NONE");
  bootStep("PN532 NFC", NfcReader::begin() ? "OK" : "NONE");  // same I2C bus as the OLED
  {
    char level[12] = "NONE";
    const int pct = Battery::percent();
    if (pct >= 0) snprintf(level, sizeof(level), "%d%%", pct);
    bootStep("BATTERY", level);
  }
  NetTime::begin();  // time zone; syncs in the background if a Wi-Fi network is saved
  bootStep("WI-FI TIME", NetTime::hasNetwork() ? "SYNC" : "OFF");

  if (oledOk) {
    delay(LOAD_HOLD_MS);  // let "100%" register before the splash
    Display::playBoot(FW_TITLE, BOOT_STATUS);
    Ui::invalidate();
  }
  lastInputMs = millis();  // idle time counts from the end of boot
}

void loop() {
  // Non-blocking retry so plugging the display in after boot still works.
  if (!oledOk && millis() - lastRetryMs >= OLED_RETRY_MS) {
    lastRetryMs = millis();
    oledOk = Display::begin();
    if (oledOk) Ui::invalidate();
  }

  Clock::tick();

  // Input is handled even without a display, so serial logs still show events.
  NetTime::update();  // Wi-Fi scan / time sync in progress, if any
  Bt::update();       // Bluetooth scan results, mouse jiggler
  if (UsbLink::poll()) Ui::storageChanged();  // export / import from a PC (tools/mimic_files.py)
  // Background work (IR/RF capture, the timer) keeps running with the screen off.
  const bool attention = Ui::update();

  Controls::Event e = Controls::poll();
  if (e == Controls::Event::None) e = UsbLink::remoteKey();  // buttons pressed in MIMIC Studio
  if (e != Controls::Event::None || attention || Ui::keepAwake()) lastInputMs = millis();
  if (screenOff) {
    if (e != Controls::Event::None || attention) {  // input wakes the screen and does nothing else
      Serial.println("[screen] wake");
      screenOff = false;
      Display::powerOn();
      Ui::invalidate();
    }
  } else {
    Ui::handle(e);
    if (oledOk && millis() - lastInputMs >= SCREEN_IDLE_MS) {
      Serial.println("[screen] idle: off");
      Display::powerOff();
      screenOff = true;
    }
  }
  if (oledOk && !screenOff) Ui::render();
}
