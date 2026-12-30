# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.
"""Hairstyles, set 4a: hair that is tied or pinned up. What the set shares with 4b is in tools_4.py"""

from tools_4 import *


def nape(ear=42, at=81):
    return [
        (at, ear, 1),
        (at + 7, 42),
        (at + 20, 40.5),
        (119, 32),
        (139, 18.5),
        (158, 11.5),
        (180, 8.5),
    ]  # one calm step from the sideburn to the back


def ear(low=42, at=78):
    return [
        (at, low, 1),
        (at + 7, 48),
        (at + 17, 52.5),
        (at + 27, 49.5),
        (at + 38, 39),
        (134, 23.5),
        (154, 12.5),
        (180, 8.5),
    ]  # a wide, softly curved opening around the ear


def neat(line, rest=None, **k):
    return Do(
        whole(line, rest or nape()),
        **{
            **dict(
                top=3.6,
                front=2.8,
                side=[(100, 3.6), (62, 3.4), (50, 2.6), (40, 1.8)],
                back=[(100, 3.8), (64, 4.6), (45, 4.4), (30, 3.9), (20, 3.8), (12, 2.4)],
                most=132,
                bare=88,
                pts=EVEN + [(81, 55), (-81, 55), (180, 15.5)],
            ),
            **k,
        }
    )


ARCH = F((0, 82), (9, 82), (15.8, 80), (19.6, 71), (21.6, 61))


# ---- a round knot high on the back of the crown
def topbun(h):
    return h.add(dome((0, 96.5, -34.5), 14.8, (0, 0.5, -1), 9, (36, 72, 108, 148)))


@hair(18, "Ballerina bun")
def f():
    return topbun(neat(ARCH))


@hair(103, "Ballerina sweep")
def f():
    return topbun(
        neat(
            swept(),
            ear(),
            part=parting(9, 85, 2.6),
            back=[(100, 3.8), (64, 4.6), (45, 4.4), (30, 4), (20, 4.1), (12, 3)],
        )
    )


# ---- combed up the back, the ends stand up behind the crown
@hair(1, "Cockatoo sweep")
def f():
    return crest(neat(swept(12.5, 86, bow=1.0), part=parting(12.5, 86, 2.6)))


def lock(low=38):
    return [
        (73, low + 1),
        (78, low, 1),
        (86, 48),
        (96, 52.5),
        (106, 49),
        (118, 38),
        (136, 22.5),
        (155, 12.5),
        (180, 8.5),
    ]


@hair(91, "Fan-up bangs")
def f():
    return crest(neat(bangs(mid=0.8), lock(37)))


# ---- a thick roll up the back
@hair(109, "Big roll sweep")
def f():
    return neat(swept(10, 86, bow=0.5), ear(), part=parting(10, 86, 2.6)).add(
        roll(
            [
                (0, 24, -19),
                (-1.5, 42, -32),
                (1, 62, -37.5),
                (1.5, 82, -37),
                (0, 96, -28),
                (-1, 94, -14),
            ],
            [(0, 0), (0.2, 7.4), (0.45, 9.8), (0.68, 11.6), (0.88, 7), (1, 0)],
            [0, 0.2, 0.44, 0.68, 0.88, 1],
            8,
            0.85,
            (0, 0.6, -1),
        )
    )


@hair(26, "High tail bangs")
def f():
    return neat(bangs(), lock(39), most=131).add(
        roll(
            [
                (0, 84, -13),
                (0, 98, -20),
                (0, 99, -31),
                (0, 83, -38.5),
                (0, 58, -39),
                (0, 36, -36),
                (0, 18, -31),
            ],
            [(0, 5), (0.17, 8.6), (0.36, 11.4), (0.58, 11.4), (0.8, 8.6), (0.92, 5.4), (1, 0)],
            [0, 0.15, 0.3, 0.47, 0.68, 0.89, 1],
            7,
            0.8,
            (0, 0.7, -0.7),
        )
    )


