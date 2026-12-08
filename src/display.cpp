#include "display.h"

#include <Adafruit_SSD1306.h>
#include <Wire.h>

#include "config.h"
#include "mips_gfx.h"

namespace {

// The Adafruit driver only initialises the panel and sends finished frames over I2C.
Adafruit_SSD1306 panel(OLED_WIDTH, OLED_HEIGHT, &Wire, -1);

// The drawing calls the screens below use (same names as Adafruit GFX), but every pixel is
// drawn by MIPS assembly (asm/gfx.asm) running in the emulator. Only the text cursor lives here.
struct Canvas {
  int cursorX = 0, cursorY = 0, textSize = 1;
  uint8_t textColor = SSD1306_WHITE;

  void clearDisplay() { MipsGfx::clear(); }
  void setTextSize(int s) { textSize = s; }
  void setTextColor(uint8_t c) { textColor = c; }
  void setCursor(int x, int y) {
    cursorX = x;
    cursorY = y;
  }
  void print(const char *s) { cursorX = MipsGfx::text(cursorX, cursorY, s, textSize, textColor); }
  void println(const char *s) {
    print(s);
    cursorX = 0;
    cursorY += 8 * textSize;
  }
  void fillRect(int x, int y, int w, int h, uint8_t c) { MipsGfx::fillRect(x, y, w, h, c); }
  void drawRect(int x, int y, int w, int h, uint8_t c) { MipsGfx::drawRect(x, y, w, h, c); }
  void drawFastHLine(int x, int y, int w, uint8_t c) { MipsGfx::fillRect(x, y, w, 1, c); }
  void drawFastVLine(int x, int y, int h, uint8_t c) { MipsGfx::fillRect(x, y, 1, h, c); }
  // Copies the MIPS framebuffer (already in SSD1306 layout) into the driver and sends it. If a
  // transition is pending (after the boot splash), the new frame arrives via the warp + CRT
  // power-on transition instead.
  void display() {
    if (pending != Effect::None) {
      const Effect e = pending;
      pending = Effect::None;
      MipsGfx::fxSave();
      play([e](int k) { return e == Effect::Boot ? MipsGfx::fxTransition(k, FW_TITLE) : MipsGfx::fxPowerOn(k); });
      return;  // the last frame drawn is exactly the new screen
    }
    push();
  }
  // Pushes frames from `frame(k)` (k = 0, 1, 2...) at BOOT_FRAME_MS until it returns false.
  template <typename F>
  void play(F frame) {
    const uint32_t start = millis();
    for (int k = 0; frame(k); k++) {
      push();
      while (millis() - start < (uint32_t)(k + 1) * BOOT_FRAME_MS) delay(1);
    }
  }
  void push() {
    MipsGfx::copyFrame(panel.getBuffer());
    panel.display();
    frames++;
  }
  uint32_t frames = 0;  // counts pushes, so the USB screen mirror only sends changes
  bool off = false;     // panel switched off by screen sleep
  // Effect for the next display(): the boot warp, or the CRT switch-on after a screen sleep.
  enum class Effect : uint8_t { None, Boot, PowerOn };
  Effect pending = Effect::None;
};

Canvas oled;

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
void drawButtons(const char *a, const char *b, int sel, const char *c = nullptr) {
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
  } else if (c) {  // three: 42 px each with 1 px gaps
    button(0, 42, a, sel == 0);
    button(43, 42, b, sel == 1);
    button(86, 42, c, sel == 2);
  } else {
    button(0, OLED_WIDTH / 2 - 1, a, sel == 0);
    button(OLED_WIDTH / 2 + 1, OLED_WIDTH / 2 - 1, b, sel == 1);
  }
}

// Tab row in the bold display font (y = 44) with the selected tab inverted. Tabs equal to
// Display::ICON_GEAR / ICON_MENU are drawn as the gear / hamburger icon.
void drawTabs(const char *const *tabs, int count, int selected) {
  int x = 5;
  for (int i = 0; i < count; i++) {
    int end;
    const char *icon = !strcmp(tabs[i], Display::ICON_GEAR) ? "icon_gear"
                       : !strcmp(tabs[i], Display::ICON_MENU) ? "icon_menu" : nullptr;
    if (icon) {
      MipsGfx::bitmap(x, 43, icon, SSD1306_WHITE);
      end = x + MipsGfx::bitmapWidth(icon) + 2;
    } else {
      end = MipsGfx::fontText(x, 44, tabs[i], SSD1306_WHITE, MipsGfx::FONT_TITLE);  // incl. 2 px gap
    }
    if (i == selected) oled.fillRect(x - 3, 42, end - x + 3, 11, SSD1306_INVERSE);
    x = end + 8;
  }
}

