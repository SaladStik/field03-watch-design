#pragma once
#include "rf_types.h"

// CC1101 hardware driver (RadioLib). The only module that talks to the chip.
// Everything above it (receiver, transmitter, codec, storage) uses plain data types.
namespace RfRadio {

// Radio parameters for the current (persistent) RF settings.
RfParams defaults();

// Brings up SPI and the chip. Safe to call repeatedly: it is how a missing module is
// retried. Returns false (and logs why) if the CC1101 is absent or misconfigured.
bool begin();
bool ready();

// Applies frequency, bit rate, deviation, bandwidth, power, modulation and sync word.
bool apply(const RfParams &p);

// Parks the radio in idle (standby).
void standby();

// Retunes the carrier only (leaves the chip idle: call startReceive() afterwards to listen).
bool tune(float freqMHz);

// Current RSSI in dBm. Only meaningful while the radio is actively listening: in normal
// packet mode (startReceive()) the RSSI register is a snapshot latched at the last fully
// received packet, so it reads stale/frozen if nothing has been decoded. Use
// startRssiSampling() instead when you need a live reading with nothing decoded (e.g. the
// frequency scanner).
float rssi();

// Puts the chip into continuous receive so rssi() returns a live reading every call, with
// no packet decoding and no interrupt attached. Call stopRssiSampling() afterwards to return
// to normal packet mode.
bool startRssiSampling();
void stopRssiSampling();

// ---- Receive (interrupt flagged; poll packetPending() from loop) ----
bool startReceive();
bool packetPending();

enum class RxResult : uint8_t { Packet, CrcError, Error };
// Reads the pending packet and re-arms receive. `buf` must hold RF_MAX_PACKET bytes.
RxResult readPacket(uint8_t *buf, uint8_t &len, float &rssiDbm, uint8_t &lqi);

// ---- Transmit (non-blocking) ----
bool startTransmit(const uint8_t *data, uint8_t len);

enum class TxState : uint8_t { Busy, Done, Failed };
TxState pollTransmit();

// ---- Raw OOK (pulse timing) ----
// Capture: demodulated data appears on GDO0 and its edges are time-stamped by an interrupt.
// Apply OOK parameters first. A capture ends after RF_RAW_IDLE_US of silence or when full.
bool startRawReceive();
// True when a capture finished. Fills `edgeUs` (micros() at each edge) and `level` (level
// after the edge) and sets `count`; both arrays must hold RF_RAW_MAX_PULSES + 1 entries.
bool rawPoll(uint32_t *edgeUs, uint8_t *level, uint16_t &count);
void stopRawReceive();  // also restores normal packet mode

// Non-destructive peek at the edge count accumulated so far in the capture currently in
// progress (does not consume or reset it). For a live "something is arriving" indicator
// while waiting - it says nothing about whether the eventual capture will be usable.
uint16_t rawEdgeCount();

// Replay: drives GDO0 with the given mark/space durations (microseconds, starting with a mark).
// Apply OOK parameters first. BLOCKS for the pulse train's length (capped at
// RF_RAW_MAX_TX_MS), then restores packet mode.
bool rawTransmit(const uint16_t *durationsUs, uint16_t count);

}  // namespace RfRadio
