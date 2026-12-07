#pragma once
#include <stdint.h>

#include "controls.h"

// Glue between the fake hardware (sim_hw.cpp) and the simulator window (sim_main.cpp).
namespace Sim {
constexpr int W = 128, H = 64;

void showFrame(const uint8_t *px);       // called by Adafruit_SSD1306::display()
// The panel's orientation (SSD1306 COM scan direction). The two-colour OLED's yellow strip is
// fixed to the panel's first 16 rows, so flipping the picture moves it to the bottom 16.
void setFlipped(bool flipped);
void pushEvent(Controls::Event e);       // encoder / button input

// Fake signals arriving at the receivers. Each only does something while the matching
// receiver is listening (it logs "[sim] ... ignored" otherwise).
void injectIr();        // an NEC remote button press
void injectRfPacket();  // a framed test packet from "another device" (Packet mode)
void injectOok();       // a PT2262-style fixed-code remote (Raw OOK mode)
void injectNoise();     // a few glitches that Raw OOK should reject as noise
void injectNfc();       // a card held to the reader (alternates an NTAG215 with a URL and a MIFARE Classic)
}  // namespace Sim
