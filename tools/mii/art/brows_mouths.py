# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.
"""Eyebrows 0-23 and mouths 0-36. Everything is planned the way it will be SEEN (x and y equally long, middle 50,50); the class Ink stretches it to the picture square."""

from registry import *
import re


def curve(d):
    """points along a path written as 'M x y  L x y  C x y x y x y'"""
    o = []
    for k, t in re.findall(r"([MLC])([^MLC]*)", d):
        v = np.array(t.replace(",", " ").split(), float).reshape(-1, 2)
        if k != "C":
            o += [tuple(q) for q in v]
            continue
        for a, b, c in zip(v[::3], v[1::3], v[2::3]):
            s = np.array(o[-1])
            for u in np.linspace(0, 1, 25)[1:]:
                o.append(
                    tuple(
                        (1 - u) ** 3 * s
                        + 3 * (1 - u) ** 2 * u * a
                        + 3 * (1 - u) * u * u * b
                        + u**3 * c
                    )
                )
    return o


def both(d):
    """a left half that ends at x=50, and its mirror image"""
    h = curve(d)
    return h + [(100 - x, y) for x, y in h[::-1]]


def round_off(p, r):
    """a shape with straight sides whose corners are softened, each by its own amount"""
    p = np.array(p, float)
    o = []
    for i, q in enumerate(p):
        a, b = (
            q + (e - q) * min(r[i] / np.hypot(*(e - q)), 0.5)
            for e in (p[i - 1], p[(i + 1) % len(p)])
        )
        o += [
            tuple((1 - u) ** 2 * a + 2 * u * (1 - u) * q + u * u * b) for u in np.linspace(0, 1, 12)
        ]
    return o


def hung(d, deg):
    """some brows are turned by the game itself about their inner end, outer end up. The path is written as it lies ON THE FACE; this turns it back by the same angle"""
    r = math.radians(deg)
    q = np.array(curve(d)) - (104.3, 55.9)
    return [
        (104.3 + x * math.cos(r) + y * math.sin(r), 55.9 + y * math.cos(r) - x * math.sin(r))
        for x, y in q
    ]


def area(top, low):
    return top + low[::-1]  # between two lines that run the same way


def swell(w, t):
    """thickness along a line: runs evenly from value to value, with the bends smoothed away"""
    m = 60 * (len(w) - 1)
    v = np.interp(np.linspace(0, len(w) - 1, m + 1), range(len(w)), w)
    a = 2 * v[0] - v[60:0:-1]
    b = 2 * v[-1] - v[-2:-62:-1]
    k = np.hanning(103)[1:-1]
    return np.interp(
        t, np.linspace(0, 1, m + 1), np.convolve(np.r_[a, v, b], k / k.sum(), "same")[60:-60]
    )


