# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.
"""Where the games put each part, measured by us with flat markers in a game. All values in 64ths of the face square (x to the right, y down, middle 32)."""

import numpy as np, math
from PIL import Image

TURN_EYE = {
    1: (
        0,
        4,
        8,
        13,
        14,
        18,
        19,
        21,
        23,
        24,
        26,
        29,
        33,
        34,
        35,
        38,
        39,
        40,
        43,
        44,
        45,
        46,
        47,
        48,
        49,
        50,
        51,
        56,
        59,
    )
}
TURN_BROW = {1: (2, 12, 13, 20, 23), -1: (3, 5, 7, 9, 16, 17, 22), 2: (8,), -2: (11,)}


def turn(t, n):
    return next((k for k, v in t.items() if n in v), 0)


def eye(n=2, scale=4, asp=3, rot=None, x=2, y=12):
    w = 4.9 + 1.9 * scale
    rot = 4 - turn(TURN_EYE, n) if rot is None else rot
    return dict(
        w=w,
        h=w * (0.6 + 0.0925 * asp),
        a=11.25 * (rot - 4 + turn(TURN_EYE, n)),
        inner=0.89 * x,
        y=18.5 + 1.06 * y,
    )


def brow(n=6, scale=4, asp=3, rot=None, x=2, y=10):
    w = 4.6 + 1.8 * scale
    rot = 6 - turn(TURN_BROW, n) if rot is None else rot
    return dict(
        w=w,
        h=w * (0.56 + 0.115 * asp),
        a=11.25 * (rot - 6 + turn(TURN_BROW, n)),
        inner=0.88 * x,
        y=16.35 + 1.08 * y,
    )


def mouth(scale=4, asp=3, y=13):
    w = 5.6 + 2.2 * scale
    return dict(w=w, h=w * (0.445 + 0.0945 * asp), x=32, y=29.2 + 1.063 * y)


def mustache(scale=4, y=10):
    w = 4.05 + 1.65 * scale
    return dict(w=w, h=2.02 * w, y=31.5 + 1.075 * y)  # w: one half


def mole(scale=4, x=2, y=20):
    return dict(w=1.1 + 0.38 * scale, x=17.8 + 1.7725 * x, y=18.1 + 1.06 * y)


def nose(scale=4, y=9):
    return 0.4 + 0.175 * scale, -1.5 * (y - 8)  # size, height above the anchor in units


def glasses(scale=4, y=10):
    return 0.4 + 0.15 * scale, -1.5 * (y - 11) + 5


Q = 6


def put(C, im, w, h, x, y, a=0.0, flip=False):
    """pastes a picture w x h (64ths) with its middle at x,y, turned by a degrees (positive = clockwise on the screen)"""
    if w < 0.2 or h < 0.2:
        return
    im = im.resize((max(int(round(w * Q)), 1), max(int(round(h * Q)), 1)), Image.LANCZOS)
    im = im.transpose(Image.FLIP_LEFT_RIGHT) if flip else im
    if a:
        im = im.rotate(-a, Image.BICUBIC, expand=True)
    t = Image.new("RGBA", C.size, (0, 0, 0, 0))
    t.paste(im, (int(round(x * Q - im.width / 2)), int(round(y * Q - im.height / 2))))
    C.alpha_composite(t)


def pair(C, im, o):
    """eyes and brows: turned about their inner end; positive a = outer end up"""
    r = math.radians(o["a"])
    dx, dy = o["w"] / 2 * math.cos(r), -o["w"] / 2 * math.sin(r)
    put(C, im, o["w"], o["h"], 32 - o["inner"] - dx, o["y"] + dy, o["a"])
    put(C, im, o["w"], o["h"], 32 + o["inner"] + dx, o["y"] + dy, -o["a"], True)


def canvas():
    return Image.new("RGBA", (64 * Q, 64 * Q), (0, 0, 0, 0))
