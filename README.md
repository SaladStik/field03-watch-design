# Flipper Smartwatch

A small Flipper-style record-and-replay prototype built on an ESP32, written for a Computer
Architecture course project (CPSC 3615). It has two modes:

- **IR Tools:** learns infrared remote signals and replays them through an IR LED.
- **RF Tools:** receives and transmits Sub-GHz radio packets with a CC1101 transceiver.

Each mode has its own five recording slots. A rotary encoder, two buttons and an OLED make up
the UI.

The IR and RF encode/decode logic is deliberately isolated behind small interfaces so it can
later be replaced with a **MIPS32 assembly** implementation, which is the end goal of the course
project.

## Status

| Phase | Feature | State |
|---|---|---|
| 1 | SSD1306 OLED + static menu | Working on hardware |
| 2 | Rotary encoder navigation, sub-screens, debouncing | Implemented |
| 3 | IR receive and decode (NEC and other protocols), RAM slots | Implemented |
| 4 | IR transmit / replay (many protocols + raw fallback) | Implemented |
| 5 | Main menu (IR / RF), CC1101 RF receive and transmit, Receive/Transmit buttons | Implemented |
| 6 | 5 slots per mode, RF bands + presets, frequency scanner, Packet and Raw OOK receive, RF settings saved to flash | Implemented |
| 7 | Persistent storage of recordings in flash | Planned |
| 8 | MIPS32 assembly encode/decode | Planned |

Everything after phase 1 compiles cleanly. Hardware verification of the encoder, IR receiver and
transmitter, buttons and the CC1101 is still in progress, so treat them as untested on real
hardware until noted otherwise.

## Documentation

- **[USAGE.md](USAGE.md):** step-by-step guide to using the device (controls, IR, RF, settings).
- **[WIRING.md](WIRING.md):** schematics, pin tables, netlist, parts list and first power-up checks.
- This README: overview, building, RF details and code layout.

## Hardware

