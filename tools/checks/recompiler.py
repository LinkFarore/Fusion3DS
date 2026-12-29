#!/usr/bin/env python3
# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.
"""Fails when the program and its recompiler do not agree on the version of recompiled code.

    python tools/checks/recompiler.py

The recompiler is written in Rust and the program in C++, so both hold the two numbers.
"""

import os
import re
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
PROGRAM = "src/fusion/cpu/recomp_abi.h"
RECOMPILER = "tools/recompiler/abi/src/lib.rs"


def number(path, pattern):
    with open(os.path.join(ROOT, path), encoding="utf-8") as file:
        found = re.search(pattern + r"\s*=\s*(\d+);", file.read())
    if not found:
        sys.exit(f"{path}: no number for {pattern}")
    return int(found.group(1))


def main():
    wrong = 0
    for cpp, rust in (("AbiVersion", "pub const ABI: u32"), ("Generation", "pub const GENERATION: u32")):
        program = number(PROGRAM, r"\b" + cpp)
        recompiler = number(RECOMPILER, rust)
        if program != recompiler:
            print(f"{cpp} is {program} in {PROGRAM}, but {recompiler} in {RECOMPILER}")
            wrong += 1
    if wrong:
        return 1
    print("The program and its recompiler agree")
    return 0


if __name__ == "__main__":
    sys.exit(main())
