#pragma once
#include <stddef.h>
#include <stdint.h>

#include "config.h"

// C++ front end for asm/gfx.asm: every pixel is drawn by MIPS code in the emulator, into a
// framebuffer in emulator memory laid out like the SSD1306's RAM (OLED_H/8 pages of OLED_W
// bytes, bit y%8 of byte x + (y/8)*OLED_W). Colours: 0 off, 1 on, 2 invert.
namespace MipsGfx {

constexpr int FRAME_BYTES = OLED_WIDTH * OLED_HEIGHT / 8;

void clear();
void fillRect(int x, int y, int w, int h, uint8_t color);
void drawRect(int x, int y, int w, int h, uint8_t color);
// Draws `text` on one line with the 5x7 font scaled by `size`; returns the x after it.
int text(int x, int y, const char *text, int size, uint8_t color);

// Fonts for fontText(): labels of font tables in asm/ (made by tools/make_fonts.py).
constexpr const char *FONT_BIG = "bigfont";       // 24 px clock digits '0'-'9' and ':'
constexpr const char *FONT_TITLE = "font_title";  // bold wide display font, 7 px, ' '-'Z'
constexpr const char *FONT_RETRO = "font_retro";  // 80s slanted, striped logo font, 11 px, ' '-'Z'

// Draws `text` in one of those fonts (characters it lacks are skipped); returns the x after it.
int fontText(int x, int y, const char *text, uint8_t color, const char *font);

// A 1-bit bitmap from asm/ (e.g. "icon_gear") with its top-left at (x, y); only set bits drawn.
void bitmap(int x, int y, const char *label, uint8_t color);
// Its width (0 if there is no such bitmap).
int bitmapWidth(const char *label);

// Every other pixel of a horizontal line (on even columns).
void dottedHLine(int x, int y, int w, uint8_t color);

// The home-screen whale (asm/whale.asm) with his canvas' top-left at (x, y), at animation `tick`.
void whale(int x, int y, uint32_t tick);

// Loading screen (load_frame in asm/boot.asm): `count` 0-terminated lines packed into `lines`
// (`bytes` long), a progress bar at `pct` (0-100); `t` animates the bar's stripes.
void loadFrame(int pct, const char *lines, size_t bytes, int count, int t);

// Draws frame `t` (0, 1, 2...) of the boot animation (asm/boot.asm).
void bootFrame(int t, const char *title, const char *status);

// Boot -> main menu transition (fx_* in asm/boot.asm): fxSave() keeps the new screen, then
// fxTransition(k, title) for k = 0, 1, 2... draws each frame until it returns false.
void fxSave();
bool fxTransition(int k, const char *title);

// Screen sleep (asm/boot.asm): after fxSave(), fxPowerOff(n) / fxPowerOn(n) for n = 0, 1, 2...
// draw the CRT switch-off / switch-on of the saved screen until they return false.
bool fxPowerOff(int n);
bool fxPowerOn(int n);

// Copies the finished framebuffer out of emulator memory.
void copyFrame(uint8_t *dst);

}  // namespace MipsGfx