- ESP32-WROOM-32 dev board
- SSD1306 128x64 I2C OLED
- KY-040 style rotary encoder (with push button)
- 38 kHz IR receiver (VS1838B / TSOP38xx style)
- 940 nm IR LED driven by an NPN transistor (not directly from a pin)
- CC1101 Sub-GHz transceiver with antenna (3.3 V only; match the module's band to your antenna)
- Two push buttons: Receive and Transmit

Wiring and the IR LED driver circuit are in [WIRING.md](WIRING.md).

## Pin assignments

| Function | GPIO |
|---|---|
| OLED SDA / SCL | 21 / 22 |
| Encoder CLK / DT / SW | 32 / 33 / 25 |
| IR receiver OUT | 27 |
| IR transmitter (transistor base) | 26 |
| Receive / Transmit buttons | 13 / 14 (to GND) |
| CC1101 SCK / MISO / MOSI | 18 / 19 / 23 |
| CC1101 CSN / GDO0 (GDO2 unused) | 17 / 16 |

All pins are defined in `src/config.h`.

## Building and uploading

Requires [PlatformIO](https://platformio.org/).

```sh
pio run                  # build
pio run -t upload        # build and flash
pio device monitor       # serial monitor, 115200 baud
```

`platformio.ini` pins `upload_port` and `monitor_port` to `/dev/ttyUSB0`. Change them (or remove
the lines to auto-detect) if your board shows up elsewhere.

Libraries (installed automatically): Adafruit SSD1306, Adafruit GFX, Arduino-IRremote 4.x,
RadioLib 7.x.

## Using it

The full walkthrough is in **[USAGE.md](USAGE.md)**. In short:

- The main menu (`FLIPPER v0.2`) offers **IR Tools** and **RF Tools**. Rotate the encoder to move,
  press to select. Lists scroll.
- **IR Tools:** five slots plus `+ New Recording`. Record a remote's signal, save it, and replay it.
- **RF Tools:** Frequency Scanner, Receive / Record (Packet or Raw OOK), Saved Signals, Transmit
  and RF Settings.
- The **Receive button** starts receiving in the current mode, and the **Transmit button** replays
  the highlighted recording.
- IR and RF each keep five slots, first in first out, and the two are completely separate.
  Recordings are kept in RAM only. RF settings are saved to flash.

### What can be replayed

- **Re-encoded from the decoded values:** NEC, NEC2, ONKYO, Apple, Samsung (incl. Samsung-LG),
  Sony (12/15/20-bit, sent 3 times), LG, JVC, Panasonic, Kaseikyo variants, Sharp, Denon, RC5
  and RC6.
- **Raw pulse replay:** anything else, including remotes the library cannot name, air-conditioner
  remotes and Samsung48. The signal is saved as `RAW` and sent back using the recorded timings.
  If you would rather always use raw replay, set `IR_TX_FORCE_RAW = true` in `src/config.h`.

Limits worth knowing: the carrier frequency cannot be measured by the receiver, so replay uses
each protocol's standard (38 kHz, Sony 40 kHz, RC5/RC6 36 kHz). The receiver also records pulse
lengths in 50 microsecond steps and clips gaps over about 12 ms, so very long gaps in some
air-conditioner remotes will not replay exactly. Devices that need a rolling code cannot be
cloned this way. "Works on any device" is the goal, not a guarantee.

If a device ignores a replayed command, try `IR_TX_REPEATS = 1` in `src/config.h`.

## RF mode (CC1101)

RadioLib drives the CC1101. **Confirm your module's band before powering it or transmitting.**
The CC1101 chip tunes three ranges, but a given module (antenna and matching network) is built
for one of them and will not perform equally across all three. Only use frequencies and power
levels permitted where you are, with equipment you are authorised to test.

### Bands and frequency

| Band | Range | Presets |
|---|---|---|
| Low | 300-348 MHz | 315.00 |
| Medium | 387-464 MHz | 433.92 |
| High | 779-928 MHz | 868.00, 915.00 |

RF Settings > Freq opens **RF FREQUENCY** (Low / Medium / High). Picking a band opens its presets
plus **Adjust frequency**. In the adjust editor the encoder changes the frequency inside the
band: 0.01 MHz per click, and spinning faster takes bigger steps (0.1 and 0.5 MHz).

### Transmit limits

Receiving and scanning work in all three bands. **Transmitting is restricted** by
`RF_TX_ENABLE_LOW / MEDIUM / HIGH` and the frequency windows in `src/config.h`, plus a power
cap (`RF_TX_POWER_MAX_DBM`, default 0 dBm). By default only the Medium band window
(433.05-434.79 MHz) is enabled. Enable another band only after verifying your module covers it
and your local rules allow it. A blocked send shows `TX BLOCKED` with the reason on the OLED.
These defaults are not legal advice.

### Frequency Scanner

Sweeps the band selected in RF Settings, hopping in `RF_SCAN_STEP_MHZ` steps with
`RF_SCAN_DWELL_MS` dwell, without blocking the UI. It shows the current frequency, RSSI in dBm,
a live strength bar, sweep progress and the strongest frequency found. **Press** to stop: the
**Use** button adopts the peak as your working frequency. The **Receive button** restarts and
clears the peak.

A scan measures signal **energy only**. A strong reading means something is transmitting there,
not that it can be received or decoded, and the screen says so ("Activity: not decoded").

### Receive / Record

- **Packet Mode:** receives digital packets that match the configured radio parameters (sync
  word 0xD391, CRC, variable length up to 60 bytes). Shows frequency, modulation, length and RSSI;
  the serial log prints the bytes, RSSI and LQI.
- **Raw OOK Mode:** records the demodulated pulse timings (mark/space, microseconds) from simple
  on/off-keyed transmitters such as basic fixed-code remotes. A capture ends after 30 ms of
  silence; short or glitchy captures are rejected as noise. Shows frequency, RSSI and pulse count.

Either result can be saved to one of the five RF slots. A recording stores its frequency,
modulation, data rate, payload or pulses, RSSI, timestamp and a sequence number.

### Transmit

Replays a saved recording with the settings it was captured with: packets are sent as a packet,
raw captures are replayed pulse for pulse (a raw replay runs for the length of the pulse train,
capped at 1.5 s, while the UI waits). The test beacon (a framed packet) is the first thing to
send when bench testing.

**What this does not do:** it does not decode arbitrary RF protocols, and it cannot replay
rolling-code or encrypted remotes (car keys, many garage doors): replaying their old codes will
not work. Raw OOK covers only simple fixed-code on/off-keyed transmitters, and Packet Mode only
hears transmitters that use compatible radio settings.

### RF Settings (saved to flash)

Frequency band and exact frequency, modulation (OOK or 2-FSK), data rate, receiver bandwidth and
transmit power (up to the configured cap). Changes apply live in the editor and are saved when
you press Done.

### Packet format and bench testing

`src/rf_codec.h` defines a small framed format (magic, version, type, sequence, length, payload,
checksum) used for test traffic between two of these devices. Packets that do not parse as that
format are still recorded and replayed as raw bytes. To bench test, use RF Tools > Transmit >
**Test beacon** on one unit and Receive / Record (Packet Mode) on a second compatible radio.

**No CC1101 fitted:** the firmware logs it and keeps working. RF screens show
"CC1101 not found" and IR Tools is unaffected.

## Code layout

```
src/
  main.cpp            setup/loop wiring
  config.h            pins and constants
  display.*           OLED drawing (scrolling lists, detail and status screens)
  controls.*          rotary encoder (interrupt-driven) and debounced buttons
  ui.*                screen state machine (main menu, IR and RF flows)
  ir_signal.h         IrSignal data structure (library-independent)
  ir_receiver.*       IR capture/decode        <- MIPS replacement candidate
  ir_transmitter.*    IR replay/encode         <- MIPS replacement candidate
  signal_store.*      IR slot storage (RAM, FIFO)
  rf_types.h          RF data structures (no RadioLib types)
  rf_settings.*       bands, presets, persistent RF settings (flash), TX permission rules
  rf_radio.*          CC1101 hardware driver (RadioLib), the only file that touches the chip
  rf_scanner.*        frequency scanner (RSSI sweep state machine)
  rf_receiver.*       RF capture: Packet and Raw OOK modes
  rf_transmitter.*    RF replay (packet and raw OOK) and test beacon
  rf_codec.*          RF packet format encode/decode, pure functions <- MIPS replacement candidate
  rf_pulse.*          raw pulse-train building and noise rejection, pure functions <- MIPS candidate
  rf_storage.*        RF slot storage (RAM, FIFO), independent of IR storage
```

`ir_receiver.h`, `ir_transmitter.h`, `rf_codec.h` and `rf_pulse.h` are the seams where a MIPS
assembly implementation will plug in. Only `ir_receiver.cpp` includes the IRremote implementation (`IRremote.hpp`); the
transmitter uses the declarations only.

## Serial debug output

The monitor prints tagged lines: `[boot]`, `[oled]`, `[ctrl]`, `[ui]`, `[ir]` (protocol, address,
command, raw data, repeat/overflow flags and every raw timing), `[tx]` and `[rf]` (radio init,
packets, raw pulse timings, RSSI, LQI, send results), `[scan]` (band, peaks) and `[cfg]`
(settings load and save).

## Troubleshooting uploads

- `Failed to connect ... No serial data received`: hold **BOOT**, tap **EN**, keep holding BOOT
  and start the upload. Boards with a CP2102 chip often have no auto-reset circuit.
- If the board does not appear at all (`ls /dev/ttyUSB*` is empty), the cable is usually
  charge-only. Use a known data cable and plug it straight into the PC.
- Unplug anything connected to GPIO0, 2, 12 or 15 while flashing.
- Nothing on the OLED: check SDA/SCL, 3V3 power and the serial log for `[oled]` messages.
