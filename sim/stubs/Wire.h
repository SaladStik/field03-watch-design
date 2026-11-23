#pragma once
#include <stdint.h>
// The simulated OLED always answers on I2C.
class TwoWire {
 public:
  void begin(int, int) {}
  void setClock(uint32_t) {}
  void beginTransmission(uint8_t) {}
  uint8_t endTransmission() { return 0; }
};
extern TwoWire Wire;
