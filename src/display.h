#pragma once
#include <Arduino.h>

// OLED display + screen rendering. Owns the Adafruit_SSD1306 instance.
namespace Display {

// Probes I2C (0x3C then 0x3D), initialises the panel. Returns false if not found.
bool begin();

// Scrolling list: title, rule, up to LIST_ROWS rows (one fewer if `footer` is given),
// selected row inverted, scrollbar when the list is longer than the window.
// `top` is the index of the first visible row; the caller keeps `selected` within the window.
void drawList(const char *title, const char *const *labels, int count, int selected, int top,
              const char *footer = nullptr);

// Loading screen: adds the line "NAME.......RESULT" for init step `index` of `total` and animates
// the progress bar up to (index + 1) / total. Blocks for a fraction of a second.
void loadStep(int index, int total, const char *name, const char *result);

// Screen sleep. powerOff() plays the CRT switch-off of what is on screen, then turns the panel
// off (SSD1306 display-off: the big power saving). powerOn() turns it back on; the next screen
// drawn switches on with the CRT beam effect. Draw nothing while it is off.
void powerOff();
void powerOn();

// The picture on the panel (1024 bytes, SSD1306 page layout: byte x + (y / 8) * 128, bit y % 8),
// for the USB screen mirror. `count` changes whenever a new frame is shown; `off` while asleep.
const uint8_t *frame(uint32_t &count, bool &off);

// Plays the boot animation (asm/boot.asm): BOOT_FRAMES frames at BOOT_FRAME_MS, then holds the
// last one for BOOT_HOLD_MS. Blocks for about two seconds. The next screen drawn then arrives via
// a warp into the sun and a CRT power-on (fx_transition in asm/boot.asm).
void playBoot(const char *title, const char *status);

// Tab label that draws the gear icon instead of text (drawHome / drawChrono tab rows).
constexpr const char *ICON_GEAR = "\x01";
constexpr const char *ICON_MENU = "\x02";  // hamburger: every tool

// Stopwatch / timer screen: title, big "MM:SS" with a smaller suffix after it (".cc", ":ss" or
// ""), a progress bar at barNum / barDen (barDen 0 = empty), a row of tab buttons with
// `selected` inverted, and a hint line. `flash` inverts the whole screen (timer alarm).
void drawChrono(const char *title, const char *big, const char *small, uint32_t barNum, uint32_t barDen,
                const char *const *tabs, int count, int selected, const char *hint, bool flash);

// On-screen keyboard: the text typed so far (with a cursor), 4 rows of 10 character keys
// (`keys`, 40 chars) and a row of 5 special keys (`special` labels); key `sel` (0-44) is
// highlighted.
void drawKeyboard(const char *title, const char *text, const char *keys, const char *const *special,
                  int sel, bool cursorOn);

// Watch-face home screen: title top-left, large clock, a rule, a row of tool tabs with the
// selected one inverted, a prompt line underneath, and the animated whale on the right.
// `clock` is "HH:MM"; `second` drives the blinking colon and the seconds bar; `tick` (in
// WHALE_TICK_MS steps) drives the whale and the prompt's cursor. `battery` is 0-100, or -1 to
// hide the battery gauge (no battery connected). `bt` shows the Bluetooth rune. `ampm` is 'A' / 'P'
// after the time in 12-hour mode, 0 for none.
void drawHome(const char *title, const char *clock, int second, const char *const *tabs, int count,
              int selected, const char *prompt, uint32_t tick, int battery, bool bt, char ampm);

// Generic sub-screen: title + up to two text lines + a highlighted "< Back" row.
void drawInfo(const char *title, const char *line1, const char *line2 = nullptr);

// Receiver screens. `sel` is the highlighted button (0 = left, 1 = right).
void drawReceiverWaiting(const char *title, const char *line1, const char *line2);
void drawReceiverError(const char *message, const char *detail, int sel);

// Raw OOK waiting screen with a live activity line (ticks up as edges arrive - proves the
// radio is reacting, says nothing about whether a capture will be usable) and the detail of
// the most recent rejected attempt, if any.
void drawRawWaiting(const char *freqLine, const char *activityLine, const char *lastLine);

// Title + three text lines + one to three bottom buttons (signal/packet summaries).
void drawSignal(const char *title, const char *line1, const char *line2, const char *line3,
                const char *btnA, const char *btnB, int sel, const char *btnC = nullptr);

void drawTransmitting(const char *what);

// Value editor: title, big centred value, one info line, and a highlighted button.
void drawEditor(const char *title, const char *value, const char *info, const char *button);

// Frequency scanner: current frequency + RSSI, a live strength bar, sweep progress, the peak,
// and a line stating whether energy was detected (never "decoded").
void drawScanner(const char *title, float freqMHz, float rssiDbm, float progress, bool peakValid,
                 float peakFreqMHz, float peakRssiDbm, bool activity);

// Shows a full-screen error (used when the OLED is up but something else fails later).
void drawError(const char *line1, const char *line2 = nullptr);

}  // namespace Display
