# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.
"""Eyes 0 to 29. x=0 is the outer end (ear), x=100 the inner end (nose)."""

from registry import *

A = 1.04
M = 10.5  # round on the face needs ry = A*rx; M = the usual bold line


def arc(x, y, r, a, b, ry=None, n=48):
    """points on an oval; 0 = inner side, 90 = top, 180 = outer side, 270 = bottom"""
    ry = ry or A * r
    return [
        (x + r * math.cos(math.radians(t)), y - ry * math.sin(math.radians(t)))
        for t in [a + (b - a) * k / n for k in range(n + 1)]
    ]


def bez(*q, n=20):
    """joined curves: point, handle, handle, point, handle, handle, point ..."""
    o = [q[0]]
    for i in range(0, len(q) - 3, 3):
        a, b, c, d = q[i : i + 4]
        for k in range(1, n + 1):
            t = k / n
            u = 1 - t
            o.append(
                tuple(
                    u**3 * a[j] + 3 * u * u * t * b[j] + 3 * u * t * t * c[j] + t**3 * d[j]
                    for j in (0, 1)
                )
            )
    return o


def iris(p, x, y, r, pupil=0.56):
    p.oval(x, y, r, A * r, IRIS)
    p.oval(x, y, r * pupil, A * r * pupil, BLACK)


def line(p, q, w=M):
    p.stroke(q, w, BLACK, False)


def fill(p, q, c=WHITE):
    p.shape(q, c, False)


def under(p, q, *a, **k):
    """an iris of which only the part below the lid q is seen"""
    q = sorted(q)
    p.inside([(-9, q[0][1])] + q + [(109, q[-1][1]), (109, 109), (-9, 109)], False)
    iris(p, *a, **k)
    p.inside(None)


def lash(p, x, y, u, v, w=10.5, e=7, bend=0.07):
    """short, sturdy, a little curved, thinner towards its end; bend > 0 = the end swings up"""
    e = max(e, 7.5)
    p.stroke(
        [(x, y), ((x + u) / 2 + (v - y) * bend, (y + v) / 2 + abs(u - x) * bend), (u, v)],
        [w, (w + e) / 2 + 0.6, e],
        BLACK,
    )


def tip(p, a, b, w=M, most=2.6):
    """sharp corner where the lines a and b both begin"""
    P = np.array(a[0], float)
    u, v = [(np.array(q[2]) - P) / np.hypot(*(np.array(q[2]) - P)) for q in (a, b)]
    m = -(u + v) / np.hypot(*(u + v))
    h = w / 2
    L = min(1 / max(math.sqrt((1 - u @ v) / 2), 0.05), most)

    def side(d):
        k = np.array([-d[1], d[0]])
        return P + k * h * (1 if k @ m > 0 else -1)

    fill(p, [side(u), P + m * h * L, side(v), P - m * h], BLACK)


def rim(q, t):
    """the points of line q moved outwards (to the left of its direction) by t, a list spread along the line"""
    q = np.array(q)
    g = np.gradient(q, axis=0)
    g /= np.hypot(*g.T)[:, None]
    k = np.interp(np.linspace(0, 1, len(q)), np.linspace(0, 1, len(t)), t)[:, None]
    return [tuple(a) for a in q + np.c_[g[:, 1], -g[:, 0]] * -k]


@eye(0, "Morning Fresh")
def f(p):
    d = bez((92, 88), (93, 53), (81, 32), (56, 32), (30, 32), (16, 51), (16, 84.5))
    g = [(16, 84.5), (40, 85.6), (92, 88)]
    fill(p, d)
    p.inside(d, False)
    iris(p, 59, 61, 25)
    p.inside(None)
    line(p, d, [9.5, 10, 11.5, 10, 9.5])
    line(p, g, 9.5)
    lash(p, 20, 57, 7, 49)
    tip(p, d[::-1], [(16, 84.5), (30, 85.2), (92, 88)], 9.5)
    tip(p, d, [(92, 88), (80, 87.4), (16, 84.5)], 9.5)


