#!/usr/bin/env python3
"""Export or import MIMIC MK1 saved slots (IR, RF and NFC recordings) over USB.

Plug the watch into the computer with the ESP32's USB port, then:

    python3 tools/mimic_files.py list
    python3 tools/mimic_files.py export my_backup      # every saved slot -> my_backup/ir1.mimic ...
    python3 tools/mimic_files.py import my_backup      # puts each file back into its slot
    python3 tools/mimic_files.py delete rf3

Files are named after their slot (ir1-ir5, rf1-rf5, nfc1-nfc5); rename a file to import it into a
different slot. The port is found automatically; pass --port /dev/cu.usbserial-0001 (or COM3) to
choose. Needs pyserial (pip install pyserial; PlatformIO already includes it).

The protocol is described in src/usb_link.h.
"""
import argparse
import os
import re
import time

NAME = re.compile(r"^(ir|rf|nfc)[1-5]$")
EXT = ".mimic"


SETTING_NAMES = {"band": "Band", "freq": "Frequency", "mod": "Modulation", "rate": "Data rate",
                 "bw": "Bandwidth", "power": "Transmit power", "rxmode": "Receive mode", "zone": "Time zone", "hour12": "Time format",
                 "time": "Time", "wifi": "Wi-Fi", "sync": "Sync", "forget": "Forget"}


class Link:
    """Talks to the watch over any stream with write(bytes) and readline() -> bytes
    (b"" on timeout). Lines not starting with '#' are the watch's log output and are skipped."""

    def __init__(self, stream):
        self.s = stream

    def send(self, line):
        self.s.write((line + "\n").encode())

    def reply(self, timeout=3.0):
        end = time.time() + timeout
        while time.time() < end:
            line = self.s.readline().decode(errors="replace").strip()
            if line.startswith("#"):
                return line
        raise TimeoutError("no reply from the watch")

    def hello(self, wait=15.0):
        """Waits for the watch (it may be rebooting or playing its boot animation). Returns
        {"version": "1.1.0", "battery": 83 (or None), "slots": 5}."""
        end = time.time() + wait
        while time.time() < end:
            self.send("#hello")
            try:
                r = self.reply(1.0)
                if r.startswith("#mimic"):
                    p = r.split() + ["?", "-1"]
                    battery = int(p[4]) if p[4].lstrip("-").isdigit() else -1
                    return {"slots": int(p[2]), "version": p[3], "battery": battery if battery >= 0 else None}
            except TimeoutError:
                pass
        raise SystemExit("The watch didn't answer. Is it plugged in and running the MIMIC firmware?")

    def ls(self):
        """{"ir1": {"bytes": 1560, "detail": "NEC 0x10", "name": "Living TV"}, ...}"""
        self.send("#ls")
        files = {}
        while True:
            r = self.reply()
            if r == "#end":
                return files
            head, _, name = r.partition("\t")
            parts = head.split(" ", 3)
            if parts[0] == "#f" and len(parts) >= 3:
                files[parts[1]] = {"bytes": int(parts[2]), "detail": parts[3] if len(parts) > 3 else "",
                                   "name": name}

    def get(self, name):
        self.send("#get " + name)
        data = bytearray()
        while True:
            r = self.reply()
            if r == "#end":
                return bytes(data)
            if r.startswith("#err"):
                raise RuntimeError(f"{name}: {r[5:]}")
            if r.startswith("#d "):
                data += bytes.fromhex(r[3:])

    def put(self, name, data):
        self.send(f"#put {name} {len(data)}")
        self._ok(name, "#k")
        for off in range(0, len(data), 64):
            self.send("#d " + data[off:off + 64].hex().upper())
            self._ok(name, "#k")
        self.send("#end")
        self._ok(name, "#ok")

    def screen(self):
        """The watch's screen: 1024 bytes (SSD1306 page layout), or "same" / "off"."""
        self.send("#screen")
        data = bytearray()
        while True:
            r = self.reply()
            if r in ("#same", "#off"):
                return r[1:]
            if r == "#end":
                return bytes(data)
            if r.startswith("#d "):
                data += bytes.fromhex(r[3:])

    def key(self, k):
        """Presses a control: u / d (rotate), p (press), r (Receive), t (Transmit)."""
        self.send("#key " + k)
        self._ok("key", "#ok")

    def config(self):
        """{"values": {"freq": "433.92", ...}, "options": {"rate": "1.2 2.4 ...", ...}}"""
        self.send("#cfg")
        out = {"values": {}, "options": {}}
        while True:
            r = self.reply()
            if r == "#end":
                return out
            tag, _, rest = r.partition(" ")
            key, _, val = rest.partition(" ")
            if tag in ("#c", "#o"):
                out["values" if tag == "#c" else "options"][key] = val

    def set(self, key, value):
        self.send(f"#set {key} {value}")
        self._ok(SETTING_NAMES.get(key, key), "#ok")

    def wifi_scan(self):
        self.send("#wscan")
        self._ok("scan", "#ok")

    def wifi_list(self):
        """None while still scanning, else [(rssi, open, ssid), ...]."""
        self.send("#wlist")
        nets = []
        while True:
            r = self.reply()
            if r == "#busy":
                return None
            if r.startswith("#err"):
                raise RuntimeError(r[5:])
            if r == "#end":
                return nets
            p = r.split(" ", 3)
            if p[0] == "#w" and len(p) == 4:
                nets.append((int(p[1]), p[2] == "1", p[3]))

    def bt(self, action=None):
        """{"mode": "off|scan|remote|link", "connected", "devices": [{rssi, tracker, following,
        minutes, address, maker, name}]}. `action` (scan / off / unpair) changes it first."""
        self.send("#bt" + (f" {action}" if action else ""))
        out = {"devices": []}
        while True:
            r = self.reply()
            if r.startswith("#err"):
                raise RuntimeError(r[5:])
            if r == "#end":
                return out
            p = r.split(" ", 5)
            if p[0] == "#b" and len(p) >= 3:
                out["mode"], out["connected"] = p[1], p[2] == "1"
            elif p[0] == "#v" and len(p) == 6:
                addr, maker, name = (p[5].split("\t") + ["", ""])[:3]
                out["devices"].append({"rssi": int(p[1]), "tracker": p[2] == "1", "following": p[3] == "1",
                                       "minutes": int(p[4]), "address": addr, "maker": maker, "name": name})

    def rename(self, name, text):
        self.send(f"#ren {name} {text}")
        self._ok(name, "#ok")

    def delete(self, name):
        self.send("#del " + name)
        self._ok(name, "#ok")

    def _ok(self, name, want):
        r = self.reply()
        if r != want:
            raise RuntimeError(f"{name}: {r[5:] if r.startswith('#err') else r}")


