#include "display.h"

#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Wire.h>

#include "config.h"

namespace {

Adafruit_SSD1306 oled(OLED_WIDTH, OLED_HEIGHT, &Wire, -1);

// Layout for 128x64 at text size 1 (6x8 px glyphs, 21 chars per line).
constexpr int TITLE_Y = 1;
constexpr int RULE_Y = 11;
constexpr int FIRST_ROW_Y = 15;
constexpr int ROW_H = 12;  // 4 rows: y = 15, 27, 39, 51 (last ends at 59)

bool devicePresent(uint8_t addr) {
  Wire.beginTransmission(addr);
  return Wire.endTransmission() == 0;
}

void drawRow(int row, bool selected, const char *text) {
  const int y = FIRST_ROW_Y + row * ROW_H;
  if (selected) {
    oled.fillRect(0, y - 2, OLED_WIDTH, ROW_H, SSD1306_WHITE);
    oled.setTextColor(SSD1306_BLACK);
  } else {
    oled.setTextColor(SSD1306_WHITE);
  }
  oled.setCursor(2, y);
  oled.print(selected ? "> " : "  ");
  oled.print(text);
  oled.setTextColor(SSD1306_WHITE);
}

void drawTitle(const char *title) {
  oled.setCursor((OLED_WIDTH - (int)strlen(title) * 6) / 2, TITLE_Y);
  oled.print(title);
  oled.drawFastHLine(0, RULE_Y, OLED_WIDTH, SSD1306_WHITE);
}

// Bottom button bar. One label = a single full-width highlighted button.
// Two labels = side by side; `sel` (0/1) is drawn inverted, the other outlined.
void drawButtons(const char *a, const char *b, int sel) {
  const int y = FIRST_ROW_Y + 3 * ROW_H - 2;  // same band as the 4th menu row
  auto button = [&](int x, int w, const char *label, bool selected) {
    if (selected) {
      oled.fillRect(x, y, w, ROW_H, SSD1306_WHITE);
      oled.setTextColor(SSD1306_BLACK);
    } else {
      oled.drawRect(x, y, w, ROW_H, SSD1306_WHITE);
      oled.setTextColor(SSD1306_WHITE);
    }
    oled.setCursor(x + (w - (int)strlen(label) * 6) / 2, y + 2);
    oled.print(label);
    oled.setTextColor(SSD1306_WHITE);
  };
  if (!b) {
    button(0, OLED_WIDTH, a, true);
  } else {
    button(0, OLED_WIDTH / 2 - 1, a, sel == 0);
    button(OLED_WIDTH / 2 + 1, OLED_WIDTH / 2 - 1, b, sel == 1);
  }
}

}  // namespace

