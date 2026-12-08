# Wiring and schematics

Pins are GPIO numbers (printed as `D21`, `21` or `GPIO21` depending on the board). Verify every
module's printed pin labels before powering up. Pinouts differ between clones.

## Overview

```
                         ┌──────────────── ESP32 DevKit (WROOM-32) ────────────────┐
                         │                                                         │
  USB-C ─────────────────┤ USB                                                     │
                         │                                                         │
   OLED SSD1306 (I2C)    │                                                         │
   VCC ──────────────────┤ 3V3                                                     │
   GND ──────────────────┤ GND                                                     │
   SDA ──────────────────┤ GPIO21                                                  │
   SCL ──────────────────┤ GPIO22                                                  │
                         │                                                         │
   Rotary encoder KY-040 │                                                         │
   CLK ──────────────────┤ GPIO32                                                  │
   DT  ──────────────────┤ GPIO33                                                  │
   SW  ──────────────────┤ GPIO25                                                  │
   +   ──────────────────┤ 3V3                                                     │
   GND ──────────────────┤ GND                                                     │
                         │                                                         │
   IR receiver           │                                                         │
   OUT ──────────────────┤ GPIO27                                                  │
   VCC ──────────────────┤ 3V3                                                     │
   GND ──────────────────┤ GND                                                     │
                         │                                                         │
   IR transmitter driver │                                                         │
   (see below) ──────────┤ GPIO26                                                  │
                         │ 5V / VIN  (LED supply, only when USB-powered)           │
                         │                                                         │
   Receive button        │                                                         │
   one leg ──────────────┤ GPIO13   (other leg to GND)                             │
   Transmit button       │                                                         │
   one leg ──────────────┤ GPIO14   (other leg to GND)                             │
                         │                                                         │
   CC1101 (3.3V ONLY!)   │                                                         │
   VCC ──────────────────┤ 3V3                                                     │
   GND ──────────────────┤ GND                                                     │
   SCK ──────────────────┤ GPIO18                                                  │
   MISO (SO) ────────────┤ GPIO19                                                  │
   MOSI (SI) ────────────┤ GPIO23                                                  │
   CSN ──────────────────┤ GPIO17                                                  │
   GDO0 ─────────────────┤ GPIO16                                                  │
   GDO2 ─────────────────┤ (not connected)                                         │
   ANT ── antenna        │                                                         │
                         └─────────────────────────────────────────────────────────┘
```

## Pin table

| Part | Part pin | ESP32 | Notes |
|---|---|---|---|
| OLED | VCC | 3V3 | |
| | GND | GND | |
| | SDA | GPIO21 | Most OLED boards already include the I2C pull-ups. |
| | SCL | GPIO22 | |
| Encoder | CLK | GPIO32 | |
| | DT | GPIO33 | |
| | SW | GPIO25 | Push button. |
| | `+` | 3V3 | Use 3V3, **not** 5V. ESP32 pins are not 5V tolerant. |
| | GND | GND | |
| IR receiver | OUT | GPIO27 | |
| | VCC | 3V3 | |
| | GND | GND | |
| IR TX driver | transistor base (via 1 kΩ) | GPIO26 | |
| Receive button | one leg | GPIO13 | Other leg to GND. Internal pull-up, no resistor needed. |
| Transmit button | one leg | GPIO14 | Other leg to GND. Internal pull-up, no resistor needed. |
| CC1101 | VCC | 3V3 | **3.3 V only. 5 V will destroy the module.** |
| | GND | GND | |
| | SCK | GPIO18 | VSPI clock. |
| | MISO (SO) | GPIO19 | |
| | MOSI (SI) | GPIO23 | |
| | CSN | GPIO17 | Chip select. |
| | GDO0 | GPIO16 | Packet-received / packet-sent interrupt. |
| | GDO2 | not connected | Unused. |
| | ANT | antenna | Fit the antenna before ever transmitting. |

Internal pull-ups are enabled on the encoder and receiver pins, so a disconnected part reads as
idle instead of producing phantom events.

## IR transmitter circuit

Do not connect the IR LED straight to a GPIO pin. An ESP32 pin is rated for roughly 12 mA
(40 mA absolute maximum), while an IR LED needs 50-100 mA for useful range. Use a transistor:

```
        5V (VIN pin)
          │
        [ 47 Ω ]            <- 33 Ω if you power it from 3V3 instead
          │
       IR LED anode (long leg, +)
          │
       IR LED cathode (short leg, -)
          │
          ├──── Collector
                   NPN (2N2222 / BC337 / S8050)
  GPIO26 ──[ 1 kΩ ]──── Base
                   Emitter
          │
         GND   (shared with ESP32 GND)
```

