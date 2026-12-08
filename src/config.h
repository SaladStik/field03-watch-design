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
constexpr int PIN_IR_RX = 26;
constexpr uint16_t IR_RAW_MAX = 750;       // must match -DRAW_BUFFER_LENGTH in platformio.ini (fits AC remotes)
constexpr uint32_t IR_HOLDOFF_MS = 400;    // ignore frames this long after (re)starting

// ---- IR transmitter (PROPOSED pin; drive the LED through a transistor, see README notes) ----
// GPIO27: free (OLED 21/22, encoder 32/33/25, IR RX 26), not a strapping pin, output-capable.
constexpr int PIN_IR_TX = 27;
constexpr int IR_TX_REPEATS = 0;           // extra frames after the first (most protocols)
constexpr int IR_TX_REPEATS_SONY = 2;      // Sony devices expect 3 frames in total
constexpr bool IR_TX_FORCE_RAW = false;    // true = always replay recorded pulses, never re-encode
constexpr uint32_t TX_SCREEN_MIN_MS = 600; // keep "TRANSMITTING..." up at least this long

// ---- Receive / Transmit buttons (PROPOSED pins; wire each between the pin and GND) ----
// Internal pull-ups are used, so no external resistor is needed. GPIO13/14 are not
// strapping pins and do not conflict with anything else below.
constexpr int PIN_BTN_RX = 13;
constexpr int PIN_BTN_TX = 14;

// ---- CC1101 Sub-GHz transceiver (PROPOSED pins; hardware SPI = VSPI) ----
// GDO2 is left unconnected. GPIO16/17 are free on a WROOM-32 (they are only taken by PSRAM
// on WROVER modules).
constexpr int PIN_CC_SCK = 18;
constexpr int PIN_CC_MISO = 19;
constexpr int PIN_CC_MOSI = 23;
constexpr int PIN_CC_CSN = 17;
constexpr int PIN_CC_GDO0 = 16;

// ---- PN532 NFC reader (I2C mode; shares SDA/SCL with the OLED, address 0x24) ----
// IRQ goes low when a card has been read, so the UI never blocks waiting for one.
constexpr int PIN_NFC_IRQ = 4;
constexpr int NFC_NDEF_MAX = 40;           // characters of a URI/text record kept per card

// ---- Battery (1-cell LiPo through the charge/boost module) ----
// BAT+ -> 100k -> GPIO35 -> 100k -> GND. GPIO35 is input-only ADC1, which works with Wi-Fi on.
constexpr int PIN_BATTERY = 35;
constexpr float BATTERY_DIVIDER = 2.0f;    // cell voltage / pin voltage
constexpr uint16_t BATTERY_PRESENT_MV = 2500;  // below this: no battery connected
constexpr uint32_t BATTERY_READ_MS = 5000;

// ---- RF radio defaults ----
// CONFIRM YOUR MODULE'S BAND FIRST (315 / 433 / 868 / 915 MHz boards exist; the antenna and
// matching network only suit one). Only transmit on frequencies and power levels that are
// permitted where you are, and only to equipment you are authorised to test with.
constexpr float RF_FREQ_MHZ = 433.92f;
constexpr float RF_BITRATE_KBPS = 4.8f;
constexpr float RF_DEV_KHZ = 48.0f;        // FSK deviation (ignored for OOK)
constexpr float RF_RXBW_KHZ = 135.0f;
constexpr int8_t RF_TX_POWER_DBM = 0;      // deliberately low; raise only if you need to
constexpr uint8_t RF_PREAMBLE_BITS = 32;
constexpr uint8_t RF_SYNC_H = 0xD3;        // sync word 0xD391 (CC1101 default)
constexpr uint8_t RF_SYNC_L = 0x91;
constexpr uint8_t RF_MAX_PACKET = 60;      // bytes per packet (CC1101 FIFO is 64)
constexpr uint32_t RF_TX_TIMEOUT_MS = 1000;

