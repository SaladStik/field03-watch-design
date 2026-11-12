#include <Arduino.h>

#include "clock.h"
#include "config.h"
#include "controls.h"
#include "display.h"
#include "ir_transmitter.h"
#include "rf_radio.h"
#include "rf_settings.h"
#include "ui.h"

// v0.2: main menu (IR Tools / RF Tools), IR record+replay, CC1101 RF record+replay.
// Recordings live in RAM only; no flash storage or MIPS code yet.

namespace {
bool oledOk = false;
uint32_t lastRetryMs = 0;
constexpr uint32_t OLED_RETRY_MS = 3000;
}  // namespace

void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println();
  Serial.println("[boot] Flipper prototype v0.2 (IR + RF)");

  RfSettingsStore::load();  // persisted RF settings (or defaults)
  Clock::begin();           // last time set, or 00:00 - NOT RTC/NTP-synced, see clock.h
  Controls::begin();
  IrTx::begin();  // TX pin idles low; harmless if no LED is connected
  // Try the CC1101 once at boot. A missing module only logs: IR and the menus still work,
  // and RF mode retries the init when you use it.
  RfRadio::begin();
  RfRadio::standby();
  oledOk = Display::begin();
  if (oledOk) {
    Ui::invalidate();
  } else {
    Serial.println("[boot] OLED not found - check wiring; will keep retrying");
  }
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
  Ui::update();  // polls the IR receiver while recording
  Ui::handle(Controls::poll());
  if (oledOk) Ui::render();
}
