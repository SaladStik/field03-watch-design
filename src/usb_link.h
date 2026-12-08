#pragma once
#include "controls.h"

// File transfer over the USB serial port, for tools/mimic_files.py (export / import of saved
// slots). Lines from the PC start with '#'; replies start with '#' too, so they can be picked
// out of the ordinary log output:
//
//   #hello              -> #mimic <format> <slots> <firmware version> <battery %, -1 = none>
//   #ls                 -> #f <name> <bytes> <detail>\t<slot name>  (one per saved slot), #end
//                          e.g. "#f ir1 1560 NEC 0x10\tLiving TV"
//   #get <name>         -> #d <hex>  (64 bytes per line) ... #end   | #err <why>
//   #put <name> <bytes> -> #k, then each "#d <hex>" -> #k, then "#end" -> #ok | #err <why>
//   #del <name>         -> #ok
//   #ren <name> <text>  -> #ok | #err <why>   (renames a saved slot)
//   #screen             -> #d <hex> x16 (the 1024-byte frame, Display::frame layout), #end
//                          | #same (unchanged since the last #screen) | #off (screen asleep)
//   #cfg                -> #c <key> <value> lines (current settings), #o <key> <choices> lines, #end
//   #set <key> <value>  -> #ok | #err <why>. Keys: band freq mod rate bw power rxmode (RF, saved),
//                          zone, time HH:MM, wifi <ssid>\t<password> (join + sync + save), sync, forget
//   #wscan, then #wlist -> #busy | #w <rssi> <open 0/1> <ssid> lines, #end   (Wi-Fi networks)
//   #key <u|d|p|r|t>    -> #ok   (rotate up / down, press, Receive, Transmit: as if pressed)
//
// <name> is ir1..ir5, rf1..rf5 or nfc1..nfc5. Files are checked (slot_files.h) before anything
// is written. The per-line #k keeps the PC from overrunning the ESP32's serial input buffer.
namespace UsbLink {

// Reads whatever arrived on Serial and answers complete commands. Call every loop().
// Returns true if saved slots changed (an import or delete), so the stores were reloaded.
bool poll();

// A button pressed from the PC (#key), or Event::None. Call where the controls are read.
Controls::Event remoteKey();

}  // namespace UsbLink