@eye(1, "Tiny Doll")
def f(p):
    x, y, r = 73, 58, 19.5
    iris(p, x, y, r)
    p.inside(arc(x, y, r + 0.5, 0, 360), False)
    fill(p, [(45, 30)] + bez((45, 62), (62, 52), (84, 52), (99, 62)) + [(99, 30)], BLACK)
    p.inside(None)
    lash(p, 59, 47, 45, 40, 8, 5)


@eye(2, "Easy Arch")
def f(p):
    iris(p, 52, 60, 21)
    line(p, bez((13, 51), (28, 29), (76, 29), (91, 51)), [9, 11, 11.5, 11, 9])


@eye(3, "Round Stare")
def f(p):
    p.oval(55, 57, 37.5, 37.5 * A, BLACK)
    p.oval(55, 57, 29.5, 29.5 * A, WHITE)
    iris(p, 55, 57, 18)


@eye(4, "Sunny Hood")
def f(p):
    iris(p, 57.5, 64, 22)
    line(p, arc(57.5, 63, 33.5, 0, 176))
    lash(p, 23, 55, 7.5, 49)


@eye(5, "Fierce Slant")
def f(p):
    l = bez((90, 62), (75, 51), (55, 43), (33, 40))
    under(p, l, 70, 67.5, 20)
    line(p, l, [11.5, 12.5, 12.5, 11])


@eye(6, "Clever Glance")
def f(p):
    a = bez((9, 45), (20, 33), (38, 29), (54, 32), (70, 35), (82, 44), (91, 57))
    b = bez((9, 45), (12, 58), (19, 69), (30, 75), (42, 81), (62, 82), (77, 80))
    fill(p, a + b[::-1])
    under(p, a, 55, 55, 17.5)
    line(p, a, [10, 12, 12.5, 12, 10])
    line(p, b, [9.5, 9, 8.5])
    tip(p, a, b, 10, 2.2)


@eye(7, "Great Gaze")
def f(p):
    p.oval(52, 58, 43, 39.5, BLACK)
    w = arc(52, 62, 34.5, 0, 360, 28.5)
    fill(p, w)
    p.inside(w, False)
    iris(p, 52.5, 55, 24, 0.6)
    p.inside(None)


@eye(8, "Puppy Look")
def f(p):
    a = bez((92, 43), (86, 34), (74, 31), (60, 31), (34, 31), (18, 48), (22, 80))
    fill(p, a[8:] + [(26, 86), (48, 88), (64, 60)])
    iris(p, 62, 61, 26)
    line(p, a, [8.5, 11, 11, 11, 9])


@eye(9, "Cool Shade")
def f(p):
    iris(p, 51, 63, 21.5)
    line(p, bez((14, 56), (22, 28), (80, 28), (88, 56)), [11, 20, 25, 20, 11])


@eye(10, "Stardust")
def f(p):
    x, y, r = 60, 60, 32
    iris(p, x, y, r, 0.7)
    line(p, arc(x, y, r, -8, 196), [2, 8, 12, 13.5, 12.5, 8, 2])

    def star(x, y, s, a=0.15, k=0.34):
        q = [
            (x + math.cos(a + i * math.pi / 2) * s, y + math.sin(a + i * math.pi / 2) * s * A)
            for i in range(4)
        ]
        c = lambda u: (x + (u[0] - x) * k, y + (u[1] - y) * k)
        fill(
            p,
            bez(q[0], *[v for i in range(4) for v in (c(q[i]), c(q[(i + 1) % 4]), q[(i + 1) % 4])]),
        )

    star(53, 53, 20.5)
    star(74, 76, 13, -0.1)
    lash(p, 35, 37, 22, 26, 10, 6)
    lash(p, 27, 47, 11, 38, 10, 6)
    lash(p, 24, 59, 7, 55, 10, 6)


@eye(11, "Drifting Arc")
def f(p):
    iris(p, 73, 66, 17.5)
    line(p, arc(70, 65, 30.5, 52, 206), [8, 11, 11.5, 11, 8])


