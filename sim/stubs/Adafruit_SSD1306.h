#pragma once
// Simulated SSD1306 panel. Like the real driver as the firmware uses it: holds a frame buffer in
// the controller's page layout and display() "sends" it - here, to the simulator window.
#include <string.h>

#include "sim.h"

#define SSD1306_BLACK 0
#define SSD1306_WHITE 1
#define SSD1306_INVERSE 2
#define SSD1306_SWITCHCAPVCC 0x02

class TwoWire;

class Adafruit_SSD1306 {
 public:
  Adafruit_SSD1306(uint8_t, uint8_t, TwoWire *, int8_t) {}
  bool begin(uint8_t, uint8_t) { return true; }
  uint8_t *getBuffer() { return buf_; }
  void display() {
    uint8_t px[Sim::W * Sim::H];
    for (int y = 0; y < Sim::H; y++)
      for (int x = 0; x < Sim::W; x++) px[y * Sim::W + x] = (buf_[x + (y / 8) * Sim::W] >> (y & 7)) & 1;
    Sim::showFrame(px);
  }

 private:
  uint8_t buf_[Sim::W * Sim::H / 8] = {0};
};
