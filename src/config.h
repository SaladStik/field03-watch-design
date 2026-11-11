#pragma once
// Central hardware + UI configuration. Pins for Phase 2 parts are NOT defined yet
// (buttons / encoder / IR) because that hardware is not confirmed connected.

// ---- OLED (SSD1306, I2C) ----
constexpr int OLED_WIDTH = 128;
constexpr int OLED_HEIGHT = 64;
constexpr int PIN_SDA = 21;
constexpr int PIN_SCL = 22;
constexpr uint8_t OLED_ADDR_PRIMARY = 0x3C;  // most modules
constexpr uint8_t OLED_ADDR_ALT = 0x3D;      // some modules

// ---- Rotary encoder (KY-040 style; PROPOSED pins, confirm against your module) ----
// All three pins use the ESP32's internal pull-ups, so a disconnected encoder
// just reads "idle" instead of generating phantom events.
constexpr int PIN_ENC_CLK = 32;
constexpr int PIN_ENC_DT = 33;
constexpr int PIN_ENC_SW = 25;
constexpr bool ENCODER_REVERSE = false;       // set true if clockwise moves UP
constexpr uint32_t BUTTON_DEBOUNCE_MS = 30;   // switch must be stable this long

// ---- IR receiver (PROPOSED pin; confirm the module's pinout before wiring) ----
constexpr int PIN_IR_RX = 27;
constexpr uint16_t IR_RAW_MAX = 200;       // must match -DRAW_BUFFER_LENGTH in platformio.ini
constexpr uint32_t IR_HOLDOFF_MS = 400;    // ignore frames this long after (re)starting

// ---- IR transmitter (PROPOSED pin; drive the LED through a transistor, see README notes) ----
// GPIO26: free (OLED 21/22, encoder 32/33/25, IR RX 27), not a strapping pin, output-capable.
constexpr int PIN_IR_TX = 26;
constexpr int IR_TX_REPEATS = 0;           // extra NEC repeat frames after the main frame
constexpr uint32_t TX_SCREEN_MIN_MS = 600; // keep "TRANSMITTING..." up at least this long

// ---- Menu ----
constexpr int NUM_SLOTS = 3;
constexpr int MENU_ITEMS = NUM_SLOTS + 1;  // slots + "New Recording"

constexpr const char *FW_TITLE = "IR PROTOTYPE v0.1";