class Ink:
    def __init__(s, p, k, z=1):
        s.p, s.k, s.z = p, k, z  # z: size of the whole drawing, lines keep their thickness

    def to(s, x, y):
        return 50 + (x - 50) * s.z, 50 + (y - 50) * s.z / s.k

    def at(s, pts):
        return s.p._q([s.to(*q) for q in pts])

    def fill(s, pts, c):
        s.p._put(lambda D: D.polygon(s.at(pts), fill=255), c)

    def clip(s, pts=None):
        s.p.inside(pts and [s.to(*q) for q in pts], False)

    def spot(s, x, y, rx, ry, c):
        s.p.oval(*s.to(x, y), rx * s.z, ry * s.z / s.k, c)

    def glow(s, x, y, rx, ry, c, f=1.0):
        s.p.fade(*s.to(x, y), rx * s.z, ry * s.z / s.k, c, f)

    def line(s, d, w, c, ends=(0, 0), loop=False, sharp=True):
        """a line with an even look. w: thickness or list of thicknesses. ends: 0 cut square, 1 round, between = blunt. sharp: pointed corners"""
        q = np.array(curve(d) if isinstance(d, str) else d, float)
        q = q[np.r_[True, np.hypot(*np.diff(q, axis=0).T) > 1e-6]]
        if loop and np.hypot(*(q[0] - q[-1])) > 1e-6:
            q = np.r_[q, q[:1]]
        dq = np.diff(q, axis=0)
        L = np.hypot(*dq.T)
        t = np.r_[0, np.cumsum(L)] / L.sum()
        u = dq / L[:, None]
        n = np.c_[-u[:, 1], u[:, 0]]
        N = len(n)
        if isinstance(w, (list, tuple)):
            r = swell(w, t) / 2 / s.z
        else:
            r = np.full(len(q), w / 2 / s.z)
        P = []
        for i in range(N):
            a, b = q[i] - u[i] * 0.3 * (i > 0), q[i + 1] + u[i] * 0.3 * (i < N - 1)
            P.append([a + n[i] * r[i], b + n[i] * r[i + 1], b - n[i] * r[i + 1], a - n[i] * r[i]])
        for i in range(0 if loop else 1, N):
            a, b = n[i - 1], n[i]
            m = a + b
            h = m @ m / 2
            for g in (1, -1):
                tip = [q[i] + g * m / h * r[i]] if sharp and h > 0.18 else []
                P.append([q[i], q[i] + g * a * r[i], *tip, q[i] + g * b * r[i]])
            if not sharp:
                P.append(
                    [
                        q[i] + r[i] * np.array([math.cos(f), math.sin(f)])
                        for f in np.linspace(0, 6.283, 40)
                    ]
                )
        if not loop:
            for e, c0, ax, no, rr in (
                (ends[0], q[0], -u[0], n[0], r[0]),
                (ends[1], q[-1], u[-1], n[-1], r[-1]),
            ):
                if e:
                    h = 1 if e == 1 else 0.6
                    P.append(
                        [
                            c0
                            + no * rr * np.sign(math.cos(f)) * abs(math.cos(f)) ** h
                            + ax * rr * e * abs(math.sin(f)) ** h
                            for f in np.linspace(0, math.pi, 40)
                        ]
                    )
                    P.append(
                        [
                            c0 + no * rr * 0.9 - ax * 0.6,
                            c0 + no * rr * 0.9 + ax * 0.6,
                            c0 - no * rr * 0.9 + ax * 0.6,
                            c0 - no * rr * 0.9 - ax * 0.6,
                        ]
                    )

        def draw(D):
            for a in P:
                D.polygon(s.at(a), fill=255)

        s.p._put(draw, c)


def trim(i, l, r=None):
    """wipes away what is left of x=l and right of x=r, where a corner would only be a thread; best on the border between two pixels of a game (32 across)"""
    r = 100 - l if r is None else r
    for a, b in ((-50, l), (r, 150)):
        i.fill([(a, -50), (b, -50), (b, 150), (a, 150)], CLEAR)


def drawn(maker, k):
    """number and name as usual, but the function gets an Ink"""

    def make(n, name, z=1):
        return lambda fn: maker(n, name)(lambda p: fn(Ink(p, k, z)))

    return make


B = drawn(brow, 0.905)
M = drawn(mouth, 0.7285)


# ---------------------------------------------------------------- eyebrows: inner end on the right, outer end on the left. Lashes begin at about y=60
@B(0, "Gentle bow")
def f(i):
    i.line("M 93 56.5 C 79 42 57 32.5 37 32.5 C 23 32.5 13 38 6.5 48", 9.5, SOLID, SOFT)


@B(1, "Painted sweep")
def f(i):
    i.line(
        "M 85 54 C 73 44 56 23 36 22 C 21 21.5 10 31 4 45.5",
        [23, 21, 16, 10, 6, 4.5],
        SOLID,
        (1, 1),
    )
    trim(i, 2.45)


@B(2, "Firm beam")
def f(i):
    i.line("M 94.2 48.5 L 5.8 48.5", 28, SOLID)


@B(3, "Grand opera")
def f(i):
    i.line("M 93 60 C 80 50 66 16 40 15 C 26 14.5 14.5 22 7.5 37", 8, SOLID, SOFT)


@B(4, "Stern gate")
def f(i):
    i.fill(
        round_off(
            curve("M 90 30.5") + curve("M 95 62 C 70 58 40 46 12 47") + [(3.5, 41), (6, 32)],
            [7, 9] + [0] * 24 + [5, 6],
        ),
        SOLID,
    )


@B(5, "Mighty rooftop")
def f(i):
    i.line("M 12.5 50 L 50 29 L 87.5 50", 31, SOLID)


