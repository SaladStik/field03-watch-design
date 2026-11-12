#include "rf_radio.h"

#include <RadioLib.h>
#include <SPI.h>
#include <esp_timer.h>

#include "rf_settings.h"

namespace {

CC1101 *radio = nullptr;  // created on first begin(), so nothing touches SPI at static-init time
bool gReady = false;
volatile bool gIrq = false;  // GDO0: packet received / packet sent

void IRAM_ATTR onIrq() { gIrq = true; }

// ---- raw OOK edge capture (written by the GDO0 interrupt) ----
constexpr uint16_t kRawEdgeCap = RF_RAW_MAX_PULSES + 1;
portMUX_TYPE gRawMux = portMUX_INITIALIZER_UNLOCKED;
volatile uint32_t gEdgeT[kRawEdgeCap];
volatile uint8_t gEdgeL[kRawEdgeCap];
volatile uint16_t gEdgeN = 0;
bool gRawActive = false;

void IRAM_ATTR onRawEdge() {
  const uint32_t now = micros();
  const uint8_t lvl = digitalRead(PIN_CC_GDO0);
  portENTER_CRITICAL_ISR(&gRawMux);
  if (gEdgeN < kRawEdgeCap) {
    gEdgeT[gEdgeN] = now;
    gEdgeL[gEdgeN] = lvl;
    gEdgeN = gEdgeN + 1;
  }
  portEXIT_CRITICAL_ISR(&gRawMux);
}

bool check(int16_t st, const char *what) {
  if (st == RADIOLIB_ERR_NONE) return true;
  Serial.printf("[rf] %s failed (RadioLib error %d)\n", what, st);
  return false;
}

}  // namespace

