# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.
"""Eyes 30 to 59, plus 60 (blink) and 61 (laughing shut). x=0 is the ear side, x=100 the nose side, y runs down."""

from registry import *
import numpy as np, math


def arc(x, y, rx, ry, a, b, n=28, turn=0):
    """points on an oval; degrees: 0 = nose side, 90 = top, 180 = ear side. turn > 0 lifts the ear side"""
    return spin(
        [
            (x + rx * math.cos(math.radians(t)), y - ry * math.sin(math.radians(t)))
            for t in np.linspace(a, b, n)
        ],
        turn,
        x,
        y,
    )


def spin(q, deg, x=50, y=50):
    c, s = math.cos(math.radians(deg)), math.sin(math.radians(deg))
    return [(x + (a - x) * c - (b - y) * s, y + (a - x) * s + (b - y) * c) for a, b in q]


def cur(*seg):
    """soft curves joined with hard corners"""
    o = []
    for s in seg:
        o += [tuple(map(float, a)) for a in (smooth(s, False, 14) if len(s) > 2 else s)]
    return [a for i, a in enumerate(o) if i == 0 or math.dist(a, o[i - 1]) > 0.05]


def line(p, q, w, c=BLACK, caps=(1, 1)):
    """a line with crisp corners; w: one width or widths spread along it; caps: round start, round end"""
    q = np.array(q, float)
    d = np.diff(q, axis=0)
    l = np.hypot(*d.T)
    L = np.r_[0, np.cumsum(l)] / l.sum()
    W = (
        np.interp(L, np.linspace(0, 1, len(w)), w)
        if isinstance(w, (list, tuple))
        else np.full(len(q), float(w))
    )
    n = np.c_[-d[:, 1], d[:, 0]] / l[:, None]
    a = np.r_[n[:1], n]
    b = np.r_[n, n[-1:]]
    m = a + b
    m /= np.maximum(np.hypot(*m.T), 1e-6)[:, None]
    m *= (W / 2 / np.clip((m * b).sum(1), 0.42, 1))[:, None]
    A, B = q + m, q - m

    def draw(D):
        for i in range(len(q) - 1):
            D.polygon(p._q([A[i], A[i + 1], B[i + 1], B[i]]), fill=255)
        for i, on in ((0, caps[0]), (len(q) - 1, caps[1])):
            if on:
                r = W[i] / 2
                D.ellipse(
                    [
                        (q[i, 0] - r) * p.fx,
                        (q[i, 1] - r) * p.fy,
                        (q[i, 0] + r) * p.fx,
                        (q[i, 1] + r) * p.fy,
                    ],
                    fill=255,
                )

    p._put(draw, c)


def ball(p, x, y, r, k=0.58, dx=0, dy=0, clip=None):
    """iris and pupil, kept inside clip; 1.09 makes them round on the head"""
    if clip:
        p.inside(clip, False)
    p.oval(x, y, r, r * 1.09, IRIS)
    p.oval(x + dx, y + dy, r * k, r * k * 1.09, BLACK)
    p.inside(None)


def frame(p, out, inn, *b, **k):
    """closed eye: black outer form, white inner form, iris inside"""
    p.shape(out, BLACK, False)
    p.shape(inn, WHITE, False)
    ball(p, *b, clip=inn, **k)


def lash(p, a, b, w=11, bend=1.2, tip=7):
    """short and sturdy, a little curved; starts at a (inside the rim), ends at b"""
    tip = max(tip, 7.5)
    a, b = np.array(a, float), np.array(b, float)
    d = b - a
    m = (a + b) / 2 + bend * np.array([-d[1], d[0]]) / np.hypot(*d)
    line(p, cur([a, m, b]), [w, (w + tip) / 2 + 0.8, tip])