@B(6, "Hero blade")
def f(i):
    i.fill(round_off([(94, 51.5), (18, 9.5), (3.5, 41), (91, 64)], [2] * 4), SOLID)


@B(7, "Little hop")
def f(i):
    i.line("M 93 49 C 87 34 75 28 61.5 28 C 47 28 34 36 27 52", 9.5, SOLID)


@B(8, "Kindly hill")
def f(i):
    i.line(
        hung("M 92 50.5 C 79 43.5 63 38.5 47 38.5 C 36 38.5 27 40 18 43", 22.5),
        [15, 16.5, 18.5, 21.5, 25.5, 28.5, 29],
        SOLID,
        (0, 1),
    )


@B(9, "Proud flag")
def f(i):
    i.line("M 92.5 53 C 78 42 56 34 37 33 C 25 32.5 15 34.5 7.5 39", [15, 16, 17, 18, 18], SOLID)


@B(10, "Cross stick")
def f(i):
    i.line("M 92.5 60 L 7.5 17", 8.5, SOLID)


@B(11, "Cosy caterpillar")
def f(i):
    i.line(
        "M 78.5 48 C 70 33 53 22.5 35 23 C 21 23.5 10 31 4 43",
        [32, 29, 22, 15, 9, 4.5],
        SOLID,
        (1, 1),
    )
    trim(i, 2.45)


@B(12, "Tough corner")
def f(i):
    i.fill([(93, 41), (30, 25), (1.5, 58.5), (36, 49.5), (96.5, 64)], SOLID)
    trim(i, 5.84)


@B(13, "Hanging bowl")
def f(i):
    i.line("M 92.5 28.5 C 87 42 76 48.5 62.5 48.5 C 49 48.5 37 44 29.5 35", 9.5, SOLID)


@B(14, "Chunky roll")
def f(i):
    i.line("M 78 47.5 L 14.5 29.5", [32.5, 32, 27.5, 23, 20.5, 20.5], SOLID, (1, 1))


@B(15, "Lazy ripple")
def f(i):
    i.line(
        "M 95 50 C 85 55.5 73 53.5 61 47 C 49 41 39 37.5 28 38.5 C 18 39.5 10 44 5.5 51",
        [5.5, 13.5, 15.5, 14.5, 12.5, 10, 6],
        SOLID,
        (1, 0.6),
    )
    trim(i, 2.45)


@B(16, "String of pearls")
def f(i):
    q = np.array(curve("M 92 53 C 76 36 56 29 40 29 C 26 29 15 35 8 46"))
    d = np.r_[0, np.cumsum(np.hypot(*np.diff(q, axis=0).T))]
    for t in np.linspace(0, d[-1], 6):
        i.spot(np.interp(t, d, q[:, 0]), np.interp(t, d, q[:, 1]), 5, 5, SOLID)


@B(17, "Half rainbow")
def f(i):
    i.line("M 82 62 C 82 31 22 31 22 62", 20.5, SOLID)


@B(18, "Ruffled quill")
def f(i):
    i.fill(
        curve(
            "M 96.5 42 C 75 37 45 31 22 33 C 14 34 7 38 3 45 C 8 44.5 11 45 14 46.5 C 9 49 6 52.5 4.5 58 C 9 55.5 13 55 17 55.5 C 14 59 13 64 14 71 C 19 62 26 56 36 54 C 56 51.5 78 51.5 96.5 52.5"
        ),
        SOLID,
    )
    trim(i, 5.84)


@B(19, "Tidy classic")
def f(i):
    i.line(
        "M 95 53 C 76 46.5 54 39 38 36 C 24 33.5 12.5 36 4 45",
        [12, 12, 11, 9.5, 6.5, 4],
        SOLID,
        (0, 1),
    )
    trim(i, 2.45)


@B(20, "Heavy awning")
def f(i):
    i.line(
        hung("M 94 52 C 82 52 68 48 53 46 C 38 44 22 45 6 50", 11.25), [21, 21.5, 21, 19, 15], SOLID
    )


@B(21, "Sly check")
def f(i):
    i.fill([(96.5, 50), (33, 21), (1, 52), (36, 40), (96.5, 65.5)], SOLID)
    trim(i, 5.84)


