#!/usr/bin/env python3
"""MIMIC Studio: the desktop app for a MIMIC MK1 (like qFlipper).

    python3 tools/mimic_studio.py            # waits for the watch on USB
    python3 tools/mimic_studio.py --sim      # drives the desktop simulator instead (no hardware)
    python3 tools/mimic_studio.py --port /dev/cu.usbserial-0001

Or double-click "MIMIC Studio.app" (tools/make_app.py builds it). The window is tools/studio/
index.html shown by pywebview (pip install pywebview); this file is the Api it calls. Files and
the remote screen go over the USB link (src/usb_link.h, the same as tools/mimic_files.py);
firmware is installed with esptool (PlatformIO's copy is found automatically).
"""
import argparse
import base64
import io
import os
import queue
import re
import shutil
import subprocess
import sys
import tempfile
import threading
import time
import zipfile

import mimic_files as mf

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
BUILD_BIN = os.path.join(ROOT, ".pio", "build", "esp32dev", "firmware.bin")
APP_OFFSET = "0x10000"  # app partition (huge_app.csv): flashing only this keeps settings and slots
APP_MAX = 0x300000
NAME = re.compile(r"^(ir|rf|nfc)[1-5]$")
SLOT_IN_NAME = re.compile(r"(?:^|\.)((ir|rf|nfc)[1-5])\.mimic$", re.I)  # "ir3.mimic", "Living TV.ir3.mimic"
KINDS = ("ir", "rf", "nfc")
SETTINGS = {"band", "freq", "mod", "rate", "bw", "power", "rxmode", "hour12", "zone", "time", "wifi", "sync", "forget"}
TMP = tempfile.mkdtemp(prefix="mimic-studio-")  # files handed to Finder by drag and copy


class SimStream:
    """The simulator as a serial port: its stdin/stdout (sim/sim_hw.cpp reads stdin)."""

    def __init__(self):
        self.p = subprocess.Popen(["./flipper_sim"], cwd=os.path.join(ROOT, "sim"),
                                  stdin=subprocess.PIPE, stdout=subprocess.PIPE)
        self.q = queue.Queue()
        threading.Thread(target=lambda: [self.q.put(l) for l in self.p.stdout], daemon=True).start()

    def write(self, b):
        self.p.stdin.write(b)
        self.p.stdin.flush()

    def readline(self):
        try:
            return self.q.get(timeout=0.2)
        except queue.Empty:
            if self.p.poll() is not None:
                raise ConnectionError("simulator closed")
            return b""

    def close(self):
        self.p.terminate()


NUS = "6e400001-b5a3-f393-e0a9-e50e24dcca9e"     # MIMIC Studio link service (src/bt.cpp)
NUS_RX = "6e400002-b5a3-f393-e0a9-e50e24dcca9e"  # we write commands here
NUS_TX = "6e400003-b5a3-f393-e0a9-e50e24dcca9e"  # the watch notifies replies here


class BleLoop:
    """One asyncio loop in a background thread for every Bluetooth call (bleak is async)."""
    loop = None

    @classmethod
    def run(cls, coro, timeout):
        if cls.loop is None:
            import asyncio
            cls.loop = asyncio.new_event_loop()
            threading.Thread(target=cls.loop.run_forever, daemon=True).start()
        import asyncio
        return asyncio.run_coroutine_threadsafe(coro, cls.loop).result(timeout)


def ble_scan(seconds=4):
    """MIMIC watches with Studio Link turned on: [{"address", "name", "rssi"}], strongest first."""
    from bleak import BleakScanner
    found = BleLoop.run(BleakScanner.discover(timeout=seconds, return_adv=True), seconds + 5)
    out = [{"address": a, "name": adv.local_name or dev.name or "MIMIC", "rssi": adv.rssi}
           for a, (dev, adv) in found.items() if NUS in [u.lower() for u in adv.service_uuids]]
    return sorted(out, key=lambda d: -d["rssi"])


