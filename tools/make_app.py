#!/usr/bin/env python3
"""Builds "MIMIC Studio.app" (macOS) in dist/: a launcher for tools/mimic_studio.py with its own
icon. Run it with the Python that has pyserial and pywebview (the one you use for the project):

    python3 tools/make_app.py          # then double-click dist/MIMIC Studio.app, or drag it to Applications

The app runs this checkout's tools/mimic_studio.py, so rebuild it only if the project moves.
"""
import os
import shutil
import subprocess
import sys
import tempfile

from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
APP = os.path.join(ROOT, "dist", "MIMIC Studio.app")


def icon_png(size=1024):
    """Dark rounded tile, a skewed yellow M over a blue bar: the watch's logo colours."""
    im = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    m = size // 10
    d.rounded_rectangle([m, m, size - m, size - m], radius=size // 5, fill=(14, 19, 27), outline=(42, 56, 80),
                        width=size // 64)
    font = ImageFont.truetype(os.path.join(HERE, "fonts", "RussoOne-Regular.ttf"), int(size * 0.5))
    glyph = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    ImageDraw.Draw(glyph).text((size / 2, size * 0.46), "M", font=font, fill=(255, 210, 26), anchor="mm")
    glyph = glyph.transform(glyph.size, Image.AFFINE, (1, 0.2, -size * 0.09, 0, 1, 0), Image.BICUBIC)
    im.alpha_composite(glyph)
    bar = size // 28
    d.rounded_rectangle([size * 0.28, size * 0.7, size * 0.72, size * 0.7 + bar], radius=bar // 2,
                        fill=(60, 190, 255))
    return im


def main():
    shutil.rmtree(APP, ignore_errors=True)
    os.makedirs(os.path.join(APP, "Contents", "MacOS"))
    os.makedirs(os.path.join(APP, "Contents", "Resources"))

    with tempfile.TemporaryDirectory() as tmp:  # .icns via iconutil from the usual size set
        iconset = os.path.join(tmp, "icon.iconset")
        os.makedirs(iconset)
        big = icon_png()
        for s in (16, 32, 128, 256, 512):
            big.resize((s, s), Image.LANCZOS).save(os.path.join(iconset, f"icon_{s}x{s}.png"))
            big.resize((s * 2, s * 2), Image.LANCZOS).save(os.path.join(iconset, f"icon_{s}x{s}@2x.png"))
        subprocess.run(["iconutil", "-c", "icns", iconset, "-o",
                        os.path.join(APP, "Contents", "Resources", "icon.icns")], check=True)

    launcher = os.path.join(APP, "Contents", "MacOS", "MIMIC Studio")
    with open(launcher, "w") as f:
        # Not exec: Python stays a child of the app, so macOS asks for Bluetooth as "MIMIC Studio".
        f.write(f'#!/bin/sh\n"{sys.executable}" "{os.path.join(HERE, "mimic_studio.py")}" "$@"\n')
    os.chmod(launcher, 0o755)

    with open(os.path.join(APP, "Contents", "Info.plist"), "w") as f:
        f.write("""<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
  <key>CFBundleName</key><string>MIMIC Studio</string>
  <key>CFBundleDisplayName</key><string>MIMIC Studio</string>
  <key>CFBundleIdentifier</key><string>local.mimic.studio</string>
  <key>CFBundleExecutable</key><string>MIMIC Studio</string>
  <key>CFBundleIconFile</key><string>icon</string>
  <key>CFBundlePackageType</key><string>APPL</string>
  <key>CFBundleShortVersionString</key><string>1.0</string>
  <key>NSHighResolutionCapable</key><true/>
  <key>NSBluetoothAlwaysUsageDescription</key><string>MIMIC Studio talks to your watch over Bluetooth when Studio Link is on.</string>
</dict></plist>
""")
    subprocess.run(["codesign", "--force", "--deep", "-s", "-", APP], check=True)  # ad hoc: lets macOS remember permissions
    print(f"Built {APP}")


if __name__ == "__main__":
    main()