namespace RfRadio {

void stopRawReceive();            // defined below
static bool restorePacketMode();  // defined below

RfParams defaults() { return RfSettingsStore::toParams(); }

bool ready() { return gReady; }

bool apply(const RfParams &p) {
  if (!radio) return false;
  bool ok = true;
  ok &= check(radio->setFrequency(p.freqMHz), "setFrequency");
  ok &= check(radio->setBitRate(p.bitRateKbps), "setBitRate");
  ok &= check(radio->setRxBandwidth(p.rxBwKHz), "setRxBandwidth");
  ok &= check(radio->setOutputPower(p.powerDbm), "setOutputPower");
  ok &= check(radio->setOOK(p.modulation == RfModulation::Ook), "setOOK");
  if (p.modulation != RfModulation::Ook) {
    ok &= check(radio->setFrequencyDeviation(p.devKHz), "setFrequencyDeviation");
    ok &= check(radio->setDataShaping(p.modulation == RfModulation::Gfsk ? RADIOLIB_SHAPING_0_5
                                                                          : RADIOLIB_SHAPING_NONE),
                "setDataShaping");
  }
  ok &= check(radio->setSyncWord(p.syncH, p.syncL, 0, false), "setSyncWord");
  return ok;
}

bool begin() {
  if (!radio) {
    SPI.begin(PIN_CC_SCK, PIN_CC_MISO, PIN_CC_MOSI);  // CS is toggled by RadioLib
    radio = new CC1101(new Module(PIN_CC_CSN, PIN_CC_GDO0, RADIOLIB_NC, RADIOLIB_NC, SPI));
  }

  const RfParams p = defaults();
  const int16_t st = radio->begin(p.freqMHz, p.bitRateKbps, p.devKHz, p.rxBwKHz, p.powerDbm,
                                  RF_PREAMBLE_BITS);
  if (st != RADIOLIB_ERR_NONE) {
    gReady = false;
    if (st == RADIOLIB_ERR_CHIP_NOT_FOUND) {
      Serial.println("[rf] CC1101 not found - check wiring, 3V3 power and CS/MISO pins");
    } else {
      Serial.printf("[rf] CC1101 init failed (RadioLib error %d)\n", st);
    }
    return false;
  }

  gReady = apply(p) && check(radio->variablePacketLengthMode(RF_MAX_PACKET), "packet mode") &&
           check(radio->setCrcFiltering(true), "crc");
  if (gReady) {
    Serial.printf("[rf] CC1101 ready: %.2f MHz, %s, %.1f kbps, %d dBm, sync 0x%02X%02X\n",
                  p.freqMHz, rfModulationName(p.modulation), p.bitRateKbps, p.powerDbm, p.syncH,
                  p.syncL);
  }
  return gReady;
}

void standby() {
  if (gRawActive) stopRawReceive();
  if (gReady) radio->standby();
}

bool tune(float freqMHz) {
  if (!gReady) return false;
  return check(radio->setFrequency(freqMHz), "setFrequency");
}

float rssi() { return gReady ? radio->getRSSI() : -127.0f; }

bool startRssiSampling() {
  if (!gReady) return false;
  // receiveDirectAsync() puts the chip into continuous RX with directModeEnabled set, which
  // makes getRSSI() read the live RSSI register every call instead of a latched packet value.
  return check(radio->receiveDirectAsync(), "receiveDirectAsync");
}

void stopRssiSampling() {
  if (gReady) restorePacketMode();
}

bool startReceive() {
  if (!gReady) return false;
  gIrq = false;
  radio->setPacketReceivedAction(onIrq);
  return check(radio->startReceive(), "startReceive");
}

bool packetPending() { return gIrq; }

RxResult readPacket(uint8_t *buf, uint8_t &len, float &rssiDbm, uint8_t &lqi) {
  gIrq = false;
  const size_t n = radio->getPacketLength();
  if (n == 0 || n > RF_MAX_PACKET) {
    Serial.printf("[rf] bad packet length %u, discarded\n", (unsigned)n);
    radio->startReceive();
    return RxResult::Error;
  }
  const int16_t st = radio->readData(buf, n);
  rssiDbm = radio->getRSSI();
  lqi = radio->getLQI();
  radio->startReceive();  // re-arm for the next packet

  if (st == RADIOLIB_ERR_NONE) {
    len = (uint8_t)n;
    return RxResult::Packet;
  }
  if (st == RADIOLIB_ERR_CRC_MISMATCH) return RxResult::CrcError;
  Serial.printf("[rf] readData failed (RadioLib error %d)\n", st);
  return RxResult::Error;
}

bool startTransmit(const uint8_t *data, uint8_t len) {
  if (!gReady) return false;
  gIrq = false;
  radio->setPacketSentAction(onIrq);
  return check(radio->startTransmit(data, len), "startTransmit");
}

TxState pollTransmit() {
  if (!gIrq) return TxState::Busy;
  gIrq = false;
  return check(radio->finishTransmit(), "finishTransmit") ? TxState::Done : TxState::Failed;
}

// Returns the chip to normal packet operation after a raw (direct) mode session. The caller
// re-applies its radio parameters afterwards.
static bool restorePacketMode() {
  radio->standby();
  bool ok = check(radio->packetMode(), "packetMode");
  ok &= check(radio->setPromiscuousMode(false), "promiscuous off");
  ok &= check(radio->setPreambleLength(RF_PREAMBLE_BITS), "preamble");
  ok &= check(radio->variablePacketLengthMode(RF_MAX_PACKET), "packet length mode");
  ok &= check(radio->setCrcFiltering(true), "crc");
  return ok;
}

bool startRawReceive() {
  if (!gReady) return false;
  detachInterrupt(digitalPinToInterrupt(PIN_CC_GDO0));  // drop any packet-interrupt hook
  portENTER_CRITICAL(&gRawMux);
  gEdgeN = 0;
  portEXIT_CRITICAL(&gRawMux);
  if (!check(radio->receiveDirectAsync(), "receiveDirectAsync")) return false;
  pinMode(PIN_CC_GDO0, INPUT);
  attachInterrupt(digitalPinToInterrupt(PIN_CC_GDO0), onRawEdge, CHANGE);
  gRawActive = true;
  return true;
}

bool rawPoll(uint32_t *edgeUs, uint8_t *level, uint16_t &count) {
  portENTER_CRITICAL(&gRawMux);
  const uint16_t n = gEdgeN;
  const uint32_t last = n ? gEdgeT[n - 1] : 0;
  portEXIT_CRITICAL(&gRawMux);
  if (n == 0) return false;
  if (n < kRawEdgeCap && (uint32_t)(micros() - last) < RF_RAW_IDLE_US) return false;

  portENTER_CRITICAL(&gRawMux);
  count = gEdgeN;
  for (uint16_t i = 0; i < count; i++) {
    edgeUs[i] = gEdgeT[i];
    level[i] = gEdgeL[i];
  }
  gEdgeN = 0;
  portEXIT_CRITICAL(&gRawMux);
  return true;
}

void stopRawReceive() {
  if (!gRawActive) return;
  detachInterrupt(digitalPinToInterrupt(PIN_CC_GDO0));
  gRawActive = false;
  if (gReady) restorePacketMode();
}

uint16_t rawEdgeCount() {
  portENTER_CRITICAL(&gRawMux);
  const uint16_t n = gEdgeN;
  portEXIT_CRITICAL(&gRawMux);
  return n;
}

bool rawTransmit(const uint16_t *d, uint16_t count) {
  if (!gReady || count == 0) return false;
  radio->standby();
  if (!check(radio->transmitDirectAsync(), "transmitDirectAsync")) return false;

  // From here the MCU drives the chip's data input (GDO0): high = carrier on.
  pinMode(PIN_CC_GDO0, OUTPUT);
  digitalWrite(PIN_CC_GDO0, LOW);

  const int64_t deadline = esp_timer_get_time() + (int64_t)RF_RAW_MAX_TX_MS * 1000;
  int64_t t = esp_timer_get_time();
  bool level = HIGH;
  for (uint16_t i = 0; i < count; i++) {
    digitalWrite(PIN_CC_GDO0, level);
    t += d[i];
    while (esp_timer_get_time() < t) {
    }
    level = !level;
    if (esp_timer_get_time() > deadline) {
      Serial.println("[rf] raw replay cut off at RF_RAW_MAX_TX_MS");
      break;
    }
  }
  digitalWrite(PIN_CC_GDO0, LOW);
  pinMode(PIN_CC_GDO0, INPUT);
  return restorePacketMode();
}

}  // namespace RfRadio