def find_port():
    from serial.tools import list_ports
    ports = list(list_ports.comports())
    usb = [p for p in ports if p.vid in (0x10C4, 0x1A86, 0x0403)]  # CP210x, CH340, FTDI
    if len(usb) == 1:
        return usb[0].device
    names = ", ".join(p.device for p in (usb or ports)) or "none"
    raise SystemExit(f"Can't pick the watch's port automatically (found: {names}). Use --port.")


def open_port(port):
    import serial
    s = serial.Serial()
    s.port, s.baudrate, s.timeout = port, 115200, 0.2
    s.dtr = s.rts = False  # don't pulse EN / GPIO0: opening the port shouldn't reset the watch
    s.open()
    return s


def run(link, args):
    link.hello()
    if args.cmd == "list":
        files = link.ls()
        print("\n".join(f"{n:5} {f['name']:13} {f['detail']:22} {f['bytes']} bytes"
                        for n, f in sorted(files.items())) or "No saved slots.")
    elif args.cmd == "export":
        os.makedirs(args.dir, exist_ok=True)
        files = link.ls()
        for name in sorted(files):
            with open(os.path.join(args.dir, name + EXT), "wb") as f:
                f.write(link.get(name))
        print(f"Exported {len(files)} slot(s) to {args.dir}/")
    elif args.cmd == "import":
        names = sorted(f[:-len(EXT)] for f in os.listdir(args.dir) if f.endswith(EXT))
        skipped = [n for n in names if not NAME.match(n)]
        done = 0
        for name in (n for n in names if NAME.match(n)):
            with open(os.path.join(args.dir, name + EXT), "rb") as f:
                data = f.read()
            try:
                link.put(name, data)
                done += 1
                print(f"{name}: imported")
            except RuntimeError as e:
                print(f"{e} (skipped)")
        for n in skipped:
            print(f"{n}{EXT}: not a slot name (ir1-ir5, rf1-rf5, nfc1-nfc5), skipped")
        print(f"Imported {done} slot(s).")
    elif args.cmd == "delete":
        if not NAME.match(args.slot):
            raise SystemExit("Slot names are ir1-ir5, rf1-rf5 and nfc1-nfc5.")
        link.delete(args.slot)
        print(f"{args.slot}: deleted")


def main():
    ap = argparse.ArgumentParser(description="Export / import MIMIC MK1 saved slots over USB.")
    ap.add_argument("--port", help="serial port (default: found automatically)")
    sub = ap.add_subparsers(dest="cmd", required=True)
    sub.add_parser("list", help="show the saved slots")
    sub.add_parser("export", help="copy every saved slot into a folder").add_argument("dir")
    sub.add_parser("import", help="write the .mimic files in a folder into their slots").add_argument("dir")
    sub.add_parser("delete", help="clear one slot").add_argument("slot")
    args = ap.parse_args()
    try:
        port = open_port(args.port or find_port())
    except ImportError:
        raise SystemExit("Needs pyserial: pip install pyserial")
    try:
        run(Link(port), args)
    finally:
        port.close()


if __name__ == "__main__":
    main()
