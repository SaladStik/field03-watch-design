# Infrared Commander

A small Flipper-style infrared record-and-replay prototype built on an ESP32, written for a
Computer Architecture course project (CPSC 3615). It learns IR remote signals, stores them in
three slots, and replays them through an IR LED. A rotary encoder and an OLED make up the UI.

The IR encode/decode logic is deliberately isolated behind small interfaces so it can later be
replaced with a **MIPS32 assembly** implementation, which is the end goal of the course project.

## Status

| Phase | Feature | State |
|---|---|---|
| 1 | SSD1306 OLED + static menu | Working on hardware |
| 2 | Rotary encoder navigation, sub-screens, debouncing | Implemented |
| 3 | IR receive and decode (NEC and other protocols), RAM slots | Implemented |
| 4 | IR transmit / replay (NEC family) | Implemented |
| 5 | Persistent storage in flash | Planned |
| 6 | MIPS32 assembly encode/decode | Planned |

Phases 2 to 4 compile cleanly. Hardware verification of the encoder, receiver and transmitter is
still in progress, so treat them as untested on real hardware until noted otherwise.

## Hardware

- ESP32-WROOM-32 dev board
- SSD1306 128x64 I2C OLED
- KY-040 style rotary encoder (with push button)
- 38 kHz IR receiver (VS1838B / TSOP38xx style)
- 940 nm IR LED driven by an NPN transistor (not directly from a pin)

Wiring and the IR LED driver circuit are in [WIRING.md](WIRING.md).

## Pin assignments

| Function | GPIO |
|---|---|
| OLED SDA / SCL | 21 / 22 |
| Encoder CLK / DT / SW | 32 / 33 / 25 |
| IR receiver OUT | 27 |
| IR transmitter (transistor base) | 26 |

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

Libraries (installed automatically): Adafruit SSD1306, Adafruit GFX, Arduino-IRremote 4.x.

## Using it

- **Rotate** the encoder to move through Slot 1-3 and "+ New Recording". Selection wraps around.
- **Press** to select.
  - Empty slot: shows "No signal saved".
  - Saved slot: shows protocol, address and command with **[Send] [Back]**.
  - "+ New Recording": starts listening. Point a remote at the receiver and press a button. You
    can then **Save** or **Retry**, or **Cancel** while waiting.
- Three slots, first in first out: a fourth recording overwrites the oldest.
- Recordings live in RAM only for now and are lost on reboot.

Replay works for the NEC family (NEC, NEC2, ONKYO/extended NEC). Other protocols can be recorded
and shown, but sending them reports "CANNOT REPLAY" instead of guessing.

## Code layout

```
src/
  main.cpp            setup/loop wiring
  config.h            pins and constants
  display.*           OLED drawing (menu, detail, status screens)
  controls.*          rotary encoder (interrupt-driven) and debounced button
  ui.*                screen state machine
  ir_signal.h         IrSignal data structure (library-independent)
  ir_receiver.*       IR capture/decode      <- MIPS replacement candidate
  ir_transmitter.*    IR replay/encode       <- MIPS replacement candidate
  signal_store.*      RAM slot storage (FIFO)
```

`ir_receiver.h` and `ir_transmitter.h` are the seams where a MIPS assembly implementation will
plug in. Only `ir_receiver.cpp` includes the IRremote implementation (`IRremote.hpp`); the
transmitter uses the declarations only.

## Serial debug output

The monitor prints tagged lines: `[boot]`, `[oled]`, `[ctrl]`, `[ui]`, `[ir]` (protocol, address,
command, raw data, repeat/overflow flags and every raw timing) and `[tx]`.

## Troubleshooting uploads

- `Failed to connect ... No serial data received`: hold **BOOT**, tap **EN**, keep holding BOOT
  and start the upload. Boards with a CP2102 chip often have no auto-reset circuit.
- If the board does not appear at all (`ls /dev/ttyUSB*` is empty), the cable is usually
  charge-only. Use a known data cable and plug it straight into the PC.
- Unplug anything connected to GPIO0, 2, 12 or 15 while flashing.
- Nothing on the OLED: check SDA/SCL, 3V3 power and the serial log for `[oled]` messages.