# ---- one round bun low at the back
def lowbun(h, r=12.8):
    return h.add(dome((0, 32, -36.5), r, (0, 0, -1), 8, (36, 72, 108, 146)))


def tent(top=87, low=44):
    return F(
        (0, top - 2.4),
        (4, top),
        (8.6, top - 2.6),
        (13, top - 11.5),
        (17.2, 63.5),
        (20, 54),
        (22.4, low),
    )


WING = [(79, 41.5), (92, 43), *REAR]
FULL = dict(
    top=4.6,
    front=4,
    side=[(100, 4.6), (64, 5), (54, 4), (43, 2)],
    lumps=[(62, 64, 9, 1.6), (-62, 64, 9, 1.6)],
)


@hair(2, "Low bun wings")
def f():
    return lowbun(neat(tent(), WING, **FULL))


@hair(92, "Helmet and bun")
def f():
    return lowbun(
        neat(
            F((0, 61.5), (12, 60.8), (20, 59)),
            [(80, 57), (96, 54.5), (113, 42), *REAR[1:]],
            top=4.8,
            front=4,
            side=[(100, 4.4), (66, 4.4), (52, 2.6)],
        ),
        12.2,
    )


# ---- two plaits of a few thick knots, down to the collar
def plait(h, s):
    h.add(
        strung(
            [
                (16.2 * s, 40, -14, 3.6),
                (19.3 * s, 20, -14.6, 7),
                (23 * s, 0.5, -14.8, 7.4),
                (26.8 * s, -19.5, -13.6, 7.2),
            ],
            (32.6 * s, -35, -11),
        )
    )


BEHIND = [
    (79, 41.5),
    (91, 42.5),
    (104, 39.5),
    (116, 29.5),
    (129, 21),
    (150, 15.5),
    (180, 12),
]  # the hair comes down over the first knot
KNOT = [(s * d, h, 8, a) for d, h, a in ((124, 32, 2.6),) for s in (-1, 1)]  # and is thicker there


def braided(line, **k):
    return sides(
        neat(
            line,
            BEHIND,
            **{
                **FULL,
                "back": [(100, 3.8), (64, 4.6), (45, 4.4), (30, 4), (20, 4), (12, 4.6)],
                "lip": (0.8, 0.25, 0.85),
                "bare": 999,
                "most": 134,
                "tuck": lambda d, h: (
                    -0.5 - min(max((48 - h) / 24, 0), 1) if 88 < abs(d) < 106 else None
                ),
                **k,
                "lumps": KNOT + list(k.get("lumps", FULL["lumps"])),
            }
        ),
        plait,
    )


@hair(28, "Bead braids")
def f():
    return braided(tent())


@hair(111, "Bead braids bangs")
def f():
    return braided(
        F((0, 60.5), (10, 60.3), (15.5, 59), (19, 52), (22, 45)),
        front=3.8,
        side=[(100, 4.4), (62, 4.6), (53, 3.6), (43, 2)],
        lumps=(),
    )


# ---- one low tail with a tie
def lowtail(h):
    return tied(
        h,
        [(0, 46, -20), (0, 40, -29), (0, 28, -35), (0, 8, -37), (0, -16, -34), (0, -35, -28)],
        [(0, 4), (0.2, 5.4), (0.46, 9.2), (0.7, 8.8), (0.9, 5), (1, 0)],
        [0.12, 0.36, 0.6, 0.86, 1],
        7,
        1,
        (0, 0.7, -0.7),
        at=0.42,
        more=1.2,
        wide=3.6,
    )


@hair(9, "Nape tail curtains")
def f():
    return lowtail(
        neat(
            F((0, 87), (7, 86.4), (13, 82), (17.8, 73), (20.2, 62), (20.9, 52)),
            [
                (61, 42),
                (67, 28.5, 1),
                (76, 42),
                (88, 45.5),
                (101, 42.5),
                (118, 33),
                (138, 19),
                (158, 12),
                (180, 8.5),
            ],
            **{**FULL, "side": [(100, 4.4), (64, 5), (50, 4.2), (38, 2.6), (28, 1.6)]},
            hug=[(0, 1), (50, 0.35), (74, 0.3), (92, 1), (180, 1)],
            lip=(0.7, 0.35, 0.6)
        )
    )


