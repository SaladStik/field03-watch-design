#include <Arduino.h>

#include "config.h"
#include "controls.h"
#include "display.h"
#include "ir_transmitter.h"
#include "ui.h"

// Phase 4: encoder navigation + IR receive/decode + NEC replay. RAM storage only; no flash, RF or MIPS yet.

namespace {
bool oledOk = false;
uint32_t lastRetryMs = 0;
constexpr uint32_t OLED_RETRY_MS = 3000;
}  // namespace

void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println();
  Serial.println("[boot] IR prototype v0.1 - phase 4 (IR transmit)");

  Controls::begin();
  IrTx::begin();  // TX pin idles low; harmless if no LED is connected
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

  // Input is handled even without a display, so serial logs still show events.
  Ui::update();  // polls the IR receiver while recording
  Ui::handle(Controls::poll());
  if (oledOk) Ui::render();
}
