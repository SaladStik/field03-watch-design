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
- **Testing the transmitter:** an IR LED is invisible, but a phone's front camera shows it
  flashing when a signal is sent.