class BleStream:
    """The watch's Bluetooth link as a serial port (write bytes / readline), for mimic_files.Link."""

    def __init__(self, address):
        from bleak import BleakClient
        self.q = queue.Queue()
        self.buf = b""
        self.client = BleakClient(address, disconnected_callback=lambda c: self.q.put(None))

        async def connect():
            await self.client.connect(timeout=10)
            await self.client.start_notify(NUS_TX, self._on_data)
        BleLoop.run(connect(), 15)
        self.chunk = max(20, self.client.mtu_size - 3)

    def _on_data(self, _, data):
        self.buf += bytes(data)
        while b"\n" in self.buf:
            line, self.buf = self.buf.split(b"\n", 1)
            self.q.put(line + b"\n")

    def write(self, b):
        for i in range(0, len(b), self.chunk):
            BleLoop.run(self.client.write_gatt_char(NUS_RX, b[i:i + self.chunk], response=True), 5)

    def readline(self):
        try:
            line = self.q.get(timeout=0.2)
        except queue.Empty:
            return b""
        if line is None:
            raise ConnectionError("Bluetooth disconnected")
        return line

    def close(self):
        try:
            BleLoop.run(self.client.disconnect(), 5)
        except Exception:
            pass


class Api:
    """Everything the window can ask for. pywebview runs each call on its own thread."""

    def __init__(self, sim, port):
        self._sim, self._want_port = sim, port
        self._want_ble = None  # address of a watch to reach over Bluetooth instead of USB
        self._lock = threading.RLock()
        self._stream = self._link = self._port = self._error = None
        self._info = {}
        self._flash = {"state": "idle", "progress": 0, "log": []}
        self._window = None
        threading.Thread(target=self._keep_connected, daemon=True).start()

    # ---- connection: retried in the background, so the app just waits for the watch
    def _keep_connected(self):
        while True:
            if not self._link and self._flash["state"] != "running":
                self._connect(self._want_port)
            time.sleep(2)

    def _connect(self, port=None):
        with self._lock:
            self._drop()
            try:
                if self._sim:
                    self._stream, self._port = SimStream(), "Simulator"
                elif self._want_ble:
                    self._stream, self._port = BleStream(self._want_ble), "Bluetooth"
                else:
                    self._port = port or mf.find_port()
                    self._stream = mf.open_port(self._port)
                self._link = mf.Link(self._stream)
                self._info = self._link.hello(wait=8)
                self._error = None
            except (Exception, SystemExit) as e:
                self._error = str(e)
                self._drop()
            return self._link is not None

    def _drop(self):
        if self._stream:
            try:
                self._stream.close()
            except Exception:
                pass
        self._stream = self._link = None

    # ---- Bluetooth (Studio Link on the watch: Tools > Bluetooth > Studio Link)
    def ble_scan(self):
        try:
            return {"ok": ble_scan()}
        except Exception as e:  # bleak raises its own errors (Bluetooth off, no permission)
            return {"error": f"Bluetooth scan failed: {e}"}

    def connect_ble(self, address):
        def run():
            with self._lock:
                self._want_ble = address
                if not self._connect():
                    raise RuntimeError(f"Couldn't connect over Bluetooth: {self._error}")
            return True
        return self._result(run)

    def use_usb(self):
        with self._lock:
            self._want_ble = None
            self._drop()
        return {"ok": True}

    def _call(self, fn):
        with self._lock:
            if not self._link:
                raise RuntimeError("The watch isn't connected.")
            try:
                return fn(self._link)
            except (OSError, TimeoutError, ConnectionError) as e:
                self._error = f"Lost the watch ({e})"
                self._drop()
                raise RuntimeError(self._error)

    def _result(self, fn):
        """Runs fn; returns {"ok": value} or {"error": message} for the page."""
        try:
            return {"ok": fn()}
        except (RuntimeError, OSError, ValueError, zipfile.BadZipFile) as e:
            return {"error": str(e)}

    def _pick(self, kind, **kw):
        import webview
        r = self._window.create_file_dialog(kind, **kw)
        if not r:
            return None
        return r if isinstance(r, str) else r[0]

    def confirm(self, title, message):
        """Native yes / no dialog."""
        return bool(self._window.create_confirmation_dialog(title, message))

    # ---- status and the device page
    def status(self):
        if self._link and self._flash["state"] != "running":
            try:
                self._info = self._call(lambda l: l.hello(wait=2))
            except (RuntimeError, SystemExit):
                pass
        return {"connected": self._link is not None, "port": self._port, "sim": self._sim,
                "ble": bool(self._want_ble),
                "error": self._error, "info": self._info, "flash": self._flash, "build": build_info()}

    def screen(self):
        def get():
            s = self._call(lambda l: l.screen())
            return s if isinstance(s, str) else s.hex()
        return self._result(get)

    def key(self, k):
        if k not in ("u", "d", "p", "r", "t"):
            return {"error": "unknown key"}
        return self._result(lambda: self._call(lambda l: l.key(k)))

    # ---- files. Slots are shown as files named "<name>.<slot>.mimic", e.g. "Living TV.ir3.mimic".
    def slots(self):
        return self._result(lambda: self._call(lambda l: l.ls()))

    def _fetch(self, ids):
        """Copies slots from the watch into a new temp folder; returns the file paths."""
        files = self._call(lambda l: l.ls())
        out = tempfile.mkdtemp(dir=TMP)
        paths = []
        for slot in ids:
            if NAME.match(slot) and slot in files:
                path = os.path.join(out, file_name(slot, files[slot]))
                with open(path, "wb") as f:
                    f.write(self._call(lambda l: l.get(slot)))
                paths.append(path)
        return paths

    def export(self, ids):
        """Copy to Mac: asks for a folder and saves the slots there."""
        def run():
            import webview
            folder = self._pick(webview.FOLDER_DIALOG)
            if not folder:
                return None
            for p in self._fetch(ids):
                dest, n = os.path.join(folder, os.path.basename(p)), 2
                while os.path.exists(dest):  # never overwrite a file on the Mac
                    dest = os.path.join(folder, os.path.basename(p)[:-len(mf.EXT)] + f" {n}{mf.EXT}")
                    n += 1
                shutil.copyfile(p, dest)
            return folder
        return self._result(run)

    def drag_out(self, ids):
        """Starts a native drag of the slots, so they can be dropped in Finder (or back on a slot)."""
        def run():
            paths = self._fetch(ids)
            if paths:
                from PyObjCTools import AppHelper
                AppHelper.callAfter(self._begin_drag, paths)
            return len(paths)
        return self._result(run)

    def _begin_drag(self, paths):
        import AppKit
        from webview.platforms.cocoa import BrowserView
        if not AppKit.NSEvent.pressedMouseButtons() & 1:
            return  # let go before the files arrived from the watch
        view = BrowserView.instances[self._window.uid].webview
        win = view.window()
        where = win.mouseLocationOutsideOfEventStream()
        event = AppKit.NSEvent.mouseEventWithType_location_modifierFlags_timestamp_windowNumber_context_eventNumber_clickCount_pressure_(
            AppKit.NSEventTypeLeftMouseDragged, where, 0, AppKit.NSProcessInfo.processInfo().systemUptime(),
            win.windowNumber(), None, 0, 1, 1.0)
        x, y = view.convertPoint_fromView_(where, None)
        items = []
        for i, p in enumerate(paths):
            item = AppKit.NSDraggingItem.alloc().initWithPasteboardWriter_(AppKit.NSURL.fileURLWithPath_(p))
            item.setDraggingFrame_contents_(((x - 24 + 6 * i, y - 24 + 6 * i), (48, 48)),
                                            AppKit.NSWorkspace.sharedWorkspace().iconForFile_(p))
            items.append(item)
        view.beginDraggingSessionWithItems_event_source_(items, event, drag_source())

    def copy(self, ids):
        """Cmd+C: puts the slots on the clipboard as files, ready to paste in Finder."""
        def run():
            import AppKit
            paths = self._fetch(ids)
            pb = AppKit.NSPasteboard.generalPasteboard()
            pb.clearContents()
            pb.writeObjects_([AppKit.NSURL.fileURLWithPath_(p) for p in paths])
            return len(paths)
        return self._result(run)

    def paste(self, kind):
        """Cmd+V: imports files copied in Finder."""
        def run():
            import AppKit
            urls = AppKit.NSPasteboard.generalPasteboard().readObjectsForClasses_options_(
                [AppKit.NSURL], {AppKit.NSPasteboardURLReadingFileURLsOnlyKey: True}) or []
            paths = [u.path() for u in urls if os.path.isfile(u.path())]
            if not paths:
                raise RuntimeError("Nothing to paste: copy a .mimic file in Finder first.")
            return self._place([(os.path.basename(p), read_small(p)) for p in paths], kind=kind)
        return self._result(run)

    def drop(self, files, target=None, kind=None):
        """Files dropped on the window: [{"name", "data" (base64)}], onto a slot or a folder."""
        def run():
            items = [(f["name"], base64.b64decode(f["data"])) for f in files]
            if target and not NAME.match(target):
                raise RuntimeError("bad slot")
            return self._place(items, target, kind)
        return self._result(run)

    def import_files(self, kind):
        def run():
            import webview
            r = self._window.create_file_dialog(webview.OPEN_DIALOG, allow_multiple=True,
                                                file_types=("MIMIC files (*.mimic;*.zip)", "All files (*.*)"))
            return self._place([(os.path.basename(p), read_small(p)) for p in r], kind=kind) if r else None
        return self._result(run)

    def _place(self, items, target=None, kind=None):
        """Puts files into slots. A file goes onto `target` if given, else back into the slot in
        its name when that's free, else the first free slot of its kind (tried in order when
        the name doesn't say). A .zip is a backup and restores into the slots it names."""
        done, refused = [], []
        for name, data in items:
            try:
                if name.lower().endswith(".zip"):
                    with zipfile.ZipFile(io.BytesIO(data)) as z:
                        for info in z.infolist():
                            m = SLOT_IN_NAME.search(os.path.basename(info.filename))
                            if m and info.file_size <= 64 * 1024:
                                self._call(lambda l: l.put(m.group(1), z.read(info)))
                                done.append(m.group(1))
                    continue
                if not name.lower().endswith(mf.EXT) or len(data) > 64 * 1024:
                    raise RuntimeError("not a MIMIC file (.mimic)")
                done.append(self._put_one(name, data, target, kind))
            except (RuntimeError, zipfile.BadZipFile) as e:
                refused.append(f"{name}: {e}")
            target = None  # only the first file lands on the slot it was dropped on
        return {"done": done, "refused": refused}

    def _put_one(self, name, data, target, kind):
        if target:
            try:
                self._call(lambda l: l.put(target, data))
            except RuntimeError as e:
                if "another firmware" not in str(e):
                    raise
                raise RuntimeError(f"doesn't fit an {target.rstrip('12345').upper()} slot (wrong kind of file, "
                                   "or made by another firmware version)")
            return target
        used = self._call(lambda l: l.ls())
        m = SLOT_IN_NAME.search(name)
        kinds = [m.group(2)] if m else [kind] * bool(kind) + [k for k in KINDS if k != kind]
        tries = []
        for k in kinds:
            free = [f"{k}{i}" for i in range(1, 6) if f"{k}{i}" not in used]
            if m and m.group(1) in free:
                free.insert(0, m.group(1))
            tries += free[:1]
        if not tries:
            raise RuntimeError(f"no empty {kinds[0].upper()} slot. Delete one first.")
        err = None
        for slot in tries:  # a file of the wrong kind is refused by size, so the next kind is tried
            try:
                self._call(lambda l: l.put(slot, data))
                return slot
            except RuntimeError as e:
                err = e
        raise err

    def delete_slots(self, ids):
        def run():
            for slot in ids:
                if NAME.match(slot):
                    self._call(lambda l: l.delete(slot))
            return len(ids)
        return self._result(run)

    def rename_slot(self, name, text):
        text = str(text).strip()[:12]
        if not NAME.match(name) or not text or any(not (32 <= ord(c) < 127) for c in text):
            return {"error": "Names use plain letters, numbers and symbols."}
        return self._result(lambda: self._call(lambda l: l.rename(name, text)))

    def backup(self):
        def run():
            import webview
            path = self._pick(webview.SAVE_DIALOG, save_filename=f"mimic-backup-{time.strftime('%Y-%m-%d')}.zip")
            if not path:
                return None
            files = self._call(lambda l: l.ls())
            with zipfile.ZipFile(path, "w") as z:
                for slot in sorted(files):
                    z.writestr(file_name(slot, files[slot]), self._call(lambda l: l.get(slot)))
            return len(files)
        return self._result(run)

    def restore(self):
        def run():
            import webview
            path = self._pick(webview.OPEN_DIALOG, file_types=("MIMIC backup (*.zip)",))
            return self._place([(os.path.basename(path), read_small(path, 4 << 20))]) if path else None
        return self._result(run)

    # ---- settings (the watch checks every value; see src/usb_link.h)
    def settings(self):
        return self._result(lambda: self._call(lambda l: l.config()))

    def set_setting(self, key, value):
        value = str(value)
        if key not in SETTINGS or any(c in value for c in "\r\n") or len(value) > 100:
            return {"error": "bad setting"}
        return self._result(lambda: self._call(lambda l: l.set(key, value)))

    def wifi_scan(self):
        return self._result(lambda: self._call(lambda l: l.wifi_scan()))

    def wifi_list(self):
        return self._result(lambda: self._call(lambda l: l.wifi_list()))

    def bluetooth(self, action=None):
        if action not in (None, "scan", "off", "unpair"):
            return {"error": "bad Bluetooth action"}
        return self._result(lambda: self._call(lambda l: l.bt(action)))

    # ---- firmware
    def install_build(self):
        return self._result(lambda: self._install(BUILD_BIN))

    def install_file(self):
        def run():
            import webview
            path = self._pick(webview.OPEN_DIALOG, file_types=("ESP32 firmware (*.bin)",))
            return self._install(path) if path else None
        return self._result(run)

    def _install(self, path):
        if self._sim:
            raise RuntimeError("Firmware can't be installed on the simulator; rebuild it with make.")
        if self._want_ble:
            raise RuntimeError("Firmware installs need the USB cable. Plug the watch in and switch to USB.")
        if self._flash["state"] == "running":
            raise RuntimeError("An install is already running.")
        if not os.path.exists(path):
            raise RuntimeError("No build yet: run pio run first.")
        data = open(path, "rb").read(APP_MAX + 1)
        if len(data) < 1024 or data[0] != 0xE9:
            raise RuntimeError("That isn't an ESP32 app image (firmware.bin).")
        if len(data) > APP_MAX:
            raise RuntimeError("That image is bigger than the 3 MB app partition.")
        esptool = find_esptool()
        if not esptool:
            raise RuntimeError("esptool not found (install PlatformIO, or pip install esptool).")
        port = self._port
        if not port:
            raise RuntimeError("Connect the watch first.")
        self._flash = {"state": "running", "progress": 0, "log": [f"Installing {os.path.basename(path)} on {port}"]}
        threading.Thread(target=self._flash_run, args=(esptool, port, path), daemon=True).start()
        return True

    def _flash_run(self, esptool, port, path):
        with self._lock:
            self._drop()  # esptool needs the port to itself
        cmd = esptool + ["--chip", "esp32", "--port", port, "--baud", "460800", "write-flash", APP_OFFSET, path]
        log = self._flash["log"]
        try:
            p = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
            line = ""
            for ch in iter(lambda: p.stdout.read(1), ""):  # progress redraws with \r: split on both
                if ch not in "\r\n":
                    line += ch
                    continue
                m = re.search(r"(\d+(?:\.\d+)?)\s*%", line)
                if m and "Writing" in line:
                    self._flash["progress"] = float(m.group(1))
                elif line.strip():
                    log.append(line.strip())
                line = ""
            ok = p.wait() == 0
        except OSError as e:
            log.append(str(e))
            ok = False
        if ok:
            self._flash["progress"] = 100
            log.append("Installed. Waiting for the watch to restart...")
            time.sleep(1.5)
            log.append("Done: your MIMIC is running the new firmware." if self._connect(port)
                       else "Installed. The app reconnects when the watch is back.")
        else:
            log.append("Install failed. If it can't connect, hold BOOT on the watch and try again.")
        self._flash["state"] = "done" if ok else "failed"