// ---- RF transmit limits ----
// Receiving and scanning work in all three CC1101 bands, but TRANSMITTING is restricted to the
// windows below. Your module (antenna + matching network) is built for ONE band, so only
// enable the band you have verified, and only enable windows that are permitted where you are.
// The defaults are NOT legal advice: check your local regulations before changing them.
constexpr bool RF_TX_ENABLE_LOW = false;       // 300-348 MHz  (e.g. 315 MHz modules)
constexpr bool RF_TX_ENABLE_MEDIUM = true;     // 387-464 MHz  (e.g. 433 MHz modules)
constexpr bool RF_TX_ENABLE_HIGH = false;      // 779-928 MHz  (e.g. 868 / 915 MHz modules)
constexpr float RF_TX_LOW_MIN = 314.0f, RF_TX_LOW_MAX = 316.0f;
constexpr float RF_TX_MEDIUM_MIN = 433.05f, RF_TX_MEDIUM_MAX = 434.79f;
constexpr float RF_TX_HIGH_A_MIN = 863.0f, RF_TX_HIGH_A_MAX = 870.0f;  // 868 MHz region
constexpr float RF_TX_HIGH_B_MIN = 902.0f, RF_TX_HIGH_B_MAX = 928.0f;  // 915 MHz region
constexpr int8_t RF_TX_POWER_MAX_DBM = 0;      // highest power offered in the UI and allowed on air

// ---- RF scanner ----
constexpr float RF_SCAN_STEP_MHZ = 0.2f;       // frequency step per hop
constexpr uint32_t RF_SCAN_DWELL_MS = 6;       // settle + measure time per frequency
constexpr float RF_SCAN_RXBW_KHZ = 203.0f;     // receive bandwidth while scanning
constexpr float RF_SCAN_DETECT_DBM = -85.0f;   // at or above this counts as "activity"
constexpr uint32_t RF_SCAN_REDRAW_MS = 100;    // OLED refresh interval while scanning

// ---- RF raw OOK capture / replay ----
constexpr uint16_t RF_RAW_MAX_PULSES = 512;    // mark/space durations stored per recording
constexpr uint32_t RF_RAW_IDLE_US = 30000;     // silence that ends a capture
constexpr uint16_t RF_RAW_MIN_PULSES = 20;     // fewer than this is treated as noise
constexpr uint16_t RF_RAW_MIN_PULSE_US = 80;   // shorter pulses count as glitches
constexpr uint32_t RF_RAW_MAX_TX_MS = 1500;    // hard cap on one raw replay
constexpr uint32_t RF_RAW_REDRAW_MS = 150;     // OLED refresh interval for the live activity
                                                // counter and last-rejected detail while
                                                // waiting in Raw OOK mode

// ---- Boot animation (asm/boot.asm) ----
constexpr int LOAD_STEP_FRAMES = 6;        // loading screen: bar animation frames per init step
constexpr uint32_t LOAD_HOLD_MS = 400;     // pause on the finished loading screen
constexpr int BOOT_FRAMES = 60;            // timeline in asm/boot.asm
constexpr uint32_t BOOT_FRAME_MS = 35;     // ~28 fps
constexpr uint32_t BOOT_HOLD_MS = 700;     // last frame stays up this long
constexpr const char *BOOT_STATUS = "MIPS32 ONLINE";  // drawn in the bold display font

// ---- Wi-Fi time sync (net_time.h) ----
constexpr uint32_t WIFI_CONNECT_TIMEOUT_MS = 15000;
constexpr uint32_t NTP_TIMEOUT_MS = 10000;
constexpr uint32_t NTP_RESYNC_MS = 6UL * 60 * 60 * 1000;  // background re-sync (clock drift)

// ---- Stopwatch / timer screens ----
constexpr uint32_t CHRONO_REDRAW_MS = 50;  // stopwatch hundredths update this often

// ---- Power ----
// The ESP32 resets itself when its supply dips too low (a "brownout"). A weak USB cable / port can
// dip whenever Wi-Fi or Bluetooth starts. true keeps running through the dips instead, but a deep
// dip can then crash it or corrupt saved data. Set back to false once it runs from the battery /
// boost module or has a 470-1000 uF capacitor across 3V3 and GND.
constexpr bool DISABLE_BROWNOUT_RESET = false;

// ---- Screen sleep ----
constexpr uint32_t SCREEN_IDLE_MS = 10UL * 60 * 1000;  // 10 min: no input this long -> CRT switch-off, panel off.

// ---- Home screen whale (asm/whale.asm, art in tools/whale_art.py) ----
constexpr int WHALE_X = 86;                // canvas top-left on screen (canvas is 42 x 59)
constexpr int WHALE_Y = 1;
constexpr uint32_t WHALE_TICK_MS = 100;    // animation step; the home screen redraws this often

// ---- Menus ----
constexpr int NUM_SLOTS = 5;
constexpr int SLOT_NAME_MAX = 12;          // characters in a recording's name               // slots per mode (IR and RF each have their own 5)
constexpr int LIST_ROWS = 4;               // visible list rows below the title

constexpr const char *FW_TITLE = "MIMIC MK1";
constexpr const char *FW_VERSION = "1.1.0";  // shown in MIMIC Studio (tools/mimic_studio.py)