@B(22, "Stage wave")
def f(i):
    i.line(
        "M 90 42 C 84 50 75 50.5 66 44 C 54 35 45 26 32 26 C 17 26 14 41 5 44",
        [13, 14.5, 15, 15, 13.5, 11, 5.5],
        SOLID,
        (1, 1),
    )


@B(23, "Bare skin")
def f(i):
    pass


# ---------------------------------------------------------------- mouths
T = 6
SOFT = (0.45, 0.45)
ROUND = (1, 1)  # the usual pen line, blunt ends, round ends


def lips(i, top, seam, low, cut=0):
    """closed lips from the left halves of three lines"""
    t, s, l = both(top), both(seam), both(low)
    i.fill(area(t, l), LIP)
    i.fill(area(t, s), DARKLIP)
    trim(i, cut)


def jaw(i, rim, paint, w=5.5):
    """an open mouth: dark inside, whatever paint() adds, and a black outline on top"""
    i.fill(rim, BLACK)
    i.clip(rim)
    paint()
    i.clip()
    i.line(rim, w, BLACK, loop=True)


def teeth(i, low, gaps=()):
    i.fill([(0, 0), (100, 0), (100, low), (0, low)], TOOTH)
    for x in gaps:
        i.line([(x, 0), (x, 100)], 4.5, BLACK)


def twice(i, d, w):
    """a small line and its mirror image"""
    for g in (0, 1):
        i.line([(100 - x if g else x, y) for x, y in curve(d)], w, BLACK, SOFT)


@M(0, "Soft leaf")
def f(i):
    lips(
        i,
        "M 8.5 47.5 C 22 41.5 36 38.5 50 38.5",
        "M 8.5 47.5 C 26 46.5 38 46 50 46",
        "M 8.5 47.5 C 18 57.5 34 63 50 63",
        10.53,
    )


@M(1, "Sweet bowl", 0.97)
def f(i):
    lips(
        i,
        "M 2.5 40 C 20 40 36 40.5 43 40.5 C 46.5 40.5 48 43.5 50 43.5",
        "M 2.5 40 C 20 47.5 36 50.5 50 50.5",
        "M 2.5 40 C 14 53 33 61.5 50 61.5",
        5.9,
    )


@M(2, "Small gasp")
def f(i):
    i.fill(both("M 50 39.5 C 43 39.5 37.5 45.5 37.5 52.5 C 37.5 59.5 43 62.5 50 62.5"), BLACK)


@M(3, "Bitten back")
def f(i):
    i.line("M 14 50 L 86 50", T, BLACK)
    twice(i, "M 9.4 34.5 C 16 43.5 16 55 9.4 64", T)
    trim(i, 7.24)


@M(4, "Cherry smooch")
def f(i):
    lips(
        i,
        "M 31 52 C 30.5 41 36 35 43.5 35 C 47 35 49 37 50 39.5",
        "M 31 52 L 50 52",
        "M 31 52 C 31.5 63 39.5 69.5 50 69.5",
    )


@M(5, "Hammock grin")
def f(i):
    lips(
        i,
        "M 4 42.5 C 20 46.5 35 48 50 48",
        "M 4 45 C 20 50.5 35 52 50 52",
        "M 4 45 C 4 49 7 50.5 12 52 C 25 56.5 37 58.5 50 58.5",
    )


@M(6, "Chitchat")
def f(i):
    jaw(
        i,
        both("M 50 43.5 C 39 43.5 31 48 28 56 C 26 62 28 66.5 34 66.5 L 50 66.5"),
        lambda: i.fill(both("M 0 0 L 0 62 C 34 55.5 42 53 50 53"), TOOTH),
        5,
    )


@M(7, "Prim top lip", 0.95)
def f(i):
    i.fill(
        both("M 6 57 L 6 54.5 C 22 52.5 32 43 41 43 C 45 43 48 45 50 47.5") + [(94, 57)], DARKLIP
    )
    trim(i, 8.45)


@M(8, "Wobbly hill", 0.93)
def f(i):
    i.line(both("M 6 49 C 11 52.7 17 54 24 54 C 36 54 40 46.5 50 46.5"), T, BLACK, ROUND)


@M(9, "Birdie smile")
def f(i):
    i.line(both("M 7 38.5 C 23 44.5 38 51.5 50 61.5"), T, BLACK, SOFT)


