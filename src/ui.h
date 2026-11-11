#pragma once
#include "controls.h"

// Screen state machine: turns input events into screen changes and draws only when needed.
namespace Ui {

// Marks the screen dirty so the next render() redraws (call after the OLED comes up).
void invalidate();

// Non-blocking background work (polls the IR receiver while recording). Call every loop().
void update();

// Feeds one input event into the state machine.
void handle(Controls::Event e);

// Redraws if something changed since the last draw. Call every loop().
void render();

}  // namespace Ui