namespace Display {

bool begin() {
  Wire.begin(PIN_SDA, PIN_SCL);
  Wire.setClock(400000);  // full-frame refresh ~4x faster than 100 kHz

  uint8_t addr = 0;
  if (devicePresent(OLED_ADDR_PRIMARY)) {
    addr = OLED_ADDR_PRIMARY;
  } else if (devicePresent(OLED_ADDR_ALT)) {
    addr = OLED_ADDR_ALT;
  } else {
    Serial.printf("[oled] no device at 0x%02X or 0x%02X (SDA=%d SCL=%d)\n",
                  OLED_ADDR_PRIMARY, OLED_ADDR_ALT, PIN_SDA, PIN_SCL);
    return false;
  }

  if (!oled.begin(SSD1306_SWITCHCAPVCC, addr)) {
    Serial.printf("[oled] SSD1306 init failed at 0x%02X\n", addr);
    return false;
  }
  Serial.printf("[oled] SSD1306 ready at 0x%02X\n", addr);

  oled.setTextSize(1);
  oled.setTextWrap(false);
  oled.clearDisplay();
  oled.display();
  return true;
}

void drawMenu(int selected, const bool *slotUsed) {
  oled.clearDisplay();
  oled.setTextSize(1);
  oled.setTextColor(SSD1306_WHITE);

  // Title (centred) + rule
  const int titleW = strlen(FW_TITLE) * 6;
  oled.setCursor((OLED_WIDTH - titleW) / 2, TITLE_Y);
  oled.print(FW_TITLE);
  oled.drawFastHLine(0, RULE_Y, OLED_WIDTH, SSD1306_WHITE);

  char buf[24];
  for (int i = 0; i < NUM_SLOTS; i++) {
    const bool used = slotUsed && slotUsed[i];
    snprintf(buf, sizeof(buf), "Slot %d: %s", i + 1, used ? "Saved" : "Empty");
    drawRow(i, selected == i, buf);
  }
  drawRow(NUM_SLOTS, selected == NUM_SLOTS, "+ New Recording");

  oled.display();
}

void drawInfo(const char *title, const char *line1, const char *line2) {
  oled.clearDisplay();
  oled.setTextSize(1);
  oled.setTextColor(SSD1306_WHITE);

  const int titleW = strlen(title) * 6;
  oled.setCursor((OLED_WIDTH - titleW) / 2, TITLE_Y);
  oled.print(title);
  oled.drawFastHLine(0, RULE_Y, OLED_WIDTH, SSD1306_WHITE);

  oled.setCursor(2, FIRST_ROW_Y + 2);
  oled.print(line1);
  if (line2) {
    oled.setCursor(2, FIRST_ROW_Y + 2 + 12);
    oled.print(line2);
  }
  drawRow(3, true, "Back");  // only selectable item, always highlighted
  oled.display();
}

void drawReceiverWaiting() {
  oled.clearDisplay();
  oled.setTextSize(1);
  oled.setTextColor(SSD1306_WHITE);
  drawTitle("IR RECEIVER");
  oled.setCursor(2, FIRST_ROW_Y);
  oled.print("Waiting for signal...");
  oled.setCursor(2, FIRST_ROW_Y + 2 * ROW_H);
  oled.print("Point remote here");
  drawButtons("Cancel", nullptr, 0);
  oled.display();
}

void drawSignal(const char *title, const char *protocol, uint16_t address, uint16_t command,
                const char *btnA, const char *btnB, int sel) {
  oled.clearDisplay();
  oled.setTextSize(1);
  oled.setTextColor(SSD1306_WHITE);
  drawTitle(title);
  char buf[24];
  snprintf(buf, sizeof(buf), "Protocol: %s", protocol);
  oled.setCursor(2, FIRST_ROW_Y);
  oled.print(buf);
  snprintf(buf, sizeof(buf), "Address: 0x%02X", address);
  oled.setCursor(2, FIRST_ROW_Y + ROW_H);
  oled.print(buf);
  snprintf(buf, sizeof(buf), "Command: 0x%02X", command);
  oled.setCursor(2, FIRST_ROW_Y + 2 * ROW_H);
  oled.print(buf);
  drawButtons(btnA, btnB, sel);
  oled.display();
}

void drawTransmitting() {
  oled.clearDisplay();
  oled.setTextSize(1);
  oled.setTextColor(SSD1306_WHITE);
  drawTitle("TRANSMITTING...");
  oled.setCursor(2, FIRST_ROW_Y + ROW_H);
  oled.print("Sending IR signal");
  oled.display();
}

void drawReceiverError(const char *message, int sel) {
  oled.clearDisplay();
  oled.setTextSize(1);
  oled.setTextColor(SSD1306_WHITE);
  drawTitle("DECODE ERROR");
  oled.setCursor(2, FIRST_ROW_Y);
  oled.print(message);
  oled.setCursor(2, FIRST_ROW_Y + ROW_H);
  oled.print("Try again or cancel");
  drawButtons("Retry", "Cancel", sel);
  oled.display();
}

void drawError(const char *line1, const char *line2) {
  oled.clearDisplay();
  oled.setTextSize(1);
  oled.setTextColor(SSD1306_WHITE);
  oled.setCursor(0, 0);
  oled.println("ERROR");
  oled.drawFastHLine(0, 10, OLED_WIDTH, SSD1306_WHITE);
  oled.setCursor(0, 16);
  oled.println(line1);
  if (line2) oled.println(line2);
  oled.display();
}

}  // namespace Display