@eye(12, "Gentle Muse")
def f(p):
    iris(p, 54.5, 57.5, 20.5)
    line(
        p,
        bez((92.5, 75), (86.5, 60), (75, 31.5), (50, 30), (27, 28.5), (14, 48), (17, 75)),
        [9, 9.5, 10, 10, 9],
    )


@eye(13, "Small Pip")
def f(p):
    fill(
        p,
        [
            (65 + u * 27.5, 56 + u * 2.6 + 1.5 * u * u + v * 13.6)
            for t in range(60)
            for a in [math.pi * t / 30]
            for u, v in [[math.copysign(abs(c) ** 0.92, c) for c in (math.cos(a), math.sin(a))]]
        ],
        BLACK,
    )


@eye(14, "Merry Creases")
def f(p):
    line(p, bez((90, 57), (78, 51), (61, 50), (48, 54)), [11.5, 11.5, 10.5, 9])
    p.stroke([(28, 50), (18, 49.5), (9, 47.5)], 7.5, BLACK)
    p.stroke([(28, 64), (20, 68.5), (12.5, 74.5)], 7.5, BLACK)


@eye(15, "Steady Look")
def f(p):
    p.oval(51, 58, 43, 31.5, BLACK)
    w = arc(51, 58, 33.5, 0, 360, 22)
    fill(p, w)
    p.inside(w, False)
    iris(p, 51, 58, 21.8)
    p.inside(None)


@eye(16, "Sinking Slant")
def f(p):
    l = [(90, 37), (25, 60)]
    under(p, l, 70, 62, 19.5)
    line(p, l, [12.5, 12.5, 11.5])


@eye(17, "Not Convinced")
def f(p):
    fill(
        p,
        bez((13, 54), (20, 74), (36, 83), (52, 83), (68, 83), (84, 74), (90, 54))
        + [(80, 42), (24, 42)],
    )
    iris(p, 52, 52, 23, 0.6)
    fill(
        p,
        bez(
            (6, 62),
            (8, 40),
            (24, 28),
            (52, 28),
            (80, 28),
            (94, 40),
            (96, 60),
            (96, 64),
            (91, 64),
            (90, 61),
            (86, 51),
            (78, 49),
            (52, 49),
            (26, 49),
            (17, 51),
            (12, 63),
            (10, 66),
            (6, 66),
            (6, 62),
        ),
        BLACK,
    )
    line(p, bez((24, 76), (38, 87), (66, 87), (80, 75)), [7, 9.5, 12, 9.5, 7])


@eye(18, "Simple Dot")
def f(p):
    iris(p, 72, 58, 20.5, 0.52)


@eye(19, "Cradled Gaze")
def f(p):
    a = arc(58, 55, 33.5, 146, 368)
    fill(p, a)
    iris(p, 57.5, 51.5, 22.5)
    line(p, a, [7.5, 9, 10.5, 11, 10.5, 9, 7.5])
    lash(p, 31, 80, 12, 90, 10.5, 7, -0.1)


@eye(20, "Party Evening")
def f(p):
    a = bez((92, 70), (92, 50), (78, 38), (56, 38), (34, 38), (21, 51), (22, 77))
    k = 33
    fill(p, a[:k] + rim(a[:k], [0, 5, 10, 13.5, 14.5, 14, 12])[::-1], SHADOW)
    iris(p, 57, 64, 20)
    line(p, a, [8.5, 10.5, 10.5, 10.5, 9.5])
    lash(p, 27, 51, 10, 40, 10.5, 6.5)
    lash(p, 20, 66, 6.5, 61, 10, 6.5)


@eye(21, "Long Day")
def f(p):
    line(p, [(89, 43), (43, 53)], [13, 13.5, 13])
    line(p, bez((88, 65), (75, 70.5), (59, 74), (45, 74.5)), [11, 11.5, 11])


