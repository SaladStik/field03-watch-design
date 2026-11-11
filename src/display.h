#pragma once
#include <Arduino.h>

// OLED display + menu rendering. Owns the Adafruit_SSD1306 instance.
namespace Display {

// Probes I2C (0x3C then 0x3D), initialises the panel. Returns false if not found.
bool begin();

// Draws the main menu. `selected` is 0..MENU_ITEMS-1.
// `slotUsed[i]` says whether slot i holds a recording (Phase 2); pass nullptr for all-empty.
void drawMenu(int selected, const bool *slotUsed = nullptr);

// Generic sub-screen: title + up to two text lines + a highlighted "< Back" row.
void drawInfo(const char *title, const char *line1, const char *line2 = nullptr);

// IR recording screens. `sel` is the highlighted button (0 = left, 1 = right).
void drawReceiverWaiting();
// Signal summary (protocol/address/command) with one or two bottom buttons.
void drawSignal(const char *title, const char *protocol, uint16_t address, uint16_t command,
                const char *btnA, const char *btnB, int sel);
void drawTransmitting();
void drawReceiverError(const char *message, int sel);

// Shows a full-screen error (used when the OLED is up but something else fails later).
void drawError(const char *line1, const char *line2 = nullptr);

}  // namespace Display
