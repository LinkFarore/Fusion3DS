# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.
"""The 12 heads."""

from registry import *
from solid import pchip


class Shape(Head):
    """w: half widths of the outline at the heights AT, from the chin upwards"""

    AT = (0, 3, 7, 13, 20, 28, 37, 48, 56)
    rows = (
        0,
        4,
        9,
        15,
        23,
        38,
        57,
        73,
        85,
        93.3,
        98.4,
    )  # few points, each where it counts: games have room for about 107
    A, B, C, D, E = (
        (0, 45, 90, 180),
        (0, 30, 60, 90, 180),
        (0, 30, 60, 90, 130, 180),
        (0, 45, 90, 135, 180),
        (0, 60, 120, 180),
    )
    cols = (A, B, C, C, C, C, C, D, D, D, E)

    def __init__(s, w, long=1.0, chin=0.0, at=None, **k):
        Head.__init__(s, chin=chin, long=long)
        s.w = [*w, 25]
        s.at = at or s.AT
        s.__dict__.update(k)

    def wide(s, h):
        return pchip(s.at, s.w, h)

    def back(s, h):
        return Head.back(
            s, h - 0.6 * max(s.long - 1, 0) * (100 - h) * min(max(52 - h, 0) / 14, 1)
        )  # hair sits higher on a tall head, so its nape begins a little higher too


@face(0, "Little fig")
def f():
    return Shape([6.6, 9.7, 12.7, 16.5, 20.2, 23, 24.6, 25], 1.02)


@face(1, "Easy everyday")
def f():
    return Shape([11, 14.1, 16.9, 19.8, 22, 23.6, 24.6, 25], 1.03, 0.6)


@face(2, "Sunday egg")
def f():
    return Shape([9.2, 12.1, 14.8, 17.8, 20.4, 22.5, 24.1, 24.9], 1.1)


@face(3, "Chubby cheeks")
def f():
    return Shape([13, 17.4, 21.2, 24.4, 26, 25.8, 25.2, 25], 1.02, fwd=6.5)


@face(4, "Garden gate")
def f():
    return Shape(
        [7.6, 12.4, 16.8, 20.6, 23.2, 24, 24.5, 24.8],
        1.03,
        at=(0, 4, 8, 12, 16, 21, 30, 42, 56),
        rows=(0, 5, 10.5, 16, 21, 37, 57, 73, 85, 93.3, 98.4),
    )


@face(5, "Toast slice")
def f():
    return Shape([14.5, 18.8, 22, 23.6, 24.1, 24.4, 24.7, 25], 1.02)


@face(6, "Long chisel")
def f():
    return Shape([10.8, 13.2, 15, 17.8, 21.2, 23.7, 24.6, 24.9], 1.09, 1.4)


@face(7, "Tall pebble")
def f():
    return Shape([12, 16.8, 20.4, 23, 24, 24.3, 24.5, 24.8], 1.115)


@face(8, "Stargazer")
def f():
    return Shape([5, 7.4, 9.9, 13, 16.4, 19.8, 22.9, 24.9], 1.06, 1.2)


@face(9, "Steamed bun")
def f():
    return Shape([12, 15.9, 19.3, 22.2, 24.2, 25.1, 25.2, 25], 0.94)


@face(10, "Wedge chin")
def f():
    return Shape(
        [8.4, 11, 12.9, 14.6, 17.6, 21.6, 24.4, 25],
        1.06,
        1.6,
        at=(0, 3, 8, 13, 17, 22, 29, 38, 56),
        rows=(0, 4, 9, 14, 21, 30, 55, 73, 85, 93.3, 98.4),
    )


@face(11, "Lantern jaw")
def f():
    return Shape([13.2, 15.9, 17.3, 18.4, 19.7, 21.1, 22.8, 24.5], 1.15, 1.2)