- On 5V with 47 Ω the LED gets about 70 mA, but only during the 38 kHz bursts, so the average
  current is much lower. On 3V3 use about 33 Ω.
- A logic-level N-MOSFET such as the 2N7000 also works (100 Ω gate resistor, 10 kΩ pull-down).
  Do not use an IRF520, which needs about 10 V on its gate.
- The LED supply comes from the board's 5V/VIN pin, which is only live when powered over USB.

## CC1101 notes

```
   ESP32                         CC1101 module
   3V3    ───────────────────────  VCC      (3.3 V ONLY)
   GND    ───────────────────────  GND
   GPIO18 ───────────────────────  SCK
   GPIO19 ───────────────────────  MISO / SO
   GPIO23 ───────────────────────  MOSI / SI
   GPIO17 ───────────────────────  CSN / CS
   GPIO16 ───────────────────────  GDO0
                                    GDO2  (leave unconnected)
                                    ANT ── antenna
```

- **Power:** 3.3 V only. The pins are not 5 V tolerant either, so never feed the module from
  5 V or VIN.
- **Frequency variant:** CC1101 boards are built for one band (commonly 315, 433, 868 or
  915 MHz), set by the antenna and matching network. Check what yours is (usually printed on
  the board or in the listing) and set `RF_FREQ_MHZ` in `src/config.h` to match. The default
  is 433.92 MHz.
- **Pinout varies:** many green 8-pin modules (e.g. E07-M1101D style) list the pins in a
  different order from other boards. Follow the printed labels (`SCK`, `MISO`/`SO`,
  `MOSI`/`SI`, `CSN`/`CS`, `GDO0`, `GDO2`, `VCC`, `GND`), not the order shown above.
- **Pins:** GPIO16 and 17 are free on an ESP32-WROOM-32. They are used by PSRAM on WROVER
  modules, so do not use this wiring on a WROVER board.
- **One module, one band:** the CC1101 chip tunes 300-348, 387-464 and 779-928 MHz, but the
  antenna and matching network on a given module only suit one of them. The scanner and
  receiver can be pointed at any band, but expect poor sensitivity outside your module's band.
  Transmitting is restricted in firmware (see `RF_TX_ENABLE_*` in `src/config.h`).
- **Antenna:** always have an antenna connected before transmitting.
- **Radio rules:** only transmit on frequencies and power levels permitted where you are, and
  only to equipment you are authorised to test with. The default transmit power is a low
  0 dBm.

## Full netlist

Every connection in one place. "GND" means the shared ground rail, which must also connect to
the ESP32's GND pin.

| Net | Connects |
|---|---|
| 3V3 | ESP32 3V3, OLED VCC, encoder `+`, IR receiver VCC, CC1101 VCC |
| GND | ESP32 GND, OLED GND, encoder GND, IR receiver GND, CC1101 GND, Receive button, Transmit button, IR LED transistor emitter |
| 5V (VIN) | IR LED supply resistor only |
| SDA | ESP32 GPIO21, OLED SDA |
| SCL | ESP32 GPIO22, OLED SCL |
| ENC_CLK | ESP32 GPIO32, encoder CLK |
| ENC_DT | ESP32 GPIO33, encoder DT |
| ENC_SW | ESP32 GPIO25, encoder SW |
| IR_RX | ESP32 GPIO27, IR receiver OUT |
| IR_TX | ESP32 GPIO26, 1 kΩ to the transistor base |
| BTN_RX | ESP32 GPIO13, Receive button (other leg to GND) |
| BTN_TX | ESP32 GPIO14, Transmit button (other leg to GND) |
| CC_SCK | ESP32 GPIO18, CC1101 SCK |
| CC_MISO | ESP32 GPIO19, CC1101 MISO (SO) |
| CC_MOSI | ESP32 GPIO23, CC1101 MOSI (SI) |
| CC_CSN | ESP32 GPIO17, CC1101 CSN |
| CC_GDO0 | ESP32 GPIO16, CC1101 GDO0 |
| CC_GDO2 | not connected |

## Power

```
USB 5V ──► ESP32 board ──► on-board regulator ──► 3V3 rail ──► OLED, encoder,
                │                                              IR receiver, CC1101
                └─► VIN / 5V pin ───────────────► IR LED resistor (only the LED circuit)
```

- Everything except the IR LED circuit runs from the **3.3 V** rail.
- The board's 3V3 regulator typically supplies a few hundred mA. The CC1101 draws up to about
  30 mA when transmitting, and the OLED and IR receiver draw a few mA each, so one USB supply is
  normally enough.
