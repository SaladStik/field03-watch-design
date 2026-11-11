#include "ui.h"

#include "config.h"
#include "display.h"
#include "ir_receiver.h"
#include "ir_transmitter.h"
#include "signal_store.h"

namespace {

enum class Screen : uint8_t {
  Menu,
  NoSignal,
  SlotDetails,   // saved signal; [Send] [Back]
  Transmitting,  // "TRANSMITTING..." (input ignored)
  TxError,       // cannot replay; [Back]
  RecWaiting,    // listening; [Cancel]
  RecDetected,   // got a signal; [Save] [Retry]
  RecError,      // undecodable frame; [Retry] [Cancel]
};

Screen gScreen = Screen::Menu;
int gSelected = 0;       // menu selection; kept when a sub-screen returns to the menu
int gButton = 0;         // highlighted button on two-button screens (0 = left, 1 = right)
int gDetailSlot = 0;
IrSignal gCaptured;      // most recent capture (RAM only)
const char *gErrorMsg = "";
char gErrorDetail[24] = "";
bool gTxSent = false;    // has the frame for the current Transmitting screen gone out?
uint32_t gTxDoneMs = 0;
bool gDirty = true;

void goTo(Screen s) {
  gScreen = s;
  gButton = 0;
  gDirty = true;
}

void startListening() {
  IrRx::start();
  goTo(Screen::RecWaiting);
}

void leaveRecording() {
  IrRx::stop();
  goTo(Screen::Menu);  // gSelected untouched
}

void onMenuSelect() {
  if (gSelected == NUM_SLOTS) {
    Serial.println("[ui] New Recording");
    startListening();
  } else if (SignalStore::used(gSelected)) {
    gDetailSlot = gSelected;
    Serial.printf("[ui] Slot %d details\n", gSelected + 1);
    goTo(Screen::SlotDetails);
  } else {
    Serial.printf("[ui] Slot %d empty\n", gSelected + 1);
    goTo(Screen::NoSignal);
  }
}

void toggleButton() {
  gButton ^= 1;
  gDirty = true;
}

void showTxError(const char *msg, const char *detail) {
  gErrorMsg = msg;
  snprintf(gErrorDetail, sizeof(gErrorDetail), "%s", detail);
  Serial.printf("[ui] cannot transmit: %s (%s)\n", msg, detail);
  goTo(Screen::TxError);
}

// Send pressed on the details screen: validate, then switch to the Transmitting screen.
// The frame itself goes out from update() on the next loop, after the screen has drawn.
void requestSend() {
  const IrSignal *s = SignalStore::get(gDetailSlot);
  const char *reason = "No valid signal";
  if (!s) {
    showTxError(reason, "Slot is empty");
    return;
  }
  if (!IrTx::canReplay(*s, reason)) {
    showTxError(reason, s->protocolName);
    return;
  }
  gTxSent = false;
  goTo(Screen::Transmitting);
}

void updateTransmit() {
  if (!gTxSent) {
    const IrSignal *s = SignalStore::get(gDetailSlot);
    const bool ok = s && IrTx::send(*s);  // blocks ~70-110 ms for one NEC frame
    gTxSent = true;
    gTxDoneMs = millis();
    if (!ok) showTxError("Send failed", s ? s->protocolName : "?");
    return;
  }
  if (millis() - gTxDoneMs >= TX_SCREEN_MIN_MS) goTo(Screen::SlotDetails);
}

}  // namespace

namespace Ui {

void invalidate() { gDirty = true; }

void update() {
  if (gScreen == Screen::Transmitting) {
    updateTransmit();
    return;
  }
  if (gScreen != Screen::RecWaiting) return;

  const char *err = "";
  switch (IrRx::poll(gCaptured, err)) {
    case IrRx::Status::Signal:
      IrRx::stop();  // one frame per recording: later repeats can't make a second one
      goTo(Screen::RecDetected);
      break;
    case IrRx::Status::Error:
      IrRx::stop();
      gErrorMsg = err;
      goTo(Screen::RecError);
      break;
    case IrRx::Status::None:
      break;
  }
}

void handle(Controls::Event e) {
  using Controls::Event;
  if (e == Event::None) return;
  const bool rotate = (e == Event::Up || e == Event::Down);

  switch (gScreen) {
    case Screen::Menu:
      if (rotate) {
        const int step = (e == Event::Down) ? 1 : -1;
        gSelected = (gSelected + step + MENU_ITEMS) % MENU_ITEMS;  // wraps both ways
        Serial.printf("[ui] selected %d\n", gSelected);
        gDirty = true;
      } else {
        onMenuSelect();
      }
      break;

    case Screen::NoSignal:
    case Screen::TxError:
      if (e == Event::Press) {
        Serial.println("[ui] back");
        goTo(gScreen == Screen::TxError ? Screen::SlotDetails : Screen::Menu);
      }
      break;

    case Screen::SlotDetails:
      if (rotate) {
        toggleButton();
      } else if (gButton == 0) {  // Send
        requestSend();
      } else {  // Back
        Serial.println("[ui] back");
        goTo(Screen::Menu);
      }
      break;

    case Screen::Transmitting:
      break;  // ignore everything until the frame is out: a held button can't re-send

    case Screen::RecWaiting:  // only item: Cancel
      if (e == Event::Press) {
        Serial.println("[ui] recording cancelled");
        leaveRecording();
      }
      break;

    case Screen::RecDetected:
      if (rotate) {
        toggleButton();
      } else if (gButton == 0) {  // Save
        const int slot = SignalStore::save(gCaptured);
        Serial.printf("[ui] saved to slot %d (RAM only)\n", slot + 1);
        gSelected = slot;  // land the cursor on the new recording
        goTo(Screen::Menu);
      } else {  // Retry
        Serial.println("[ui] retry");
        startListening();
      }
      break;

    case Screen::RecError:
      if (rotate) {
        toggleButton();
      } else if (gButton == 0) {  // Retry
        Serial.println("[ui] retry");
        startListening();
      } else {  // Cancel
        Serial.println("[ui] recording cancelled");
        leaveRecording();
      }
      break;
  }
}

void render() {
  if (!gDirty) return;
  gDirty = false;

  char t[16];
  switch (gScreen) {
    case Screen::Menu: {
      bool used[NUM_SLOTS];
      for (int i = 0; i < NUM_SLOTS; i++) used[i] = SignalStore::used(i);
      Display::drawMenu(gSelected, used);
      break;
    }
    case Screen::NoSignal:
      snprintf(t, sizeof(t), "SLOT %d", gSelected + 1);
      Display::drawInfo(t, "No signal saved");
      break;
    case Screen::SlotDetails: {
      const IrSignal *s = SignalStore::get(gDetailSlot);
      Display::drawSignal("IR SIGNAL", s ? s->protocolName : "?", s ? s->address : 0,
                          s ? s->command : 0, "Send", "Back", gButton);
      break;
    }
    case Screen::Transmitting:
      Display::drawTransmitting();
      break;
    case Screen::TxError:
      Display::drawInfo("CANNOT REPLAY", gErrorMsg, gErrorDetail);
      break;
    case Screen::RecWaiting:
      Display::drawReceiverWaiting();
      break;
    case Screen::RecDetected:
      Display::drawSignal("SIGNAL DETECTED", gCaptured.protocolName, gCaptured.address,
                          gCaptured.command, "Save", "Retry", gButton);
      break;
    case Screen::RecError:
      Display::drawReceiverError(gErrorMsg, gButton);
      break;
  }
}

}  // namespace Ui
