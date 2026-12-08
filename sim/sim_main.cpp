// Desktop simulator: runs the firmware's setup()/loop() and shows the 128x64 OLED in a window.
//
//   ./flipper_sim                         interactive window
//   ./flipper_sim --keys "pdp1" --shot out.bmp   headless: replay keys, save the final screen
//   ./flipper_sim --frames out/f_ --shot x.bmp   headless, also saving every frame sent (f_000.bmp...)
//
// Keys (window) / script letters (--keys):
//   Up/Left, wheel up    u   encoder counter-clockwise (moves up)
//   Down/Right, wheel dn d   encoder clockwise (moves down)
//   Enter / Space        p   encoder press
//   R                    r   Receive button
//   T                    t   Transmit button
//   1                    1   IR remote signal arrives (while recording IR)
//   2                    2   RF test packet arrives (RF receive, Packet Mode)
//   3                    3   OOK remote arrives (RF receive, Raw OOK Mode)
//   4                    4   OOK noise burst (should be rejected)
//   S                        save screenshot.bmp
//   F                        toggle fullscreen (or start with --fullscreen)
//   Esc                      leave fullscreen, then quit
//                        w   (script) wait 0.5 s
#include <SDL.h>
#include <string.h>

#include <Arduino.h>

#include "sim.h"

void setup();
void loop();

namespace {
uint8_t gFrame[Sim::W * Sim::H];
SDL_Renderer *gRen = nullptr;  // set while the window is open
SDL_Texture *gTex = nullptr;
const char *gFramesPrefix = nullptr;  // --frames: save every frame the firmware sends
int gFrameNo = 0;
constexpr int SCALE = 6;
// The ELEGOO 0.96 in panel is monochrome with fixed colours: a yellow strip over its first 16
// rows, blue below. ARGB.
constexpr uint32_t YELLOW = 0xFFFFD21A, BLUE = 0xFF3CBEFF, OFF = 0xFF05080C;
constexpr int YELLOW_ROWS = 16;
bool gFlipped = false;  // the picture is drawn rotated 180 degrees on the panel

uint32_t colorAt(int i) {
  if (!gFrame[i]) return OFF;
  const int y = i / Sim::W;
  return (gFlipped ? y >= Sim::H - YELLOW_ROWS : y < YELLOW_ROWS) ? YELLOW : BLUE;
}

bool saveBmp(const char *path);

// Pushes the current frame to the window right away, so animations that block inside the
// firmware (the boot screen in setup()) are visible too.
void present() {
  if (!gRen) return;
  uint32_t px[Sim::W * Sim::H];
  for (int i = 0; i < Sim::W * Sim::H; i++) px[i] = colorAt(i);
  SDL_UpdateTexture(gTex, nullptr, px, Sim::W * 4);
  SDL_RenderClear(gRen);
  SDL_RenderCopy(gRen, gTex, nullptr, nullptr);
  SDL_RenderPresent(gRen);
  SDL_PumpEvents();  // keeps the window responsive during long blocking stretches
}

bool saveBmp(const char *path) {
  constexpr int S = 4;
  // 24-bit, no alpha: the most widely readable BMP flavour.
  SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, Sim::W * S, Sim::H * S, 24, SDL_PIXELFORMAT_RGB24);
  if (!s) return false;
  for (int y = 0; y < Sim::H * S; y++) {
    uint8_t *row = (uint8_t *)s->pixels + y * s->pitch;
    for (int x = 0; x < Sim::W * S; x++) {
      const uint32_t c = colorAt((y / S) * Sim::W + x / S);
      row[3 * x] = c >> 16;
      row[3 * x + 1] = c >> 8;
      row[3 * x + 2] = c;
    }
  }
  const bool ok = SDL_SaveBMP(s, path) == 0;
  SDL_FreeSurface(s);
  if (!gFramesPrefix || !ok) printf("[sim] screenshot %s %s\n", ok ? "saved to" : "FAILED:", path);
  return ok;
}

// Runs loop() for `ms` of wall time (loop() is non-blocking).
void runFor(uint32_t ms) {
  const uint32_t end = millis() + ms;
  do {
    loop();
    SDL_Delay(1);
  } while (millis() < end);
}

bool scriptKey(char k) {
  switch (k) {
    case 'u': Sim::pushEvent(Controls::Event::Up); return true;
    case 'd': Sim::pushEvent(Controls::Event::Down); return true;
    case 'p': Sim::pushEvent(Controls::Event::Press); return true;
    case 'r': Sim::pushEvent(Controls::Event::RxButton); return true;
    case 't': Sim::pushEvent(Controls::Event::TxButton); return true;
    case '1': Sim::injectIr(); return true;
    case '2': Sim::injectRfPacket(); return true;
    case '3': Sim::injectOok(); return true;
    case '4': Sim::injectNoise(); return true;
    case '5': Sim::injectNfc(); return true;
    case 'w': runFor(500); return true;
    case ' ': return true;
  }
  return false;
}

