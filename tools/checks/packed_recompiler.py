#!/usr/bin/env python3
# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.
"""Fails when a download brings a recompiler that was not made from this source.

    python tools/checks/packed_recompiler.py Fusion3DS.apk Fusion3DS.zip Fusion3DS.AppImage 3dsrecomp

The Android app only packs what lies in jniLibs, so an old one goes unnoticed there. The recompiler
has a hash of its source in it (tools/recompiler/build.rs).
"""

import os
import re
import subprocess
import sys
import tempfile
import zipfile

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "recompiler")
PARTS = ("src", "abi", "hints.txt", "Cargo.toml", "Cargo.lock", "build.rs")
NAMES = {"3dsrecomp", "3dsrecomp.exe", "lib3dsrecomp.so"}


def source_hash():
    files = []
    for part in PARTS:
        path = os.path.join(ROOT, part)
        if os.path.isdir(path):
            files += [os.path.join(folder, name) for folder, _, names in os.walk(path) for name in names]
        else:
            files.append(path)
    value = 0xCBF29CE484222325
    for name, path in sorted((os.path.relpath(path, ROOT).replace(os.sep, "/"), path) for path in files):
        with open(path, "rb") as file:
            data = name.encode() + b"\0" + file.read().replace(b"\r", b"") + b"\0"
        for byte in data:
            value = (value ^ byte) * 0x100000001B3 & 0xFFFFFFFFFFFFFFFF
    return f"{value:016x}"


def recompilers(path):
    """The name and the bytes of each recompiler in a file"""
    if path.endswith(".AppImage"):
        with tempfile.TemporaryDirectory() as folder:
            subprocess.run([os.path.abspath(path), "--appimage-extract"], cwd=folder, check=True, capture_output=True)
            for at, _, names in os.walk(folder):
                for name in NAMES.intersection(names):
                    with open(os.path.join(at, name), "rb") as file:
                        yield os.path.relpath(os.path.join(at, name), folder), file.read()
    elif zipfile.is_zipfile(path):
        with zipfile.ZipFile(path) as archive:
            for name in archive.namelist():
                if os.path.basename(name) in NAMES:
                    yield name, archive.read(name)
    else:
        with open(path, "rb") as file:
            yield os.path.basename(path), file.read()


def main():
    wanted = source_hash()
    failed = False
    for path in sys.argv[1:]:
        found = list(recompilers(path))
        if not found:
            print(f"{path} has no recompiler")
            failed = True
        for name, data in found:
            stamp = re.search(rb"3dsrecomp source ([0-9a-f]{16})", data)
            has = stamp.group(1).decode() if stamp else "unknown source"
            print(f"{path}, {name}: {'fits' if has == wanted else f'{has} instead of {wanted}'}")
            failed |= has != wanted
    if len(sys.argv) < 2:
        print(f"This source has the hash {wanted}.")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
