#include "controls.h"

#include "config.h"

namespace {

// ---- Quadrature decoder (state table, full-step) ----
// Invalid/bouncy transitions fall back to START, so contact bounce is rejected
// without any timing logic. One CW or CCW result per detent on a KY-040.
constexpr uint8_t R_START = 0x0;
constexpr uint8_t R_CW_FINAL = 0x1;
constexpr uint8_t R_CW_BEGIN = 0x2;
constexpr uint8_t R_CW_NEXT = 0x3;
constexpr uint8_t R_CCW_BEGIN = 0x4;
constexpr uint8_t R_CCW_FINAL = 0x5;
constexpr uint8_t R_CCW_NEXT = 0x6;
constexpr uint8_t DIR_CW = 0x10;
constexpr uint8_t DIR_CCW = 0x20;

const uint8_t kTable[7][4] = {
    /* R_START     */ {R_START, R_CW_BEGIN, R_CCW_BEGIN, R_START},
    /* R_CW_FINAL  */ {R_CW_NEXT, R_START, R_CW_FINAL, uint8_t(R_START | DIR_CW)},
    /* R_CW_BEGIN  */ {R_CW_NEXT, R_CW_BEGIN, R_START, R_START},
    /* R_CW_NEXT   */ {R_CW_NEXT, R_CW_BEGIN, R_CW_FINAL, R_START},
    /* R_CCW_BEGIN */ {R_CCW_NEXT, R_START, R_CCW_BEGIN, R_START},
    /* R_CCW_FINAL */ {R_CCW_NEXT, R_CCW_FINAL, R_START, uint8_t(R_START | DIR_CCW)},
    /* R_CCW_NEXT  */ {R_CCW_NEXT, R_CCW_FINAL, R_CCW_BEGIN, R_START},
};

portMUX_TYPE gMux = portMUX_INITIALIZER_UNLOCKED;
volatile uint8_t gState = R_START;
volatile int gSteps = 0;  // +1 per CW detent, -1 per CCW detent; drained by poll()

void IRAM_ATTR onEncoderEdge() {
  const uint8_t pins = (digitalRead(PIN_ENC_DT) << 1) | digitalRead(PIN_ENC_CLK);
  portENTER_CRITICAL_ISR(&gMux);
  gState = kTable[gState & 0x0F][pins];
  const uint8_t dir = gState & 0x30;
  if (dir == DIR_CW) gSteps++;
  else if (dir == DIR_CCW) gSteps--;
  portEXIT_CRITICAL_ISR(&gMux);
}

// ---- Button debounce (polled) ----
bool gBtnStable = HIGH;  // debounced level (HIGH = released, pull-up)
bool gBtnLast = HIGH;    // last raw reading
uint32_t gBtnChangedMs = 0;

// Returns true exactly once per debounced press.
bool pollButtonPress() {
  const bool raw = digitalRead(PIN_ENC_SW);
  const uint32_t now = millis();
  if (raw != gBtnLast) {
    gBtnLast = raw;
    gBtnChangedMs = now;
  }
  if (raw != gBtnStable && now - gBtnChangedMs >= BUTTON_DEBOUNCE_MS) {
    gBtnStable = raw;
    return raw == LOW;  // falling edge = press; release produces no event
  }
  return false;
}

int gPending = 0;  // rotation steps not yet handed out

}  // namespace

namespace Controls {

void begin() {
  pinMode(PIN_ENC_CLK, INPUT_PULLUP);
  pinMode(PIN_ENC_DT, INPUT_PULLUP);
  pinMode(PIN_ENC_SW, INPUT_PULLUP);
  gBtnStable = gBtnLast = digitalRead(PIN_ENC_SW);
  attachInterrupt(digitalPinToInterrupt(PIN_ENC_CLK), onEncoderEdge, CHANGE);
  attachInterrupt(digitalPinToInterrupt(PIN_ENC_DT), onEncoderEdge, CHANGE);
  Serial.printf("[ctrl] encoder CLK=%d DT=%d SW=%d\n", PIN_ENC_CLK, PIN_ENC_DT, PIN_ENC_SW);
}

Event poll() {
  portENTER_CRITICAL(&gMux);
  gPending += gSteps;
  gSteps = 0;
  portEXIT_CRITICAL(&gMux);

  // Cap the backlog so a fast spin can't keep scrolling after you stop.
  gPending = constrain(gPending, -4, 4);

  if (gPending != 0) {
    const bool cw = gPending > 0;
    gPending += cw ? -1 : 1;
    return (cw != ENCODER_REVERSE) ? Event::Down : Event::Up;
  }
  return pollButtonPress() ? Event::Press : Event::None;
}

}  // namespace Controls
