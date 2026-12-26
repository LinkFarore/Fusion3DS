#!/usr/bin/env python3
# Copyright Fusion3DS contributors
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.
"""Finds code that opens an ordinary window where the player would expect a panel of the main window.

    python tools/checks/popups.py [folder]

Run it after a merge from Azahar, and replace what it finds as src/citra_qt/popups.h says.
"""

import os
import re
import sys

FOLDERS = ["src/citra_qt", "src/fusion/launcher"]
CALLS = re.compile(
    r"QMessageBox::(question|warning|information|critical|about|aboutQt)\s*\(|QInputDialog::get|"
    r"QColorDialog::get|QFontDialog::get|(\.|->)exec\(")
# what may do so, and why
ALLOWED = {
    "src/fusion/launcher/popups.cpp": "the replacement itself",
    "src/fusion/launcher/sheet.cpp": "the replacement itself",
    "src/citra_qt/user_data_migration.cpp": "asks before there is a main window",
    "src/citra_qt/debugger/": "windows for developers",
}
ALLOWED_LINES = {
    "src/citra_qt/citra_qt.cpp": ["app.exec()"],
    "src/citra_qt/game_list.cpp": ["menu.exec(global_pos)"],  # menu of the old list
}


def main():
    root = sys.argv[1] if len(sys.argv) > 1 else "."
    found = 0
    for top in FOLDERS:
        for folder, _, names in os.walk(os.path.join(root, top)):
            for name in sorted(names):
                path = os.path.join(folder, name)
                short = os.path.relpath(path, root).replace(os.sep, "/")
                if not name.endswith((".cpp", ".mm")) or short.startswith(tuple(ALLOWED)):
                    continue
                with open(path, encoding="utf-8") as file:
                    for number, line in enumerate(file, 1):
                        if not CALLS.search(line) or "Popups::" in line:
                            continue
                        if any(part in line for part in ALLOWED_LINES.get(short, [])):
                            continue
                        found += 1
                        print("{}:{}: {}".format(short, number, line.strip()))
    if found:
        sys.exit("{} calls open a window of their own".format(found))
    print("everything opens inside the main window")


if __name__ == "__main__":
    main()