// Seconds-bar style rule at y = 40 from x0, w wide: solid up to num/den, dotted after, with a
// small bright head. den = 0 draws it all dotted.
void drawProgressRule(int x0, int w, uint32_t num, uint32_t den) {
  const int done = den ? (int)((uint64_t)w * (num > den ? den : num) / den) : 0;
  oled.fillRect(x0, 40, done, 1, SSD1306_WHITE);
  MipsGfx::dottedHLine(x0 + done, 40, w - done, SSD1306_WHITE);
  if (den) oled.fillRect(x0 + done - 2, 39, 2, 3, SSD1306_WHITE);
}

}  // namespace

namespace Display {

bool begin() {
  // Bus recovery: a part reset mid-transfer (the PN532 survives an ESP32 restart) can be left
  // holding SDA low, which hides every device. Clocking SCL until it lets go frees it.
  pinMode(PIN_SDA, INPUT_PULLUP);
  pinMode(PIN_SCL, OUTPUT_OPEN_DRAIN);
  for (int i = 0; i < 18 && digitalRead(PIN_SDA) == LOW; i++) {
    digitalWrite(PIN_SCL, LOW);
    delayMicroseconds(5);
    digitalWrite(PIN_SCL, HIGH);
    delayMicroseconds(5);
  }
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

  if (!panel.begin(SSD1306_SWITCHCAPVCC, addr)) {
    Serial.printf("[oled] SSD1306 init failed at 0x%02X\n", addr);
    return false;
  }
  Serial.printf("[oled] SSD1306 ready at 0x%02X\n", addr);

  oled.setTextSize(1);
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

void loadStep(int index, int total, const char *name, const char *result) {
  // Lines packed back to back, each 0-terminated (the layout load_frame expects).
  static char lines[16 * 22];
  static size_t used = 0;
  static int count = 0, pct = 0, t = 0;
  if (index == 0) used = count = pct = 0;

  char line[22];  // 21 columns: name, dot leader, result right-aligned
  const int dots = 21 - (int)strlen(name) - (int)strlen(result);
  snprintf(line, sizeof(line), "%s%.*s%s", name, dots > 0 ? dots : 0, ".....................", result);
  if (used + strlen(line) + 1 <= sizeof(lines)) {
    memcpy(lines + used, line, strlen(line) + 1);
    used += strlen(line) + 1;
    count++;
  }

  const int target = (index + 1) * 100 / total;
  for (int f = 1; f <= LOAD_STEP_FRAMES; f++) {
    const uint32_t frameStart = millis();
    const int p = pct + (target - pct) * f / LOAD_STEP_FRAMES;
    MipsGfx::loadFrame(p, lines, used, count, t++);
    oled.display();
    while (millis() - frameStart < BOOT_FRAME_MS) delay(1);
  }
  pct = target;
}

void powerOff() {
  MipsGfx::fxSave();  // the screen currently shown
  oled.play([](int n) { return MipsGfx::fxPowerOff(n); });
  panel.ssd1306_command(SSD1306_DISPLAYOFF);
  oled.off = true;
}

void powerOn() {
  panel.ssd1306_command(SSD1306_DISPLAYON);
  oled.off = false;
  oled.pending = Canvas::Effect::PowerOn;
}

const uint8_t *frame(uint32_t &count, bool &off) {
  count = oled.frames;
  off = oled.off;
  return panel.getBuffer();
}

void playBoot(const char *title, const char *status) {
  const uint32_t start = millis();
  for (int t = 0; t < BOOT_FRAMES; t++) {
    MipsGfx::bootFrame(t, title, status);
    oled.display();
    while (millis() - start < (uint32_t)(t + 1) * BOOT_FRAME_MS) delay(1);  // steady frame rate
  }
  delay(BOOT_HOLD_MS);
  oled.pending = Canvas::Effect::Boot;  // the next screen drawn warps in (fx_transition)
}

void drawHome(const char *title, const char *clock, int second, const char *const *tabs, int count,
              int selected, const char *prompt, uint32_t tick, int battery, bool bt, char ampm) {
  using namespace MipsGfx;
  oled.clearDisplay();
  fontText(2, 1, title, SSD1306_WHITE, FONT_RETRO);  // 11 px 80s logo


  // Clock (24 px striped digits) with the colon blinking once a second. A hidden colon is drawn
  // black rather than skipped, so the minutes never shift.
  char hh[3] = {clock[0], clock[1], 0};
  int x = fontText(2, 14, hh, SSD1306_WHITE, FONT_BIG);
  x = fontText(x, 14, ":", second % 2 ? SSD1306_BLACK : SSD1306_WHITE, FONT_BIG);
  x = fontText(x, 14, clock + 3, SSD1306_WHITE, FONT_BIG);
  if (ampm) {  // 12-hour mode: A or P tucked against the bottom of the minutes
    const char s[2] = {ampm, 0};
    fontText(x + 1, 31, s, SSD1306_WHITE, FONT_TITLE);
  }

  // Seconds bar in place of the rule, stopping just short of the whale's jacket.
  drawProgressRule(2, WHALE_X + 5 - 2, second + 1, 60);

  // Battery gauge top right, in the gap between the title and the whale's spout (x 112+):
  // a 9 x 5 cell with a nub, filled to the charge level.
  if (battery >= 0) {
    constexpr int bx = 100, by = 1;
    drawRect(bx, by, 9, 5, SSD1306_WHITE);
    fillRect(bx + 9, by + 1, 1, 3, SSD1306_WHITE);
    fillRect(bx + 1, by + 1, (battery * 7 + 50) / 100, 3, SSD1306_WHITE);
  }
  if (bt) MipsGfx::bitmap(93, 0, "icon_bt", SSD1306_WHITE);  // Bluetooth on, left of the battery

  MipsGfx::whale(WHALE_X, WHALE_Y, tick);
  drawTabs(tabs, count, selected);

  // Prompt with a blinking block cursor, like the boot screen's status line.
  x = fontText(2, 56, prompt, SSD1306_WHITE, FONT_TITLE);
  if ((tick / 5) % 2 == 0) oled.fillRect(x, 56, 5, 7, SSD1306_WHITE);
  oled.display();
}

void drawChrono(const char *title, const char *big, const char *small, uint32_t barNum, uint32_t barDen,
                const char *const *tabs, int count, int selected, const char *hint, bool flash) {
  using namespace MipsGfx;
  oled.clearDisplay();
  fontText(2, 1, title, SSD1306_WHITE, FONT_TITLE);
  const int x = fontText(2, 13, big, SSD1306_WHITE, FONT_BIG);
  if (small[0]) fontText(x, 30, small, SSD1306_WHITE, FONT_TITLE);  // sits on the digits' baseline
  drawProgressRule(2, OLED_WIDTH - 4, barNum, barDen);
  drawTabs(tabs, count, selected);
  fontText(2, 56, hint, SSD1306_WHITE, FONT_TITLE);
  if (flash) oled.fillRect(0, 0, OLED_WIDTH, OLED_HEIGHT, SSD1306_INVERSE);
  oled.display();
}

void drawKeyboard(const char *title, const char *text, const char *keys, const char *const *special,
                  int sel, bool cursorOn) {
  oled.clearDisplay();
  oled.setTextSize(1);
  oled.setTextColor(SSD1306_WHITE);
  drawTitle(title);
  // Text so far: the last 20 characters, then a blinking underline cursor.
  const size_t len = strlen(text);
  const char *tail = len > 20 ? text + len - 20 : text;
  oled.setCursor(2, 13);
  oled.print(tail);
  if (cursorOn) oled.fillRect(2 + (int)strlen(tail) * 6, 20, 5, 1, SSD1306_WHITE);
  // 4 rows of 10 character keys (12 px cells), then the special-key row.
  for (int i = 0; i < 40; i++) {
    const int x = 4 + (i % 10) * 12, y = 23 + (i / 10) * 8;
    const char c[2] = {keys[i], 0};
    oled.setCursor(x + 3, y);
    oled.print(c);
    if (i == sel) oled.fillRect(x, y - 1, 11, 9, SSD1306_INVERSE);
  }
  static const int kWidths[5] = {25, 25, 28, 25, 25};
  int x = 0;
  for (int i = 0; i < 5; i++) {
    oled.setCursor(x + (kWidths[i] - (int)strlen(special[i]) * 6) / 2 + 1, 55);
    oled.print(special[i]);
    if (40 + i == sel) oled.fillRect(x, 54, kWidths[i] - 1, 9, SSD1306_INVERSE);
    x += kWidths[i];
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
                const char *btnA, const char *btnB, int sel, const char *btnC) {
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
  drawButtons(btnA, btnB, sel, btnC);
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