int headless(const char *keys, const char *shot) {
  setup();
  runFor(100);
  for (const char *k = keys; *k; k++) {
    if (!scriptKey(*k)) {
      fprintf(stderr, "unknown script key '%c'\n", *k);
      return 2;
    }
    runFor(80);
  }
  runFor(100);
  return shot && !saveBmp(shot) ? 1 : 0;
}

int interactive(bool fullscreen) {
  if (SDL_Init(SDL_INIT_VIDEO) != 0) {
    fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
    return 1;
  }
  SDL_Window *win = SDL_CreateWindow("MIMIC MK1 (sim)", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                     Sim::W * SCALE, Sim::H * SCALE,
                                     SDL_WINDOW_RESIZABLE | (fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0));
  SDL_Renderer *ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_PRESENTVSYNC);
  SDL_Texture *tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, Sim::W, Sim::H);
  if (!win || !ren || !tex) {
    fprintf(stderr, "SDL: %s\n", SDL_GetError());
    return 1;
  }
  gRen = ren;
  gTex = tex;
  SDL_RenderSetLogicalSize(ren, Sim::W, Sim::H);
  SDL_RenderSetIntegerScale(ren, SDL_TRUE);
  puts("[sim] arrows/wheel rotate, Enter press, R/T buttons, 1 IR, 2 RF packet, 3 OOK, 4 noise, 5 NFC card, S screenshot,"
       " F fullscreen, Esc quit");

  setup();
  for (bool running = true; running;) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
      if (e.type == SDL_QUIT) running = false;
      if (e.type == SDL_MOUSEWHEEL && e.wheel.y) scriptKey(e.wheel.y > 0 ? 'u' : 'd');
      if (e.type != SDL_KEYDOWN) continue;
      switch (e.key.keysym.sym) {
        case SDLK_ESCAPE:  // leaves fullscreen first, so one stray press doesn't quit
          if (SDL_GetWindowFlags(win) & SDL_WINDOW_FULLSCREEN_DESKTOP) SDL_SetWindowFullscreen(win, 0);
          else running = false;
          break;
        case SDLK_f:
          SDL_SetWindowFullscreen(win, (SDL_GetWindowFlags(win) & SDL_WINDOW_FULLSCREEN_DESKTOP)
                                           ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP);
          break;
        case SDLK_UP: case SDLK_LEFT: scriptKey('u'); break;
        case SDLK_DOWN: case SDLK_RIGHT: scriptKey('d'); break;
        case SDLK_RETURN: case SDLK_SPACE: scriptKey('p'); break;
        case SDLK_r: scriptKey('r'); break;
        case SDLK_t: scriptKey('t'); break;
        case SDLK_1: scriptKey('1'); break;
        case SDLK_2: scriptKey('2'); break;
        case SDLK_3: scriptKey('3'); break;
        case SDLK_4: scriptKey('4'); break;
        case SDLK_5: scriptKey('5'); break;
        case SDLK_s: saveBmp("screenshot.bmp"); break;
      }
    }
    loop();
    present();
    SDL_Delay(1);  // vsync alone doesn't pace a hidden/occluded window on macOS: don't spin a core
  }
  gRen = nullptr;
  SDL_Quit();
  return 0;
}
}  // namespace

void Sim::setFlipped(bool flipped) { gFlipped = flipped; }

void Sim::showFrame(const uint8_t *px) {
  memcpy(gFrame, px, sizeof(gFrame));
  present();
  if (gFramesPrefix) {
    char path[512];
    snprintf(path, sizeof(path), "%s%03d.bmp", gFramesPrefix, gFrameNo++);
    saveBmp(path);
  }
}

int main(int argc, char **argv) {
  const char *keys = nullptr, *shot = nullptr;
  bool fullscreen = false;
  for (int i = 1; i < argc; i++) {
    if (!strcmp(argv[i], "--fullscreen")) fullscreen = true;
  }
  for (int i = 1; i + 1 < argc; i += 2) {
    if (!strcmp(argv[i], "--fullscreen")) {
      i--;  // a flag, not a pair
      continue;
    }
    if (!strcmp(argv[i], "--keys")) keys = argv[i + 1];
    else if (!strcmp(argv[i], "--shot")) shot = argv[i + 1];
    else if (!strcmp(argv[i], "--frames")) gFramesPrefix = argv[i + 1];
  }
  setvbuf(stdout, nullptr, _IOLBF, 0);
  if (keys || shot || gFramesPrefix) return headless(keys ? keys : "", shot);
  return interactive(fullscreen);
}
