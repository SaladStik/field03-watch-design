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
struct Button {
  int pin;
  bool stable;       // debounced level (HIGH = released, pull-up)
  bool last;         // last raw reading
  uint32_t changedMs;
};

Button gEnc = {PIN_ENC_SW, HIGH, HIGH, 0};
Button gRx = {PIN_BTN_RX, HIGH, HIGH, 0};
Button gTx = {PIN_BTN_TX, HIGH, HIGH, 0};

void initButton(Button &b) {
  pinMode(b.pin, INPUT_PULLUP);
  b.stable = b.last = digitalRead(b.pin);
}

// Returns true exactly once per debounced press (falling edge; release gives no event).
bool pollPress(Button &b) {
  const bool raw = digitalRead(b.pin);
  const uint32_t now = millis();
  if (raw != b.last) {
    b.last = raw;
    b.changedMs = now;
  }
  if (raw != b.stable && now - b.changedMs >= BUTTON_DEBOUNCE_MS) {
    b.stable = raw;
    return raw == LOW;
  }
  return false;
}

int gPending = 0;  // rotation steps not yet handed out

}  // namespace

namespace Controls {

void begin() {
  pinMode(PIN_ENC_CLK, INPUT_PULLUP);
  pinMode(PIN_ENC_DT, INPUT_PULLUP);
  initButton(gEnc);
  initButton(gRx);
  initButton(gTx);
  attachInterrupt(digitalPinToInterrupt(PIN_ENC_CLK), onEncoderEdge, CHANGE);
  attachInterrupt(digitalPinToInterrupt(PIN_ENC_DT), onEncoderEdge, CHANGE);
  Serial.printf("[ctrl] encoder CLK=%d DT=%d SW=%d, RX button=%d, TX button=%d\n", PIN_ENC_CLK,
                PIN_ENC_DT, PIN_ENC_SW, PIN_BTN_RX, PIN_BTN_TX);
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
  // Poll all three every call so each one's debounce keeps running; report in priority order.
  const bool enc = pollPress(gEnc);
  const bool rx = pollPress(gRx);
  const bool tx = pollPress(gTx);
  if (enc) return Event::Press;
  if (rx) return Event::RxButton;
  if (tx) return Event::TxButton;
  return Event::None;
}

}  // namespace Controls
