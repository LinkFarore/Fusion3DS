#!/usr/bin/env python3
# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.

"""Writes three tiny programs for fusion_look_preview: make_programs.py <folder>

They do nothing but sleep. one.cxi and two.cxi have an ID each, none.3dsx has none.
"""

import pathlib
import struct
import sys

PAGE = 0x1000
BLOCK = 0x200
# Sleeps for 16 ms (svc 0x0A) again and again
CODE = struct.pack("<4I", 0xE3A008F4, 0xE3A01000, 0xEF00000A, 0xEAFFFFFB)
MEMORY = CODE.ljust(PAGE, b"\0") + bytes(2 * PAGE)  # The code, constants and variables


def with_id(program_id):
    """An NCCH file that is not encrypted."""
    segments = [struct.pack("<3I", 0x100000 + i * PAGE, 1, 16) for i in range(3)]
    info = b"sleep".ljust(16, b"\0") + segments[0] + struct.pack("<I", 0x4000)
    info += segments[1] + bytes(4) + segments[2] + bytes(4)
    info = info.ljust(0x200, b"\0")
    info += struct.pack("<QIBBBB", program_id, 2, 0, 0, 0, 0x30).ljust(0x170, b"\0")
    info += b"\xff" * 0x70
    content = info.ljust(0x800, b"\0")
    content += (b".code".ljust(8, b"\0") + struct.pack("<2I", 0, len(MEMORY))).ljust(BLOCK, b"\0")
    content += MEMORY

    header = bytes(0x100) + b"NCCH" + struct.pack("<IQ", len(content) // BLOCK + 1, program_id)
    header += b"00" + struct.pack("<HIQ", 2, 0, program_id)
    header = header.ljust(0x150, b"\0") + b"CTR-P-TEST"
    header = header.ljust(0x180, b"\0") + struct.pack("<2I", 0x400, 0)
    header += bytes([0, 0, 0, 0, 1, 3, 0, 4 | 2])  # Neither encrypted nor with files
    header = header.ljust(0x1A0, b"\0") + struct.pack("<3I", 5, len(MEMORY) // BLOCK + 1, 1)
    return header.ljust(BLOCK, b"\0") + content


def without_id():
    """A 3DSX file."""
    sizes = struct.pack("<4I", PAGE, PAGE, PAGE, 0)
    return b"3DSX" + struct.pack("<2H2I", 32, 8, 0, 0) + sizes + bytes(24) + MEMORY


folder = pathlib.Path(sys.argv[1])
folder.mkdir(parents=True, exist_ok=True)
(folder / "one.cxi").write_bytes(with_id(0x0004000000F10000))
(folder / "two.cxi").write_bytes(with_id(0x0004000000F20000))
(folder / "none.3dsx").write_bytes(without_id())