def file_name(slot, info):
    """"Living TV.ir3.mimic": the slot name for people, the slot id so it can go back."""
    name = re.sub(r'[/\\:]', "-", info.get("name", "")).strip(" .") or slot
    return f"{name}.{slot}{mf.EXT}"


def read_small(path, limit=64 * 1024):
    with open(path, "rb") as f:
        data = f.read(limit + 1)
    if len(data) > limit:
        raise RuntimeError(f"{os.path.basename(path)} is too big to be a MIMIC file.")
    return data


_SOURCE = []


def drag_source():
    """The Cocoa object a drag-out needs as its source (copy only). Made once."""
    if not _SOURCE:
        import AppKit
        import objc

        class MimicDragSource(AppKit.NSObject, protocols=[objc.protocolNamed("NSDraggingSource")]):
            def draggingSession_sourceOperationMaskForDraggingContext_(self, session, context):
                return AppKit.NSDragOperationCopy

        _SOURCE.append(MimicDragSource.alloc().init())
    return _SOURCE[0]


def find_esptool():
    for cand in (shutil.which("esptool"), shutil.which("esptool.py"),
                 os.path.expanduser("~/.platformio/packages/tool-esptool/esptool")):
        if cand and os.path.exists(cand):
            return [cand]
    try:
        import esptool  # noqa: F401
        return [sys.executable, "-m", "esptool"]
    except ImportError:
        return None


def build_info():
    if not os.path.exists(BUILD_BIN):
        return None
    try:
        m = re.search(r'FW_VERSION = "([^"]+)"', open(os.path.join(ROOT, "src", "config.h")).read())
    except OSError:
        m = None
    st = os.stat(BUILD_BIN)
    return {"version": m.group(1) if m else "?", "bytes": st.st_size,
            "built": time.strftime("%b %d, %H:%M", time.localtime(st.st_mtime))}


def main():
    ap = argparse.ArgumentParser(description="MIMIC Studio: the desktop app for a MIMIC MK1.")
    ap.add_argument("--port", help="serial port (default: found automatically)")
    ap.add_argument("--sim", action="store_true", help="use the desktop simulator instead of a watch")
    args = ap.parse_args()
    try:
        import webview
    except ImportError:
        raise SystemExit("MIMIC Studio needs pywebview: pip install pywebview")
    api = Api(args.sim, args.port)
    api._window = webview.create_window("MIMIC Studio", os.path.join(HERE, "studio", "index.html"), js_api=api,
                                       width=1180, height=800, min_size=(820, 600), background_color="#131416")
    webview.start()
    with api._lock:
        api._drop()


if __name__ == "__main__":
    main()