def size(p, k, dy=0):
    """makes the finished eye smaller around the middle, dy moves it down"""
    w, h = p.im.size
    q = p.im.resize((round(w * k), round(h * k)), Image.NEAREST)
    p.im = Image.new("RGBA", (w, h), CLEAR)
    p.im.paste(q, ((w - q.width) // 2, (h - q.height) // 2 + round(dy * p.fy)))


def deep(q):
    return list(q) + [(q[-1][0], 110), (q[0][0], 110)]  # everything below a lid


def dome(x, y, rx, h, k=2.25, n=40):
    """a dome over a flat floor at height y; k above 2: fuller than a half circle"""
    t = np.linspace(0, math.pi, n)
    return [
        (
            x - rx * np.sign(math.cos(a)) * abs(math.cos(a)) ** (2 / k),
            y - h * math.sin(a) ** (2 / k),
        )
        for a in t
    ]


def bun(x, y, rx, up, down, ku=2.2, kd=3.4):
    """a closed round form with its own height and fullness above and below the height y"""
    return dome(x, y, rx, up, ku) + [
        (2 * x - a, 2 * y - b) for a, b in dome(x, y, rx, down, kd)[1:-1]
    ]


def slope(q, k=0.1, x=55):
    """lets a form sink towards the nose, upright lines stay upright"""
    return [(a, b + (a - x) * k) for a, b in q]


def soft(*q):
    return smooth(q, True)


@eye(30, "Secret Smoulder")
def f(p):
    T = lambda q: spin(q, 7)
    lo, li = (14, 53), (97, 58)
    a, b = (23, 54), (87, 58)
    lash(p, (24, 47), (2.5, 34), 14, 0.8, 6.5)
    frame(
        p,
        T(cur([lo, (28, 36), (54, 28), (80, 38), li], [li, (80, 78), (57, 86), (31, 78), lo])),
        T(cur([a, (38, 47), (57, 44.5), (74, 48), b], [b, (75, 70), (56, 77), (36, 70), a])),
        58,
        51,
        18,
        0.62,
    )


@eye(31, "Long Day Stare")
def f(p):
    lid = cur([(12.5, 60), (14, 46), (27, 39.5), (52, 36.5), (76, 34), (87, 39.5), (88.5, 55)])
    w = lid + cur([(88.5, 55), (86, 71), (73, 82), (51, 85), (28, 81.5), (15.5, 72), (12.5, 60)])
    p.shape(w, WHITE, False)
    ball(p, 55, 49, 14, 0.6, clip=deep(lid))
    line(p, lid, [9.5, 11, 11.5, 11, 9.5])


@eye(32, "Little Bridge")
def f(p):
    ball(p, 52, 56, 20)
    line(
        p,
        cur(
            [
                (21, 75),
                (21, 57),
                (28, 42),
                (39, 33.5),
                (52, 31),
                (65, 33.5),
                (76, 42),
                (83, 57),
                (83, 75),
            ]
        ),
        9.5,
    )


@eye(33, "Daydream Glance")
def f(p):
    q = arc(55, 59, 33, 34.5, 0, 360)
    p.shape(q, WHITE, False)
    ball(p, 62, 51, 26, 0.62, 1, -1, clip=q)
    line(p, arc(55, 59, 33, 34.5, -24, 214), [8.5, 10, 10.5, 10, 8.5])


@eye(34, "Grumbly Half Moon")
def f(p):
    p.shape(spin(bun(70, 60, 25, 20, 5.5, 2.05, 5), 6, 70, 58), BLACK, False)


@eye(35, "Three Cheers")
def f(p):
    for a, b in (((27, 43), (13, 31)), ((21, 56), (7.2, 48)), ((19, 69), (7.2, 66.5))):
        lash(p, a, b, 9.5, 1, 7)
    frame(
        p,
        slope(dome(58, 84, 39, 59, 2.15), 0.065),
        slope(dome(58, 74.5, 29.5, 41, 2.2), 0.065),
        61,
        55.5,
        24.5,
        0.64,
        1,
        -1,
    )


@eye(36, "Cool Slit")
def f(p):
    leaf = lambda a, b: spin(
        [(x, 51 + (y - 51) * (1 - 0.004 * (x - 50))) for x, y in bun(50, 51, a, b, b, 1.95, 1.95)],
        8,
    )
    frame(p, leaf(45.5, 17.3), leaf(35, 8.8), 55, 51.5, 13.5)


@eye(37, "Bright Edge")
def f(p):
    a, b, c, d = (18, 67), (11, 43.5), (90.5, 63), (82, 74)
    lid = cur([b, (29, 33.5), (54, 37), (77, 49), c])
    w = [a] + lid + [d]
    p.shape(w + cur([d, (68, 82.5), (50, 84.5), (32, 79), a]), WHITE, False)
    ball(p, 55, 56, 22, 0.6, clip=deep(lid))
    line(p, w, [9.5, 11, 13, 13, 12.5, 11, 9])


@eye(38, "Morning Grumble")
def f(p):
    frame(
        p,
        bun(50, 64, 42.5, 40, 17, 2.2, 3),
        bun(50, 61.5, 33, 21.5, 10, 2.3, 3),
        50,
        53.5,
        25,
        0.62,
    )


@eye(39, "Gentle Giant")
def f(p):
    T = lambda q: spin(q, -7, 50, 56)
    frame(
        p,
        T(arc(50, 57.5, 44, 37, 0, 360)),
        T(bun(51, 62, 35.5, 23.5, 24.5, 2.5, 2.5)),
        55.5,
        60.5,
        23.5,
        0.62,
        0,
        -1,
    )


@eye(40, "Salon Queen")
def f(p):
    lash(p, (22, 57), (7.5, 46))
    lash(p, (20, 71), (7, 67))
    p.shape(slope(dome(57, 81, 40, 57, 2.15), 0.065), BLACK, False)
    q = slope(dome(57, 81.3, 28.5, 41, 2.2), 0.065)
    p.shape(q, WHITE, False)
    ball(p, 57, 62, 24.5, 0.66, clip=q)


@eye(41, "Iron Brim")
def f(p):
    ball(p, 56, 58, 17.5)
    line(p, [(26, 41), (64, 41), (90, 61)], [13.5, 14.5, 14.5, 12, 9.5])


@eye(42, "Velvet Evening")
def f(p):
    lash(p, (28, 37), (11, 26))
    lash(p, (19, 50), (6.8, 44.5))
    inn = cur([(18, 57), (34, 49.5), (54, 47), (74, 49.5), (90, 57)]) + arc(
        54, 54, 36, 24.5, -9, -171
    )
    frame(p, arc(54, 54, 43, 33, 0, 360), inn, 54, 56, 22, 0.62)


@eye(43, "Not Amused")
def f(p):
    y = 30
    frame(
        p,
        [(4.5, y - 1)] + arc(50, y, 45.5, 53, 180, 360) + [(95.5, y - 1)],
        arc(50, y + 9.5, 36, 34, 180, 360),
        50,
        y + 9.5,
        22.5,
        0.6,
    )


@eye(44, "Night Shift")
def f(p):
    T = lambda q: spin(q, -5)
    frame(
        p,
        T(bun(50, 54, 45.5, 31, 37, 2.3, 2.2)),
        T(bun(50, 51.5, 35.5, 15.5, 21.5, 2.3, 2.1)),
        52,
        48.5,
        20,
    )


@eye(45, "Silent Film Star")
def f(p):
    for a, b in (((25, 69), (9.5, 76)), ((33, 79), (21.5, 90)), ((47, 84), (42, 96))):
        lash(p, a, b, 10.5)
    x, y = 55, 54
    frame(p, arc(x, y, 36.5, 37.5, 0, 360), arc(x, y + 6, 28.5, 23.5, 0, 360, 60), x, 53.5, 22, 0.6)


@eye(46, "Wow Rings")
def f(p):
    x, y = 60, 58
    for t in (146, 166, 186):
        c, s = math.cos(math.radians(t)), -math.sin(math.radians(t)) * 1.09
        lash(p, (x + 33 * c, y + 33 * s), (x + 51.5 * c, y + 51.5 * s), 12.5, 1.2, 8)
    frame(p, arc(x, y, 35.5, 38.7, 0, 360), arc(x, y, 26.5, 28.9, 0, 360), x, y, 18.5, 0.6)


@eye(47, "Sour Candy")
def f(p):
    for b in ((51, 29), (47, 53), (51, 77)):
        line(p, [(91, 53), b], [8.5, 11, 11.5])


@eye(48, "Horizon Glow")
def f(p):
    y = 69
    lid = cur([(10, 65), (24, 44), (50, 34), (76, 44), (90, 65)])
    a = lid + [(90, y), (10, y)]
    p.shape(a, WHITE, False)
    ball(p, 50, 56, 21.5, 0.56, clip=a)
    line(p, lid, [9, 10, 10.5, 10, 9])


@eye(49, "Kind Droop")
def f(p):
    lid = cur([(93, 49), (84, 35), (66, 29), (44, 35), (25, 50), (11, 69)])
    p.shape(lid + cur([(11, 69), (26, 79), (52, 83), (80, 72), (93, 49)]), WHITE, False)
    ball(p, 59, 53, 22.5, clip=deep(lid[::-1]))
    line(p, cur(lid, [(11, 69), (24, 75)]), [9, 10, 10, 10.5, 11.5, 9])
    size(p, 0.97)


@eye(50, "One More Email")
def f(p):
    a, b, c, d = (10, 47.5), (90, 47.5), (18, 48), (82, 48)
    o = cur([a, (29, 38), (50, 34), (71, 38), b], [b, (71, 57), (50, 60.5), (29, 57), a])
    p.stroke(o, 12.5, BLACK, False)
    frame(
        p,
        o,
        cur([c, (34, 40.5), (50, 38.5), (66, 40.5), d], [d, (66, 53.5), (50, 55.5), (34, 53.5), c]),
        50,
        46.5,
        18.5,
    )
    line(p, cur([(31, 76.5), (50, 78.5), (69, 76.5)]), 9)


@eye(51, "Slow Morning")
def f(p):
    c = cur([(12, 50), (50, 47), (88, 50)])
    q = arc(50, 56, 42, 33.5, 0, 360)
    low = c + arc(50, 56, 42, 33.5, -8, -172)
    p.shape(low, WHITE, False)
    ball(p, 50, 56, 23, clip=low)
    line(p, c, 9.5)
    line(p, q, 9.5)


@eye(52, "Far Away")
def f(p):
    frame(
        p,
        soft(
            (5, 55),
            (10.5, 39),
            (28, 30),
            (50, 28),
            (72, 30),
            (89.5, 39),
            (95, 55),
            (89.5, 71),
            (73, 79),
            (50, 79),
            (27, 79),
            (10.5, 71),
        ),
        soft(
            (16, 55),
            (21, 45),
            (33, 40.5),
            (50, 39),
            (67, 40.5),
            (79, 45),
            (84, 55),
            (79.5, 64.5),
            (68, 68.5),
            (50, 66),
            (32, 68.5),
            (20.5, 64.5),
        ),
        50,
        44.5,
        18.5,
    )


@eye(53, "Wise Fork")
def f(p):
    lid = cur([(11, 68), (20, 53), (33, 41), (49, 36), (68, 40), (83, 50), (93, 63)])
    p.shape(lid + cur([(93, 63), (74, 77), (50, 81), (26, 78), (11, 68)]), WHITE, False)
    ball(p, 58, 56, 21.5, clip=deep(lid))
    line(p, lid, [9, 10, 11.5, 12, 11, 9])
    line(p, cur([(50, 34), (36, 31), (19, 35), (5, 46)]), [9, 9.5, 9, 8])
    size(p, 0.94, 1)


@eye(54, "Encore Arches")
def f(p):
    lash(p, (20, 65), (5.5, 59))
    x, y = 55, 74
    lid = arc(x, y, 36, 41, 8, 172)
    p.shape(lid + cur([lid[-1], (29, 78), (55, 83), (81, 78), lid[0]]), WHITE, False)
    ball(p, x, 58.5, 22.5, clip=deep(lid[::-1]))
    line(p, lid, 11.5)
    line(p, arc(x, y, 54, 60, 50, 130), 8.5)
    size(p, 0.95, 5)


@eye(55, "Little Worry")
def f(p):
    lash(p, (80, 51), (92, 34), 13, -1.5, 8.5)
    T = lambda q: spin(q, -4, 47, 60)
    frame(
        p,
        T(
            soft(
                (4.5, 61),
                (10, 46),
                (25, 37.5),
                (46, 36),
                (67, 38),
                (82, 46.5),
                (88, 61),
                (81, 77),
                (66, 86),
                (46, 88.5),
                (26, 86),
                (11, 77),
            )
        ),
        T(
            soft(
                (15, 61),
                (19.5, 52),
                (31, 47.5),
                (46, 46.5),
                (61, 47.5),
                (73, 52),
                (77.5, 61),
                (72, 71),
                (61, 76.5),
                (46, 78),
                (31, 76.5),
                (20, 71),
            )
        ),
        47,
        56.5,
        19,
    )


@eye(56, "Third Coffee")
def f(p):
    frame(
        p,
        slope(dome(50, 74, 45.5, 54, 2.1), 0.055, 50),
        slope(dome(50, 64, 34.5, 34, 2.15), 0.055, 50),
        52,
        46.5,
        23.5,
        0.6,
    )
    line(p, cur([(39, 86.5), (60, 88.7), (81, 89)]), 9)


@eye(57, "Grandpa Calm")
def f(p):
    ball(p, 52, 58, 22.5)
    p.rub([(20, 30), (84, 30), (84, 46), (52, 43), (20, 46)], False)
    line(
        p,
        cur([(13, 58), (22, 50), (35, 44), (52, 42), (69, 44), (82, 50), (91, 58)]),
        [10, 13, 14.5, 13, 10],
    )
    line(p, cur([(32, 28.5), (44, 24), (57, 22.5), (70, 24.5), (82, 29.5)]), 8.5)
    size(p, 0.9, 2)


@eye(58, "Red Carpet")
def f(p):
    lash(p, (31, 45), (14, 31.5))
    lash(p, (22, 55), (7, 47))
    a = (14.5, 65)
    lid = cur([a, (30, 46), (54, 36), (78, 42), (92, 61)])
    p.shape(lid + cur([(92, 61), (80, 79), (57, 85), (35, 80), a]), WHITE, False)
    ball(p, 59, 59, 23, clip=deep(lid))
    line(p, lid, [8, 12.5, 14.5, 13.5, 11, 9])
    line(p, cur([a, (23, 72.5), (34, 76)]), 8)


@eye(59, "Sunday Best")
def f(p):
    lash(p, (24, 56), (2.5, 46.5), 11.5, 1, 8)
    lid = cur(
        [(20.5, 70), (20.5, 58), (27, 45), (41, 36.5), (59, 35), (76, 41), (88, 53), (92, 67)]
    )
    lo = (23, 80.5)
    p.shape(lid + cur([lid[-1], (81, 79), (60, 84), (36, 82.5), lo]), WHITE, False)
    ball(p, 56.5, 57, 22.5, 0.6, clip=deep(lid))
    line(p, [(35.5, 81), lo] + lid, [10.5, 12.5, 12.5, 12.5, 12, 11, 9.5, 8.5])


@eye(60, "Soft Blink")
def f(p):
    line(p, cur([(10, 51), (29, 62), (53, 66), (76, 62), (92, 51)]), [9, 12, 12.5, 12, 9])


@eye(61, "Laughing Shut")
def f(p):
    line(
        p,
        cur([(12, 72), (20, 54), (33, 42), (51, 37.5), (69, 42), (82, 54), (90, 72)]),
        [10, 13.5, 14.5, 13.5, 10],
    )
