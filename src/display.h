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

// Generic sub-screen: title + up to two text lines + a highlighted "< Back" row.
void drawInfo(const char *title, const char *line1, const char *line2 = nullptr);

// Receiver screens. `sel` is the highlighted button (0 = left, 1 = right).
void drawReceiverWaiting(const char *title, const char *line1, const char *line2);
void drawReceiverError(const char *message, const char *detail, int sel);

// Raw OOK waiting screen with a live activity line (ticks up as edges arrive - proves the
// radio is reacting, says nothing about whether a capture will be usable) and the detail of
// the most recent rejected attempt, if any.
void drawRawWaiting(const char *freqLine, const char *activityLine, const char *lastLine);

// Title + three text lines + one or two bottom buttons (signal/packet summaries).
void drawSignal(const char *title, const char *line1, const char *line2, const char *line3,
                const char *btnA, const char *btnB, int sel);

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
