# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.
"""Makes the icons of the Android app from dist/azahar.svg.

    python tools/launcher-art/android_icon.py
"""

import os
import re

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
RESOURCES = os.path.join(ROOT, "src", "android", "app", "src", "main", "res")
SPACES = 'xmlns:android="http://schemas.android.com/apk/res/android"'
HEAD = """<vector {}{}
    android:width="{}dp"
    android:height="{}dp"
    android:viewportWidth="512"
    android:viewportHeight="512">
"""
BACK = """  <path android:pathData="{}">
    <aapt:attr name="android:fillColor">
      <gradient android:type="linear" android:startX="256" android:startY="{}"
          android:endX="256" android:endY="{}"
          android:startColor="#2b3350" android:endColor="#141827"/>
    </aapt:attr>
  </path>
"""
AAPT = '\n    xmlns:aapt="http://schemas.android.com/aapt"'
SQUARE = ("M120,16H392A104,104 0 0 1 496,120V392A104,104 0 0 1 392,496H120"
          "A104,104 0 0 1 16,392V120A104,104 0 0 1 120,16Z")


def strands(scale, color=None):
    with open(os.path.join(ROOT, "dist", "azahar.svg"), encoding="utf-8") as file:
        paths = re.findall(r'<path d="([^"]+)" stroke="([^"]+)" stroke-width="([^"]+)"',
                           file.read())
    # Neighbouring pieces of the same colour become one path.
    pieces = []
    for data, stroke, width in paths:
        key = (color or stroke, width)
        if pieces and pieces[-1][0] == key:
            pieces[-1][1].append(data)
        else:
            pieces.append((key, [data]))
    lines = ['  <group android:translateX="256" android:translateY="256" android:rotation="30"\n'
             '      android:scaleX="{0}" android:scaleY="{0}">\n'.format(scale)]
    for (stroke, width), data in pieces:
        lines.append('    <path android:strokeColor="{}" android:strokeWidth="{}"\n'
                     '        android:strokeLineCap="round"\n'
                     '        android:pathData="{}"/>\n'.format(stroke, width, "".join(data)))
    return "".join(lines) + "  </group>\n"


def write(name, size, body, aapt=False):
    with open(os.path.join(RESOURCES, "drawable", name), "w", encoding="utf-8",
              newline="\n") as file:
        file.write('<?xml version="1.0" encoding="utf-8"?>\n')
        file.write(HEAD.format(SPACES, AAPT if aapt else "", size, size) + body + "</vector>\n")


def main():
    # Launchers cut off as much as a third of an icon at its sides.
    write("ic_citra.xml", 108, strands(0.7))
    write("ic_citra_monochrome.xml", 108, strands(0.7, "#ffffff"))
    write("ic_stat_notification_logo.xml", 24, strands(1.3, "#ffffff"))
    write("ic_launcher_back.xml", 108, BACK.format("M0,0H512V512H0Z", 0, 512), True)
    write("ic_citra_full.xml", 512, BACK.format(SQUARE, 16, 496) + strands(1), True)


if __name__ == "__main__":
    main()
