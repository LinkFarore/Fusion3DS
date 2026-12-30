#!/usr/bin/env python3
# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.
"""Draws all parts of Mii faces and writes src/fusion/mii/own_parts.zst, which goes into the program.

pip install numpy pillow zstandard      (and a C++ compiler, g++ or what CXX names)
python3 make.py                         everything, about twenty minutes
python3 make.py 5,44                    draw only these hairstyles again, take the others from the last run
"""
import os
import subprocess
import sys

import zstandard

HERE = os.path.dirname(os.path.abspath(__file__))
SMALL = HERE + "/small"
OUT = HERE + "/../../src/fusion/mii/own_parts.zst"
CODE = ["slim.cpp", "meshoptimizer/simplifier.cpp", "meshoptimizer/allocator.cpp"]


def run(*command):
    print(*command, flush=True)
    subprocess.run(command, cwd=SMALL, check=True)


run(os.environ.get("CXX", "g++"), "-O3", "-fopenmp", "-shared", "-fPIC", *CODE, "-o", "libslim.so")
if len(sys.argv) < 2 and os.path.exists(SMALL + "/hair.pickle"):
    os.remove(SMALL + "/hair.pickle")
run(sys.executable, "hair.py", sys.argv[1] if len(sys.argv) > 1 else "all", "hair.pickle")
run(sys.executable, "pack.py", "hair.pickle", "parts.bin")
data = open(SMALL + "/parts.bin", "rb").read()
packed = zstandard.ZstdCompressor(level=22).compress(data)
open(OUT, "wb").write(packed)
print(len(data), "bytes,", len(packed), "compressed")
