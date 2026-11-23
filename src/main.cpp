#include <Arduino.h>

#include "clock.h"
#include "config.h"
#include "controls.h"
#include "display.h"
#include "mips_vm.h"
#include "net_time.h"
#include "ir_transmitter.h"
#include "rf_radio.h"
#include "rf_settings.h"
#include "ui.h"

// v0.2: main menu (IR Tools / RF Tools), IR record+replay, CC1101 RF record+replay.
// Recordings live in RAM only. RF codec, pulse processing and all drawing run as MIPS32
// assembly (asm/) in the on-device emulator (mips_vm.h).

namespace {
bool oledOk = false;
uint32_t lastRetryMs = 0;
constexpr uint32_t OLED_RETRY_MS = 3000;
bool screenOff = false;
uint32_t lastInputMs = 0;

// The loading screen: one line per real init step below, with its actual result.
constexpr int BOOT_STEPS = 7;
int gBootStep = 0;
void bootStep(const char *name, const char *result) {
  Serial.printf("[boot] %s: %s\n", name, result);
  if (oledOk) Display::loadStep(gBootStep, BOOT_STEPS, name, result);
  gBootStep++;
}
}  // namespace

void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println();
  Serial.printf("[boot] %s\n", FW_TITLE);

  // Display first, so the loading screen can report the rest. (Assembles the MIPS program too:
  // every pixel is drawn by it.)
  oledOk = Display::begin();
  if (!oledOk) Serial.println("[boot] OLED not found - check wiring; will keep retrying");

  bootStep("MIPS32 CORE", Mips::ready() ? "OK" : "FAIL");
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
  // Background work (IR/RF capture, the timer) keeps running with the screen off.
  const bool attention = Ui::update();

  const Controls::Event e = Controls::poll();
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
