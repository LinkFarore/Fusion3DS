# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.
"""What the hairstyles of set 3a and 3b share: how thick the hair is (Shell), its underside (lining) and points of a fringe"""

from registry import *

D2 = math.pi / 180


def step01(x):
    x = min(max(x, 0.0), 1.0)
    return x * x * (3 - 2 * x)


class Shell:
    """how far a layer of hair stands off the head. front, side, back: a number or [(height, thickness), ...]; vol: (direction, height, width in degrees, width in height, amount); part: (direction, depth, width)"""

    def __init__(s, top=4, front=3, side=4, back=4, vol=(), part=(), left=None, right=None):
        s.top, s.f, s.b, s.l, s.r, s.vol, s.part, s.press = (
            top,
            front,
            back,
            side if left is None else left,
            side if right is None else right,
            vol,
            part,
            False,
        )

    def ev(s, p, h):
        if not isinstance(p, (list, tuple)):
            return p
        q = sorted(p)
        return float(pchip([a for a, _ in q], [b for _, b in q], h))

    def t(s, d, h):
        c = math.cos(d * D2)
        f = max(c, 0) ** 1.3
        b = max(-c, 0) ** 1.3
        q = (
            s.ev(s.f, h) * f
            + s.ev(s.b, h) * b
            + s.ev(s.l if math.sin(d * D2) < 0 else s.r, h) * (1 - f - b)
        )
        k = step01((h - 74) / 26)
        q = q * (1 - k) + s.top * k
        for a, g, wa, wh, am in s.vol:
            x = (d - a + 180) % 360 - 180
            q += am * math.exp(-((x / wa) ** 2) - ((h - g) / wh) ** 2) * step01((100 - h) / 12)
        for a, dep, wa in s.part:
            x = (d - a + 180) % 360 - 180
            q -= dep * math.exp(-((x / wa) ** 2)) * step01((100 - h) / 14)
        if s.press and h > 62:
            q = min(q, 1.2 + max(0, (74 - h) / 12) * max(q - 1.2, 0))
        return max(q, 0.7) if h >= 50 else q

    def at(s, d, h, more=0.0):
        if h >= 99.9:
            return np.array([0, 50 + s.t(d, 100) + more, 0])
        t = s.t(d, h) + more
        u = d * D2
        if h >= 50:
            return SKULL.point(u, Y(h), t)
        p = SKULL.point(u, Y(50))
        o = np.array([p[0], 0, p[2]])
        o = o + o / np.linalg.norm(o) * t
        return np.array([o[0], Y(h), o[2]])

    def normal(s, d, h):
        q = np.cross(s.at(d + 3, h) - s.at(d - 3, h), s.at(d, min(h + 3, 99.6)) - s.at(d, h - 3))
        return q / max(np.linalg.norm(q), 1e-6)


R0 = 24.0


def h2q(h):
    return R0 * math.acos(max((h - 50) / 50, -1)) if h > 50 else R0 * math.pi / 2 + (50 - h) * 0.48


def q2h(q):
    return (
        50 + 50 * math.cos(q / R0) if q < R0 * math.pi / 2 else 50 - (q - R0 * math.pi / 2) / 0.48
    )


def tidy(E):
    """cuts at one direction get two columns, a hair's breadth apart: the long side and the short side"""
    E = [list(p) for p in E]
    for k in range(1, len(E)):
        if E[k][0] < E[k - 1][0] - 1e-6:
            raise ValueError(f"edge runs backwards at {E[k-1]} {E[k]}")
    k = 0
    while k < len(E) - 1:
        j = k
        while j < len(E) - 1 and abs(E[j + 1][0] - E[k][0]) < 1e-6:
            j += 1
        if j > k and abs(E[j][1] - E[k][1]) > 5:
            if E[j][1] > E[k][1]:
                E[j][0] += 0.3
            else:
                E[k][0] -= 0.3
        k = j + 1 if j == k else j
    return E


