#pragma once
#include <Arduino.h>

// Bluetooth LE (the ESP32's own radio, NimBLE stack). One mode at a time:
//   Scan   - listen for nearby devices; results land in BtDevices (bt_devices.h)
//   Remote - be a Bluetooth keyboard / media remote / mouse for a phone or computer (HID)
//   Link   - MIMIC Studio over Bluetooth: the same commands as USB (usb_link.h) over a
//            Nordic UART style service, so files, settings and the remote screen work wirelessly
// Starting a mode stops the one before. Off frees the radio and its memory.
namespace Bt {

enum class Mode : uint8_t { Off, Scan, Remote, Link };

constexpr const char *NAME = "MIMIC MK1";  // what phones and MIMIC Studio see

Mode mode();
bool startScan();
bool startRemote();
bool startLink();
void stop();

// Call every loop(): moves scan results into BtDevices and runs the mouse jiggler.
void update();

// A phone / computer is connected (Remote or Link).
bool connected();

// ---- Remote (HID). All do nothing unless connected.
void key(uint8_t usage, uint8_t modifiers = 0);  // press and release one key (HID usage id)
void type(const char *text);                      // US layout, printable ASCII and \n
void media(uint16_t usage);                       // consumer control: play/pause, volume ...
void mouseMove(int8_t dx, int8_t dy);
void setJiggler(bool on);                         // nudges the mouse every 30 s
bool jiggler();

// HID usage ids used by the remote screens.
constexpr uint8_t KEY_RIGHT = 0x4F, KEY_LEFT = 0x50, KEY_ESC = 0x29, KEY_ENTER = 0x28;
constexpr uint16_t MEDIA_PLAY_PAUSE = 0xCD, MEDIA_NEXT = 0xB5, MEDIA_PREV = 0xB6,
                   MEDIA_VOL_UP = 0xE9, MEDIA_VOL_DOWN = 0xEA;

// Forgets every paired phone / computer.
void unpairAll();

// ---- Link: bytes from MIMIC Studio (-1 when none waiting) and back to it.
int linkRead();
void linkWrite(const char *data, size_t n);

}  // namespace Bt