- The IR LED pulses at tens of mA from the 5 V pin through the transistor, never through a GPIO.

## Module-by-module detail

### OLED (SSD1306, I2C)

```
OLED VCC ── 3V3          OLED SDA ── GPIO21
OLED GND ── GND          OLED SCL ── GPIO22
```

The I2C address is detected automatically (0x3C or 0x3D). Most OLED boards already carry the
pull-up resistors on SDA and SCL.

### Rotary encoder (KY-040)

```
Encoder CLK ── GPIO32     Encoder +   ── 3V3   (NOT 5V)
Encoder DT  ── GPIO33     Encoder GND ── GND
Encoder SW  ── GPIO25
```

Turning gives clockwise or counter-clockwise steps. Pressing the knob closes SW to GND. If it turns
the wrong way, set `ENCODER_REVERSE = true` in `src/config.h`.

### Receive and Transmit buttons

```
                 GPIO13 ──┐
                          │  ┌──── Receive button ────┐
                          └──┤                        ├── GND
                             └────────────────────────┘

                 GPIO14 ──┐
                          │  ┌──── Transmit button ───┐
                          └──┤                        ├── GND
                             └────────────────────────┘
```

Each button connects its GPIO to GND when pressed. No external resistor is needed, because the
firmware turns on the internal pull-ups. For a 4-pin tactile button, wire diagonal corners.

### IR receiver

```
Receiver OUT ── GPIO27
Receiver VCC ── 3V3   (optional 10-100 µF capacitor VCC to GND, close to the receiver)
Receiver GND ── GND
```

Check the pinout: it differs between parts and breakout boards.

### CC1101

See the CC1101 section above. The SPI lines are the ESP32's VSPI pins (18, 19, 23) plus CSN on
GPIO17 and GDO0 on GPIO16. GDO2 stays unconnected.

## Assembly order and first power-up

Build and test in stages, so a mistake is easy to find:

1. **ESP32 + OLED.** Power up. The main menu should appear. (If not, check SDA/SCL and 3V3.)
2. **Add the encoder.** Rotate and press. The highlight should move and select.
3. **Add the Receive and Transmit buttons.** Press Receive on the main menu: it should start
   listening in the highlighted mode.
4. **Add the IR receiver.** Record a remote in IR Tools.
5. **Add the IR LED circuit.** Replay a saved signal. A phone's front camera shows the LED flash.
6. **Add the CC1101 with its antenna** last. RF Tools should show no `CC1101 not found` errors.

Before each power-up, check the 3V3-only parts (encoder `+`, CC1101) are not on 5 V, and that no
wire is touching a neighbouring pin.

## IR receiver supply (recommended)

```
        3V3 ─────┬──────── receiver VCC
                 │
              [ 10-100 µF ]   (optional, + side to 3V3)
                 │
        GND ─────┴──────── receiver GND
```

Place the capacitor close to the receiver to cut false triggers from supply noise.

## Parts list

| Qty | Part |
|---|---|
| 1 | ESP32-WROOM-32 dev board |
| 1 | SSD1306 128x64 I2C OLED |
| 1 | KY-040 rotary encoder |
| 1 | IR receiver (VS1838B / TSOP38xx style, 38 kHz) |
| 1 | 940 nm IR LED |
| 1 | NPN transistor (2N2222, BC337 or S8050) |
| 1 | 47 Ω resistor (33 Ω if on 3V3) |
| 1 | 1 kΩ resistor |
| 1 | 10-100 µF capacitor (optional) |
| 1 | CC1101 Sub-GHz transceiver module with antenna (match the band to your antenna) |
| 2 | Momentary push buttons (Receive, Transmit) |
| - | Breadboard and jumper wires |

## Check before powering up

- **Receiver pinout:** a bare VS1838B or TSOP38xx often reads OUT, GND, VCC with the dome facing
  you, but some are different. A breakout module (e.g. KY-022) may put VCC in the middle. Use the
  printed labels, because reversed power can destroy the part.
- **Encoder supply:** `+` goes to 3V3.
- **LED direction:** the long leg is the anode and faces the resistor / supply side.
- **Common ground:** every part's GND must join the ESP32 GND.
- **Pins to avoid:** GPIO0, 2, 12 and 15 affect boot, and GPIO6-11 are used by the flash. None
  of the pins above are among them.
- **Pins in use (no conflicts):** 13, 14, 16, 17, 18, 19, 21, 22, 23, 25, 26, 27, 32, 33.
- **Testing the transmitter:** an IR LED is invisible, but a phone's front camera shows it
  flashing when a signal is sent.
