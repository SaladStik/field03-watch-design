#include "mips_gfx.h"

#include <string.h>

#include "mips_vm.h"

// gfx.asm hard-codes the page arithmetic (y/8*128) and the 1024-byte buffer.
static_assert(OLED_WIDTH == 128 && OLED_HEIGHT == 64, "asm/gfx.asm assumes a 128x64 panel");

namespace MipsGfx {

void clear() {
  uint32_t r;
  Mips::call("gfx_clear", {}, r);
}

void fillRect(int x, int y, int w, int h, uint8_t color) {
  uint32_t r;
  Mips::call("gfx_fill_rect", {(uint32_t)x, (uint32_t)y, (uint32_t)w, (uint32_t)h, color}, r);
}

void drawRect(int x, int y, int w, int h, uint8_t color) {
  uint32_t r;
  Mips::call("gfx_draw_rect", {(uint32_t)x, (uint32_t)y, (uint32_t)w, (uint32_t)h, color}, r);
}

int text(int x, int y, const char *s, int size, uint8_t color) {
  const uint32_t p = Mips::put(s, strlen(s) + 1);
  uint32_t newX = 0;
  if (!p || !Mips::call("gfx_text", {(uint32_t)x, (uint32_t)y, p, (uint32_t)size, color}, newX))
    return x + (int)strlen(s) * 6 * size;  // keep the layout moving even if drawing failed
  return (int)newX;
}

int fontText(int x, int y, const char *s, uint8_t color, const char *font) {
  uint32_t fontAddr = 0, newX = 0;
  if (!Mips::addressOf(font, fontAddr)) return x;
  const uint32_t p = Mips::put(s, strlen(s) + 1);
  if (!p || !Mips::call("gfx_font_text", {(uint32_t)x, (uint32_t)y, p, color, fontAddr}, newX)) return x;
  return (int)newX;
}

void whale(int x, int y, uint32_t tick) {
  uint32_t r;
  Mips::call("whale_draw", {(uint32_t)x, (uint32_t)y, tick}, r);
}

void loadFrame(int pct, const char *lines, size_t bytes, int count, int t) {
  const uint32_t p = Mips::put(lines, bytes);
  uint32_t r;
  if (p) Mips::call("load_frame", {(uint32_t)pct, p, (uint32_t)count, (uint32_t)t}, r);
}

void bootFrame(int t, const char *title, const char *status) {
  const uint32_t pTitle = Mips::put(title, strlen(title) + 1);
  const uint32_t pStatus = Mips::put(status, strlen(status) + 1);
  uint32_t r;
  if (pTitle && pStatus) Mips::call("boot_frame", {(uint32_t)t, pTitle, pStatus}, r);
}

void fxSave() {
  uint32_t r;
  Mips::call("fx_save", {}, r);
}

bool fxTransition(int k, const char *title) {
  const uint32_t p = Mips::put(title, strlen(title) + 1);
  uint32_t more = 0;
  return p && Mips::call("fx_transition", {(uint32_t)k, p}, more) && more;
}

bool fxPowerOff(int n) {
  uint32_t more = 0;
  return Mips::call("fx_power_off", {(uint32_t)n}, more) && more;
}

bool fxPowerOn(int n) {
  uint32_t more = 0;
  return Mips::call("fx_power_on", {(uint32_t)n}, more) && more;
}

void bitmap(int x, int y, const char *label, uint8_t color) {
  uint32_t addr, r;
  if (Mips::addressOf(label, addr)) Mips::call("gfx_bitmap", {(uint32_t)x, (uint32_t)y, addr, color}, r);
}

int bitmapWidth(const char *label) {
  uint32_t addr;
  uint8_t w = 0;
  if (Mips::addressOf(label, addr)) Mips::get(addr, &w, 1);
  return w;
}

void dottedHLine(int x, int y, int w, uint8_t color) {
  uint32_t r;
  Mips::call("gfx_dotted_hline", {(uint32_t)x, (uint32_t)y, (uint32_t)w, color}, r);
}

void copyFrame(uint8_t *dst) {
  uint32_t addr;
  if (Mips::addressOf("framebuffer", addr)) Mips::get(addr, dst, FRAME_BYTES);
  else memset(dst, 0, FRAME_BYTES);
}

}  // namespace MipsGfx
