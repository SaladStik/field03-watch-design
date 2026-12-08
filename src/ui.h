#pragma once
#include "controls.h"

// Screen state machine: turns input events into screen changes and draws only when needed.
namespace Ui {

// Marks the screen dirty so the next render() redraws (call after the OLED comes up).
void invalidate();

// Non-blocking background work (polls the IR receiver while recording, watches the timer).
// Call every loop(). Returns true when something needs the screen on (the timer went off).
bool update();

// True while the screen must not go to sleep (timer alarm, Wi-Fi sync in progress).
bool keepAwake();

// Saved slots changed underneath the UI (a USB import or delete): leaves any slot screen.
void storageChanged();

// Feeds one input event into the state machine.
void handle(Controls::Event e);

// Redraws if something changed since the last draw. Call every loop().
void render();

}  // namespace Ui