@M(10, "Proud pout", 0.92)
def f(i):
    i.line(
        both("M 4 56 C 18 54 27 45.5 38 45.5 C 44 45.5 47.5 47.5 50 50.5"),
        T,
        BLACK,
        SOFT,
        sharp=False,
    )


@M(11, "Rubber buns")
def f(i):
    for y, g in ((32.6, 1), (74.6, -1)):
        i.fill(
            both(
                f"M 50 {y} C 33 {y} 18.4 {y+3.6*g} 18.4 {y+12.4*g} C 18.4 {y+18*g} 25 {y+20*g} 36 {y+20*g} L 50 {y+20*g}"
            ),
            LIP,
        )
    d = abs((np.mgrid[0 : i.p.im.height, 0 : i.p.im.width][0] / i.p.fy - 50) * i.k - 3.6) - 1
    t = 0.9 * np.clip(1 - d / 17.5, 0, 1) ** 1.4
    c = np.asarray(i.p.im).copy()
    c[..., 0] = 255 * (1 - t)
    c[..., 1] = 255 * t
    i.p.im = Image.fromarray(c, "RGBA")  # darkest at the slit, plain lip colour at the far edges


@M(12, "Shivery lips", 0.93)
def f(i):
    i.line(
        [(6, 49.5), (16, 53.5), (31, 47), (47, 54.5), (60, 48), (76, 54), (94, 47.5)],
        T,
        BLACK,
        ROUND,
        sharp=False,
    )


@M(13, "Sealed shut")
def f(i):
    lips(i, "M 9 52 C 9 41 28 34 50 34", "M 9 52 L 50 52", "M 9 52 C 9 63 28 70.5 50 70.5")
    i.line("M 11 52 L 89 52", 7.5, BLACK, SOFT)


@M(14, "Rascal grin", 0.94)
def f(i):
    jaw(
        i,
        area(both("M 8 39 C 24 41.5 36 42.5 50 42.5"), both("M 8 39 C 15 56 32 65 50 65")),
        lambda: teeth(i, 100, gaps=(28, 50, 72)),
    )
    trim(i, 4.5)


@M(15, "Cool smirk", 0.95)
def f(i):
    i.line("M 0 54.5 L 46 54.5 C 66 54.5 82 50.5 95 38.5", T, BLACK)
    trim(i, 8.45)


@M(16, "Puppet jaw")
def f(i):
    i.line("M 14 45 L 86 45", 5.5, BLACK)
    twice(i, "M 18 35.5 C 12.5 47 10 63 13.5 79.5", 5.5)


@M(17, "Showtime")
def f(i):
    top, low = curve("M 11 35.5 C 22 41.5 36 44 50 44"), curve("M 5.5 50.5 C 18 60 34 65.5 50 65.5")
    m = lambda q: [(100 - x, y) for x, y in q[::-1]]
    i.fill(top + m(top) + m(low)[::-1] + low[::-1], BLACK)
    i.line([q for q in both("M 8 43 C 20 50.8 35 54.8 50 54.8") if 25.5 < q[0] < 74.5], 11.5, TOOTH)


@M(18, "Sulky tent")
def f(i):
    i.line(both("M 7.5 59.5 C 22 58 39 53.5 50 44.5"), T, BLACK, SOFT)


@M(19, "Good old smile")
def f(i):
    i.line(both("M 9.5 42.5 C 17 52 32 57 50 57"), T, BLACK, ROUND)


@M(20, "Hooked grumble")
def f(i):
    i.line("M 10.5 43 L 86 43 L 73.5 66", T, BLACK, SOFT)


@M(21, "Dimple cheeks")
def f(i):
    i.line(both("M 13.8 45.8 C 24 52 37 55 50 55"), T, BLACK)
    twice(i, "M 20 38 C 16 42.4 12.7 47.2 10.4 52.6", T)


@M(22, "Easy laugh")
def f(i):
    i.fill(both("M .8 40.5 C 12 55.5 30 65 50 65"), BLACK)
    i.clip(both("M 12 46 C 21 56 34 60 50 60"))
    teeth(i, 51.7)
    i.clip()
    trim(i, 3.95)


@M(23, "Poker line")
def f(i):
    i.line("M 15 50 L 85 50", T, BLACK, SOFT)