JOWL = (
    (0, 14.5),
    (3, 18.8),
    (7, 22.0),
    (13, 24.4),
    (20, 26.0),
    (28, 25.8),
    (37, 25.2),
    (48, 25.0),
    (60, 25.0),
)


def cheek(q, h, gap=1.2):
    """hair beside the jaw also has to cover the widest faces: a point that lies nearer than gap to the skin of a face that is as wide as the widest ones everywhere moves outwards"""
    if not 1 < h < 52:
        return q
    w = float(pchip(*zip(*JOWL), h))
    m = 6.5 * (1 - h / 52)
    z = q[2] - m
    f = (
        abs(q[0] / w) ** 2.25
        + abs(z / ((22.7 if h > 14 else 21.4) - m if z > 0 else SKULL.back(h) + m)) ** 2.25
    ) ** (1 / 2.25)
    k = (1 + gap / w) / max(f, 0.5)
    if k <= 1:
        return q
    k = 1 + (k - 1) * step01((h - 1) / 7)
    return np.array([q[0] * k, q[1], m + z * k])


def lining(loop, at, V):
    """the underside of the hair, along its edge: loop = numbers of the points of the edge in order, at = (direction, height) of each. Close hair ends in the skin beside its edge (on the cheeks a little behind it, because they come forward below); hair that hangs free is filled up to the nape,
    so that nobody looks into a hollow, and its edge gets points of its own there. The underside looks down and a little to the front: darker than the outside, but not black. Gives points, directions, triangles
    """
    v = []
    n = []
    o = []
    N = len(V)
    M = len(loop)
    for k, (d, h) in zip(loop, at):
        p = V[k]
        d = (d + 180) % 360 - 180
        r = np.hypot(p[0], p[2])
        c = SKULL.point(d * D2, Y(max(h, 8)))
        g = step01((r - np.hypot(c[0], c[2]) + max(8 - h, 0) * 0.4 - 2.5) / 8) if h < 52 else 0
        m = np.array([-p[0] / r * 0.3 * (h < 52), -0.75, 0.5])
        m = m if h >= 52 or abs(d) > 46 else np.array([-math.copysign(0.45, d), -0.2, 0.8])
        m /= np.linalg.norm(m)  # the inner side of a lock that lies on the face looks at the viewer
        q = (
            SKULL.point(d * D2, Y(min(h + 3, 99)), -0.4)
            if h >= 52
            else SKULL.point(
                math.copysign(
                    abs(d)
                    + (52 - h) * 0.5 * step01((100 - abs(d)) / 20) * step01((abs(d) - 34) / 14)
                    + g * max(0, 110 - abs(d)) * 0.8,
                    d,
                )
                * D2,
                Y(h + 2 + g * max(0, 26 - h)),
                -1.0,
            )
        )
        a = k
        if g > 0.12:
            a = N + len(v)
            v.append(p)
            n.append(m)
        o.append((a, N + len(v)))
        v.append(q)
        n.append(m)
    return (
        v,
        n,
        [
            t
            for k in range(M)
            for a, c, b, d in [o[k] + o[(k + 1) % M]]
            for t in (
                ((a, c, d), (a, d, b)) if (at[k][0] + 180) % 360 < 180 else ((a, c, b), (c, d, b))
            )
        ],
    )  # both sides alike


def fx(x):
    return math.copysign(math.asin(min(abs(x), 1) ** 1.125) / D2, x)


def X(*p):
    """points of a fringe as seen from the front: (-1 .. 1 across the face, height)"""
    return [(fx(q[0]),) + tuple(q[1:]) for q in p]


def front(*p):
    """points of the fringe as seen from the front: (-1 .. 1 across the head, height)"""
    o = []
    for x, h in p:
        r = (1 - min(max(h - 52, 0) / 48, 1) ** 2.25) ** 0.5
        o.append((fx(x / r), h))
    return o


def two(left):
    return left + [(-x, h) for x, h in reversed(left) if x < 0]


def both(left):
    """the left half from -180 to 0 or shortly before, mirrored to the right"""
    return left + [(-p[0],) + tuple(p[1:]) for p in reversed(left) if p[0] < 0]
