#pragma once
// Minimal Arduino core for the desktop simulator: just what the firmware and Adafruit GFX use.
#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <string>

#include "Print.h"

typedef uint8_t byte;

// Just enough of Arduino's String for WiFi.SSID() and Adafruit GFX's overloads.
class __FlashStringHelper;
class String {
 public:
  String(const char *s = "") : s_(s ? s : "") {}
  const char *c_str() const { return s_.c_str(); }
  unsigned length() const { return (unsigned)s_.size(); }

 private:
  std::string s_;
};
typedef bool boolean;

#define HIGH 1
#define LOW 0
#define INPUT 0
#define OUTPUT 1
#define INPUT_PULLUP 2
#define OUTPUT_OPEN_DRAIN 3
#define PROGMEM
#define IRAM_ATTR

uint32_t millis();
uint32_t micros();
void delay(uint32_t ms);
void delayMicroseconds(uint32_t us);
inline void pinMode(int, int) {}
inline void digitalWrite(int, int) {}
inline int digitalRead(int) { return HIGH; }

template <typename T, typename L, typename H>
T constrain(T v, L lo, H hi) { return v < lo ? (T)lo : v > hi ? (T)hi : v; }

#ifndef _swap_int16_t
#define _swap_int16_t(a, b) { int16_t t = a; a = b; b = t; }
#endif

// Output goes to stdout (flushed per line, so a PC tool on a pipe sees replies at once);
// input comes from stdin without blocking (sim_hw.cpp), standing in for the USB serial port.
class HardwareSerial : public Print {
 public:
  void begin(unsigned long) {}
  size_t write(uint8_t c) override {
    if (fputc(c, stdout) == EOF) return 0;
    if (c == '\n') fflush(stdout);
    return 1;
  }
  using Print::write;
  int available();
  int read();
};
extern HardwareSerial Serial;