@hair(97, "Slick nape tail")
def f():
    return lowtail(
        neat(
            F((0, 89), (8, 88.6), (14, 85.5), (19, 75), (21.4, 63)),
            ear(43),
            top=2,
            front=1.7,
            side=1.7,
            back=[(100, 2), (64, 2.6), (40, 2.8), (12, 1.6)],
        )
    )


# ---- two bunches, low behind the ears
def flick(h, s):
    h.add(
        roll(
            [
                (12 * s, 33, -12),
                (21 * s, 26, -15),
                (29 * s, 12, -13),
                (33 * s, -4, -10),
                (39 * s, -14, -7),
                (45 * s, -13, -5),
            ],
            [(0, 4), (0.18, 5), (0.42, 7.4), (0.66, 8.4), (0.86, 5), (1, 0)],
            [0.04, 0.33, 0.62, 0.86, 1],
            6,
            1,
            (0, 0, 1),
        )
    )


@hair(19, "Flick tails sweep")
def f():
    return sides(
        neat(
            swept(9, 86, -22, 51, -0.5),
            part=parting(9, 86, 2.6),
            top=4.2,
            front=3.6,
            side=[(100, 4.2), (62, 4.4), (50, 3), (40, 2)],
            most=133,
        ),
        flick,
    )


@hair(104, "Flick tails bangs")
def f():
    return sides(neat(bangs(), lock(40), most=132), flick)


# ---- two high bunches at the sides, with ties
def bunch(h, p, r, ts, **k):
    return sides(h, lambda h, s: tied(h, [(x * s, q, z) for x, q, z in p], r, ts, 6, **k))


def ears(h):
    return bunch(
        h,
        [(17, 79, -3), (24, 84, -3), (30.5, 79, -3), (34, 54, -1.5), (32, 25, 0), (28.5, 2, 1)],
        [(0, 4.8), (0.2, 5.4), (0.42, 7.4), (0.66, 6.6), (0.9, 4), (1, 0)],
        [0.06, 0.27, 0.48, 0.7, 0.9, 1],
    )


@hair(78, "Puppy ears sweep")
def f():
    return ears(neat(swept(9, 86, -22, 51, -0.5), part=parting(9, 86, 2.6), most=141))


@hair(126, "Puppy ears zigzag")
def f():
    return ears(
        neat(
            F((0, 76, 1), (5.2, 54, 1), (9, 75, 1), (14.6, 54, 1), (17.6, 71, 1), (20.6, 59, 1)),
            ear(),
            most=141,
        )
    )


# plump ones that curl back in
def plump(h):
    return bunch(
        h,
        [(17, 78, -4), (24, 81, -4), (30, 73, -3.5), (32.4, 57, -1.5), (31, 41, 2), (28, 29, 7)],
        [(0, 4.2), (0.17, 4.6), (0.32, 6.2), (0.5, 7.4), (0.68, 6.2), (0.84, 3.8), (1, 0)],
        [0.05, 0.28, 0.46, 0.66, 0.84, 1],
        more=0.9,
    )


@hair(114, "Perky bunches")
def f():
    return plump(
        neat(F((0, 84.5), (8, 84), (14.5, 81), (19.4, 72), (21.6, 61)), ear(), top=3.2, most=141)
    )


@hair(46, "Perky bunches sweep")
def f():
    return plump(
        neat(
            F(
                (-21.8, 56),
                (-19.6, 64),
                (-17.2, 69, 1),
                (-15, 59.5, 1),
                (-6, 62.5),
                (3, 66.5),
                (9, 71.5),
                (13, 79, 1),
                (16, 71),
                (19.4, 64),
                (21.8, 56),
            ),
            most=137,
        )
    )