@eye(22, "Little Trickster")
def f(p):
    s = lambda *q: bez(*[(x, y + 7) for x, y in q])
    fill(
        p,
        s(
            (3.3, 17),
            (16, 36),
            (30, 42),
            (48, 43),
            (60, 43.5),
            (74, 43),
            (80, 43),
            (101, 43),
            (101, 78),
            (80, 78),
            (70, 78),
            (60, 78),
            (50, 78),
            (26, 77),
            (9, 57),
            (3.3, 17),
        ),
        BLACK,
    )
    w = s(
        (18, 43),
        (28, 50),
        (38, 51.8),
        (50, 52),
        (64, 52.3),
        (74, 52),
        (80, 52),
        (91, 52),
        (91, 69),
        (80, 69),
        (70, 69),
        (60, 69),
        (50, 69),
        (35, 68.5),
        (24, 60),
        (18, 43),
    )
    fill(p, w)
    p.inside(w, False)
    iris(p, 67, 67.5, 15)
    p.inside(None)


@eye(23, "Sweet Doze")
def f(p):
    line(p, bez((91, 64), (82, 46), (50, 46), (37, 64)), [9, 16, 18, 16, 9])
    lash(p, 42, 55, 25, 49, 9, 6.5, 0.04)


@eye(24, "Cool Kitty")
def f(p):
    s = lambda *q: bez(*[(x, y + 3) for x, y in q])
    fill(
        p,
        s(
            (97, 79),
            (80, 48),
            (54, 37),
            (38, 40),
            (20, 43),
            (13, 56),
            (16, 69),
            (17, 76),
            (21, 79),
            (26, 79),
            (50, 79),
            (70, 79),
            (97, 79),
        ),
        BLACK,
    )
    w = s(
        (82, 70.5),
        (70, 57),
        (54, 49),
        (40, 51),
        (27, 53),
        (23, 60),
        (25.5, 66),
        (26.5, 69.5),
        (27, 70.5),
        (30, 70.5),
    )
    fill(p, w)
    p.inside(w, False)
    iris(p, 57, 63, 17.5, 0.62)
    p.inside(None)
    lash(p, 33, 49, 18, 38, 9.5, 6.5)
    lash(p, 20, 60, 7, 54, 9.5, 6.5)


@eye(25, "Stage Swirl")
def f(p):
    a = bez(
        (91, 51),
        (84, 40),
        (74, 33),
        (63, 33),
        (50, 33),
        (43, 43),
        (37, 54),
        (30, 67),
        (20, 76),
        (6, 67),
    )
    under(p, a[:32], 60, 57.5, 20)
    line(p, a, [10, 11.5, 12, 11.5, 10.5, 9, 8])


@eye(26, "Poker Face")
def f(p):
    line(p, [(31, 54), (92, 58)], 10)


@eye(27, "Proud Glance")
def f(p):
    a = bez((8, 48), (26, 25), (70, 23), (89.5, 65))
    b = bez((8, 48), (21, 77), (61, 90), (89.5, 65))
    w = a + b[::-1]
    fill(p, w)
    p.inside(w, False)
    iris(p, 59, 56, 21, 0.6)
    p.inside(None)
    line(p, a, [9.5, 11, 11.5, 11, 9.5])
    line(p, b, 9)
    tip(p, a, b, 9.5)
    tip(p, a[::-1], b[::-1], 9.5)


@eye(28, "Lucky Ring")
def f(p):
    fill(p, arc(58, 58, 33, -55, 235) + bez((39, 86), (48, 90), (68, 90), (77, 86)))
    iris(p, 58, 58, 22.3)
    line(p, arc(58, 58, 33, -55, 235), [8, 8.5, 9.5, 10.5, 9.5, 8.5, 8])
    lash(p, 23.5, 48, 7, 41.5, 10.5, 8)


@eye(29, "Misty Gaze")
def f(p):
    fill(p, arc(55, 60, 36, 0, 360, 30))
    a = bez(
        (92, 63),
        (92, 42),
        (76, 31),
        (56, 31),
        (32, 31),
        (18, 47),
        (19, 68),
        (20, 73),
        (21, 77),
        (24, 81),
    )
    iris(p, 58, 56, 23.5)
    line(p, a, [9, 11.5, 11.5, 11.5, 10, 8])
    lash(p, 19, 66, 8, 68, 11, 8, -0.07)
    lash(p, 23, 79, 12, 91, 10, 8, -0.05)
