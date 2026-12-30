# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.
"""Writes the parts file that games read. Own encoder."""

import struct, numpy as np

COUNTS = [4, 264, 12, 264, 1, 264, 12, 18, 18, 132, 62, 24, 3, 12, 12, 9, 2, 37, 6, 18]
NAMES = [
    "beard",
    "cap",
    "face",
    "scalp",
    "glasses",
    "hair",
    "mask",
    "noseline",
    "nose",
    "captex",
    "eye",
    "brow",
    "beardtex",
    "wrinkle",
    "makeup",
    "glasstex",
    "mole",
    "mouth",
    "mustache",
    "nosetex",
]


def model(v, n=None, t=None, idx=None, anchors=b"", cover=False):
    v = np.asarray(v, float)
    C = len(v)
    assert C <= 256, C
    n = None if n is None else np.asarray(n, float)
    t = None if t is None else np.asarray(t, float)
    N = 0 if n is None else len(n)
    T = 0 if t is None else len(t)
    out = bytearray(anchors) + struct.pack("<4H", C, N, T, 1 if idx is not None else 0)
    q = lambda a, s: [int(np.clip(round(x * s), -32768, 32767)) for x in a]
    for i in range(C):
        out += struct.pack("<3h", *q(v[i], 256))
        if N == C and N > 1:
            out += struct.pack("<3h", *q(n[i], 256))
        if T == C and T > 1:
            out += struct.pack("<2h", *q(t[i], 8192))
    if N == 1:
        out += struct.pack("<3h", *q(n[0], 256))
    if T == 1:
        out += struct.pack("<2h", *q(t[0], 8192))
    if idx is not None:
        idx = np.asarray(idx).reshape(-1)
        out += struct.pack("<HH", 4, len(idx)) + bytes(idx.astype(np.uint8))
        if cover:
            for tri in idx.reshape(-1, 3):
                uv = np.clip(t[tri] * 16, 0, 15.999).astype(int)
                x0, y0 = uv.min(0)
                x1, y1 = uv.max(0)
                out += (
                    bytes([(x0 << 4) | x1, (y0 << 4) | y1])
                    if cover != "all"
                    else bytes([0x0F, 0x0F])
                )
    while len(out) % 4:
        out += b"\0"
    return bytes(out)


XL = [0, 1, 4, 5, 16, 17, 20, 21]
YL = [0, 2, 8, 10, 32, 34, 40, 42]


def texture(img, fmt=10, wrap=(0, 0)):
    """img: PIL RGBA, sides powers of two"""
    a = np.asarray(img.convert("RGBA")).astype(int)
    h, w = a.shape[:2]
    r, g, b, al = [a[..., i] for i in range(4)]
    y, x = np.mgrid[0:h, 0:w]
    ad = (y // 8) * w * 8 + (x // 8) * 64 + np.array(XL)[x % 8] + np.array(YL)[y % 8]
    if fmt == 10:
        v = (r >> 4 << 12) | (g >> 4 << 8) | (b >> 4 << 4) | (al >> 4)
        d = np.zeros(w * h, "<u2")
        d[ad] = v
        d = d.tobytes()
    elif fmt == 4:
        d = np.zeros(w * h, "u1")
        d[ad] = (r >> 4 << 4) | (al >> 4)
        d = d.tobytes()
    elif fmt == 3:
        d = np.zeros(w * h, "u1")
        d[ad] = al
        d = d.tobytes()
    elif fmt == 2:
        q = np.zeros(w * h, int)
        q[ad] = al >> 4
        d = (q[0::2] | (q[1::2] << 4)).astype("u1").tobytes()
    elif fmt == 11:
        q = np.zeros((w * h, 4), "u1")
        q[ad] = np.stack([al, b, g, r], -1)
        d = q.tobytes()
    return struct.pack("<HHBBBB", w, h, 1, fmt, *wrap) + d


def build(sections):
    """sections: {index: {item: bytes or int (same as that item)}}"""
    body = b""
    offs = []
    base = 4 + 80
    for s in range(20):
        items = sections.get(s, {})
        off = base + len(body)
        offs.append(off)
        data = b""
        tab = []
        for i in range(COUNTS[s]):
            it = items.get(i)
            red = 0
            if isinstance(it, int):
                red = it + 1
                it = None
            tab.append(len(data) | (red << 22))
            if it:
                data += it
        assert len(data) < 1 << 22
        tab.append(len(data))
        mx = max([len(x) for x in items.values() if isinstance(x, bytes)] or [0])
        body += struct.pack("<HH", COUNTS[s], mx) + struct.pack(f"<{len(tab)}I", *tab) + data
    return struct.pack("<HH", 20, 0x0509) + struct.pack("<20I", *offs) + body


def romfs(res, template):
    b = bytearray(open(template, "rb").read()[:0x90])
    assert b[0x78:0x7C] != b""
    struct.pack_into("<Q", b, 0x58 + 16, len(res))
    return bytes(b) + res
