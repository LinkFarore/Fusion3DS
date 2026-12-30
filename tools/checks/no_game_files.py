#!/usr/bin/env python3
# Copyright Fusion3DS contributors
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.
"""Fails when a file in the source looks like it came from a game or a console.

    python tools/checks/no_game_files.py [folder]
"""

import os
import re
import sys

SKIPPED_FOLDERS = {".git", "externals", "target", "build", "node_modules"}
GAME_SUFFIXES = {
    ".3ds", ".cci", ".cia", ".cxi", ".cfa", ".z3ds", ".zcci", ".zcia", ".zcxi", ".cro", ".crr",
    ".crs", ".cst", ".sav", ".ctm", ".bcres", ".bflyt", ".bclyt", ".bcstm", ".bcwav",
}
GAME_NAMES = re.compile(
    r"(code|exheader|romfs|otp|seeddb|boot(9|11).*)\.bin|(aes_)?keys\.txt|default_keys\.h|"
    r"movable\.sed|CFL_(Res|DB)\.dat|(FFL|RFL|AFL)_?Res.*\.(dat|arc|brres)", re.IGNORECASE)
# where the header of each format is, and what it starts with
MAGICS = [(0x100, b"NCSD"), (0x100, b"NCCH"), (0x80, b"CRO0"), (0, b"SMDH"), (0, b"IVFC"),
          (0, b"DARC"), (0, b"CGFX"), (0, b"DVLB")]
# the recompiler puts this in every file it writes
GENERATED = b"#undef READ_PAGES"


def reason(path):
    name = os.path.basename(path)
    if os.path.splitext(name)[1].lower() in GAME_SUFFIXES:
        return "has the suffix of a game file"
    if GAME_NAMES.fullmatch(name):
        return "has the name of a console or game file"
    with open(path, "rb") as file:
        start = file.read(0x110)
    for at, magic in MAGICS:
        if start[at:at + len(magic)] == magic:
            return "starts like a game file ({})".format(magic.decode())
    if name.endswith((".c", ".cpp")) and os.path.getsize(path) > 1 << 20:
        with open(path, "rb") as file:
            if file.read(1 << 20).count(GENERATED) > 20:
                return "looks like recompiled game code"
    return None


def main():
    root = sys.argv[1] if len(sys.argv) > 1 else "."
    found = 0
    for folder, folders, names in os.walk(root):
        folders[:] = [f for f in folders if f not in SKIPPED_FOLDERS]
        for name in names:
            path = os.path.join(folder, name)
            if os.path.islink(path) or not os.path.isfile(path):
                continue
            why = reason(path)
            if why:
                found += 1
                print("{}: {}".format(os.path.relpath(path, root), why))
    if found:
        print("{} file(s) must not be in the repository".format(found))
    return 1 if found else 0


if __name__ == "__main__":
    sys.exit(main())