@M(24, "Diva wave", 0.92)
def f(i):
    wave = "M 5 46 C 14 52 22 54 31 54 C 41 54 43 49.5 50 49.5"
    lips(i, "M 5 45 C 18 41 34 37.5 50 37.5", wave, "M 5 46 C 14 62 32 69 50 69")
    i.line(both(wave), 5.5, BLACK, SOFT)


@M(25, "Kitty hooks")
def f(i):
    i.line(both("M 8 37.5 C 10 46.5 13 53.5 22 54 C 32 54.5 41 53 50 53"), T, BLACK, ROUND)


@M(26, "Little hello")
def f(i):
    jaw(
        i,
        area(both("M 27 54.5 C 34 52 38 42 50 42"), both("M 27 54.5 C 34 57 38 67.5 50 67.5")),
        lambda: teeth(i, 51),
        5,
    )
    trim(i, 23.7)


@M(27, "Movie star", 0.95)
def f(i):
    lips(
        i,
        "M 6.3 48 C 22 44.5 31 35.5 40.5 35.5 C 45.5 35.5 48 38 50 41",
        "M 6.3 48 C 22 51.5 34 49.5 42 51.5 C 45.5 52.5 47.5 54.5 50 54.5",
        "M 6.3 48 C 16 62.5 33 69.5 50 69.5",
        8.45,
    )


@M(28, "Sleepy bean")
def f(i):
    i.line("M 32 49.5 C 43 53.8 57 53.8 68 49.5", 17.5, BLACK, ROUND)


@M(29, "Red carpet", 0.93)
def f(i):
    top = both("M 5 43.5 C 5 38.5 11 38 18 38 C 31 38 40 39.5 50 39.5")
    i.fill(area(top, both("M 5 43.5 C 12 61 31 69 50 69")), LIP)
    i.fill(area(top, both("M 5 43.5 C 17 45.5 36 47.5 50 47.5")), DARKLIP)
    i.fill(
        area(
            both("M 12.5 44.5 C 24 46.5 38 47.5 50 47.5"),
            both("M 12.5 44.5 C 23 54 38 58.5 50 58.5"),
        ),
        TOOTH,
    )


@M(30, "Gloomy bow")
def f(i):
    i.line("M 9 58 C 19 48.5 35 44.5 50 44.5 C 65 44.5 81 48.5 91 59", T, BLACK, SOFT)


@M(31, "Tiny sneer")
def f(i):
    i.line([(44.5, 36), (32.5, 63), (69, 62)], T, BLACK, SOFT)


@M(32, "Side smooch")
def f(i):
    i.line(
        "M 60 37 C 49.5 33 41 37.5 41 44 C 41 50 48 53 55 53 C 48 53 41 56 41 62 C 41 68.5 49.5 73 60 69",
        5.5,
        BLACK,
        SOFT,
        sharp=False,
    )


@M(33, "Wise smile")
def f(i):
    i.line(both("M 11.5 45.5 C 24 50.5 37 52 50 52"), T, BLACK)
    twice(i, "M 16 37.5 L 8 51.5", T)
    i.line("M 34 66 L 66 66", 5, BLACK, SOFT)


@M(34, "Gritted teeth", 0.91)
def f(i):
    jaw(
        i,
        both("M 50 41 C 40 41 30 40 20 40 C 11 40 7 45 7 51.5 C 7 58 11 63 20 63 L 50 63"),
        lambda: teeth(i, 100, gaps=(28.5, 50, 71.5)),
        7.5,
    )


@M(35, "Dreamy dip", 0.93)
def f(i):
    i.line(both("M 6 53 C 12 48.7 19 46.5 27 46.5 C 37 46.5 41 53.5 50 53.5"), T, BLACK, ROUND)


@M(36, "Joyful roar", 0.93)
def f(i):
    def paint():
        i.fill(both("M 18 90 C 18 64.5 29 59.5 38 59.5 C 44 59.5 47 61 50 63"), LIP)
        i.fill(area(both("M 0 0 L 50 0"), both("M 0 45.5 C 22 48.5 36 50 50 50")), TOOTH)

    jaw(
        i,
        area(both("M 7 35.5 C 23 37.5 36 38.5 50 38.5"), both("M 7 35.5 C 10 61 29 75 50 75")),
        paint,
    )
