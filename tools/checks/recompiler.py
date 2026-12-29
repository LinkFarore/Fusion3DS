#!/usr/bin/env python3
# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.
"""Fails when the recompiler does not fit the program or the small compilers that come with it.

    python tools/checks/recompiler.py

The recompiler is written in Rust and the program in C++, so both hold the versions of recompiled
code. The C code it writes can only use what the compilers in our downloads have: three headers, and
on a Mac only the functions of math.h that tools/packaging/pick-compiler-mac.sh names.
"""

import glob
import os
import re
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
PROGRAM = "src/fusion/cpu/recomp_abi.h"
RECOMPILER = "tools/recompiler/abi/src/lib.rs"
HEADER = "tools/recompiler/abi/recomp.h"
GENERATOR = "tools/recompiler/src/codegen/*.rs"
MAC = "tools/packaging/pick-compiler-mac.sh"
HEADERS = {"math.h", "stdint.h", "string.h"}
MATH = (
    "acos asin atan atan2 cbrt ceil copysign cos exp exp2 fabs fdim floor fma fmax fmin fmod frexp hypot "
    "ldexp llrint llround log log10 log2 logb lrint lround modf nan nearbyint nextafter pow remainder "
    "rint round scalbn sin sqrt tan trunc"
).split()


def read(path):
    with open(os.path.join(ROOT, path), encoding="utf-8") as file:
        return file.read()


def number(path, pattern):
    found = re.search(pattern + r"\s*=\s*(\d+);", read(path))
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

    generator = [os.path.relpath(path, ROOT) for path in glob.glob(os.path.join(ROOT, GENERATOR))]
    for path in [HEADER, *generator]:
        for header in re.findall(r"#\s*include\s*<([^>]*)>", read(path)):
            if header not in HEADERS:
                print(f"{path} includes {header}, which the compilers in our downloads do not have")
                wrong += 1
    declared = set(re.findall(r"^(?:float|double) (\w+)\(", read(MAC), re.MULTILINE))
    names = "|".join(name + suffix for name in MATH for suffix in ("f", ""))
    for path in [HEADER, *generator]:
        # Not Rust's own functions, which follow a dot, a colon or "fn "
        for name in sorted(set(re.findall(rf"(?<![.:\w])(?<!fn )({names})\(", read(path)))):
            if name not in declared:
                print(f"{path} uses {name}, which the math.h in {MAC} does not have")
                wrong += 1
    if wrong:
        return 1
    print("The recompiler fits the program and the compilers in our downloads.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
