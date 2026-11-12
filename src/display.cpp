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

void drawRow(int row, bool selected, const char *text, int width = OLED_WIDTH) {
  const int y = FIRST_ROW_Y + row * ROW_H;
  if (selected) {
    oled.fillRect(0, y - 2, width, ROW_H, SSD1306_WHITE);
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

void drawList(const char *title, const char *const *labels, int count, int selected, int top,
              const char *footer) {
  oled.clearDisplay();
  oled.setTextSize(1);
  oled.setTextColor(SSD1306_WHITE);
  drawTitle(title);

  const int rows = footer ? LIST_ROWS - 1 : LIST_ROWS;  // footer takes the last row
  const bool scrolls = count > rows;
  const int width = scrolls ? OLED_WIDTH - 7 : OLED_WIDTH;  // leave room for the scrollbar

  for (int r = 0; r < rows && top + r < count; r++) {
    drawRow(r, top + r == selected, labels[top + r], width);
  }

  if (scrolls) {
    const int trackY = FIRST_ROW_Y - 2;
    const int trackH = rows * ROW_H;
    int thumbH = trackH * rows / count;
    if (thumbH < 6) thumbH = 6;
    const int thumbY = trackY + (trackH - thumbH) * top / (count - rows);
    oled.drawFastVLine(OLED_WIDTH - 2, trackY, trackH, SSD1306_WHITE);
    oled.fillRect(OLED_WIDTH - 4, thumbY, 4, thumbH, SSD1306_WHITE);
  }

  if (footer) {
    oled.drawFastHLine(0, FIRST_ROW_Y + rows * ROW_H - 1, OLED_WIDTH, SSD1306_WHITE);
    oled.setCursor(2, FIRST_ROW_Y + rows * ROW_H + 3);
    oled.print(footer);
  }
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

void drawReceiverWaiting(const char *title, const char *line1, const char *line2) {
  oled.clearDisplay();
  oled.setTextSize(1);
  oled.setTextColor(SSD1306_WHITE);
  drawTitle(title);
  oled.setCursor(2, FIRST_ROW_Y);
  oled.print(line1);
  oled.setCursor(2, FIRST_ROW_Y + 2 * ROW_H);
  oled.print(line2);
  drawButtons("Cancel", nullptr, 0);
  oled.display();
}

void drawRawWaiting(const char *freqLine, const char *activityLine, const char *lastLine) {
  oled.clearDisplay();
  oled.setTextSize(1);
  oled.setTextColor(SSD1306_WHITE);
  drawTitle("RF RECEIVER");
  oled.setCursor(2, FIRST_ROW_Y);
  oled.print(freqLine);
  oled.setCursor(2, FIRST_ROW_Y + ROW_H);
  oled.print(activityLine);
  oled.setCursor(2, FIRST_ROW_Y + 2 * ROW_H);
  oled.print(lastLine);
  drawButtons("Cancel", nullptr, 0);
  oled.display();
}

void drawSignal(const char *title, const char *line1, const char *line2, const char *line3,
                const char *btnA, const char *btnB, int sel) {
  oled.clearDisplay();
  oled.setTextSize(1);
  oled.setTextColor(SSD1306_WHITE);
  drawTitle(title);
  oled.setCursor(2, FIRST_ROW_Y);
  oled.print(line1);
  oled.setCursor(2, FIRST_ROW_Y + ROW_H);
  oled.print(line2);
  oled.setCursor(2, FIRST_ROW_Y + 2 * ROW_H);
  oled.print(line3);
  drawButtons(btnA, btnB, sel);
  oled.display();
}

void drawTransmitting(const char *what) {
  oled.clearDisplay();
  oled.setTextSize(1);
  oled.setTextColor(SSD1306_WHITE);
  drawTitle("TRANSMITTING...");
  oled.setCursor(2, FIRST_ROW_Y + ROW_H);
  oled.print(what);
  oled.display();
}

void drawReceiverError(const char *message, const char *detail, int sel) {
  oled.clearDisplay();
  oled.setTextSize(1);
  oled.setTextColor(SSD1306_WHITE);
  drawTitle("RECEIVE ERROR");
  oled.setCursor(2, FIRST_ROW_Y);
  oled.print(message);
  oled.setCursor(2, FIRST_ROW_Y + ROW_H);
  oled.print(detail);
  drawButtons("Retry", "Cancel", sel);
  oled.display();
}

void drawEditor(const char *title, const char *value, const char *info, const char *button) {
  oled.clearDisplay();
  oled.setTextColor(SSD1306_WHITE);
  oled.setTextSize(1);
  drawTitle(title);
  oled.setTextSize(2);  // 12 px per character
  oled.setCursor((OLED_WIDTH - (int)strlen(value) * 12) / 2, FIRST_ROW_Y + 3);
  oled.print(value);
  oled.setTextSize(1);
  oled.setCursor((OLED_WIDTH - (int)strlen(info) * 6) / 2, FIRST_ROW_Y + 24);
  oled.print(info);
  drawButtons(button, nullptr, 0);
  oled.display();
}

void drawScanner(const char *title, float freqMHz, float rssiDbm, float progress, bool peakValid,
                 float peakFreqMHz, float peakRssiDbm, bool activity) {
  oled.clearDisplay();
  oled.setTextSize(1);
  oled.setTextColor(SSD1306_WHITE);
  drawTitle(title);

  char buf[28];
  snprintf(buf, sizeof(buf), "%.2f MHz %4.0f dBm", freqMHz, rssiDbm);
  oled.setCursor(2, 14);
  oled.print(buf);

  // Live strength bar: -110 dBm (empty) to -40 dBm (full).
  oled.drawRect(2, 24, OLED_WIDTH - 4, 9, SSD1306_WHITE);
  int fill = (int)((rssiDbm + 110.0f) / 70.0f * (OLED_WIDTH - 8));
  if (fill < 0) fill = 0;
  if (fill > OLED_WIDTH - 8) fill = OLED_WIDTH - 8;
  oled.fillRect(4, 26, fill, 5, SSD1306_WHITE);

  // Sweep progress through the band.
  int prog = (int)(progress * (OLED_WIDTH - 4));
  if (prog < 0) prog = 0;
  oled.drawFastHLine(2, 36, OLED_WIDTH - 4, SSD1306_WHITE);
  oled.fillRect(2, 35, prog, 3, SSD1306_WHITE);

  if (peakValid) snprintf(buf, sizeof(buf), "Peak %.2f %.0f dBm", peakFreqMHz, peakRssiDbm);
  else snprintf(buf, sizeof(buf), "Peak --");
  oled.setCursor(2, 41);
  oled.print(buf);

  oled.setCursor(2, 53);
  oled.print(activity ? "Activity: not decoded" : "Quiet (no activity)");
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
