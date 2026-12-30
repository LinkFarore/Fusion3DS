# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.
"""Solid parts: head, nose, hair, extras. All sizes in head units: the head is 50 wide, its chin is at y=2, its crown at y=50.
When everything is put together (place.py), heads, hair and beards are made TALL times taller; balls stay round.
Heights for whoever draws are given on an own scale: 0 = chin, 21 = mouth, 37 = nose, 50 = eyes, 60 = brows, 75 = usual hairline, 100 = crown, -25 = shoulders, -60 = chest.
Ears (not drawn, only as a guide): earlobe 38, middle 47, top 56."""

import numpy as np, math

rad = math.radians
TALL = 1.28


def Y(h):
    return 2 + 0.48 * h


def pchip(x, y, q):
    """smooth, never overshoots"""
    x = np.array(x, float)
    y = np.array(y, float)
    q = np.clip(q, x[0], x[-1])
    h = np.diff(x)
    d = np.diff(y) / h
    m = np.zeros(len(x))
    for i in range(1, len(x) - 1):
        if d[i - 1] * d[i] > 0:
            a = 2 * h[i] + h[i - 1]
            b = h[i] + 2 * h[i - 1]
            m[i] = (a + b) / (a / d[i - 1] + b / d[i])
    m[0], m[-1] = d[0], d[-1]
    k = np.clip(np.searchsorted(x, q, "right") - 1, 0, len(h) - 1)
    t = (q - x[k]) / h[k]
    return (
        y[k] * (2 * t**3 - 3 * t * t + 1)
        + h[k] * m[k] * (t**3 - 2 * t * t + t)
        + y[k + 1] * (-2 * t**3 + 3 * t * t)
        + h[k] * m[k + 1] * (t**3 - t * t)
    )


class Head:
    """jaw: half widths (25 = as wide as the skull) at the heights 40, 28, 16, 6 above the chin. floor: 0 = small round bottom .. 1 = broad flat bottom. chin: how far it sticks out to the front.
    long: how much taller (or, below 1, shorter) this head is than the usual one, for instance 1.06. Hair, nose and painted face move along.
    The top is broad and round, the back bulges out behind the neck. Below the ears it comes forward: jaw and chin belong to the front, the nape is slim, and the jaw rises towards the neck
    """

    rows = (
        0,
        3.5,
        8,
        14,
        21,
        29,
        37,
        45,
        53,
        64.5,
        75.5,
        85,
        92.5,
        97.5,
    )  # the heights where the head has its points
    cols = None  # see head_mesh
    dome = 2.15
    top = 59
    temple = 0.6
    deep = 27.8  # how broad the top is (2 = a ball), the height where it begins to close, how much wider the skull is there than at the eyes, and how far it reaches to the back
    fwd = 5.0  # how far the widest place has moved to the front at the chin

    def __init__(s, jaw=(24.3, 22.3, 18.6, 13.2), floor=0.5, chin=0.0, long=1.0):
        s.jaw, s.floor, s.chin, s.long = jaw, floor, chin, long

    def up_hair(s):
        return (
            (s.long - 1) * TALL * 48
        )  # how much higher the crown is than usual, and with it the hair

    def up_face(s):
        return s.up_hair() * 0.5  # the same for eyes, nose and mouth

    def wide(s, h):
        return pchip(
            [0, 6, 16, 28, 40, 52, 60], [s.jaw[3] * (0.5 + 0.35 * s.floor), *s.jaw[::-1], 25, 25], h
        )

    def front(s, h):
        return pchip(
            [0, 4, 9, 16, 28, 40, 52, 60], [15.4, 19.3, 21.4, 22.4, 22.8, 22.7, 22.6, 22.6], h
        )

    def back(s, h):
        return pchip(
            [0, 7, 14, 22, 31, 41, 51, 60],
            [4.8, 7.6, 13.4, 19.8, 24, 26.6, 0.99 * s.deep, s.deep],
            h,
        )  # one round curve from the middle of the back of the head under to the neck

    def section(s, y):
        """half width, how far to the front, how far to the back"""
        h = (y - 2) / 0.48
        m = s.__dict__.setdefault("memo", {})
        k = round(y, 5)
        t = min(max((h - 42) / (s.top - 42), 0), 1)
        t = s.temple * t * t * (3 - 2 * t)
        if h >= 52:
            r = (1 - min(max(h - s.top, 0) / (100 - s.top), 1) ** s.dome) ** (1 / s.dome)
            return (25 + t) * r, 22.6 * r, float(Head.back(s, h)) * r
        if k not in m:
            h = max(h, 0)
            near = np.mean([s.wide(min(max(h + d, 0), 56)) for d in (-9, -4.5, 0, 4.5, 9)])
            m[k] = (
                float(s.wide(h)) + t,
                float(
                    s.front(h) * (near / 25) ** 0.12 + s.chin * max(0, 1 - ((h - 9) / 22) ** 2) ** 2
                ),
                float(s.back(h)),
            )
        return m[k]

    def point(s, u, y, lift=0.0):
        W, F, B = s.section(y)
        su, cu = math.sin(u), math.cos(u)
        e = 2 / 2.25
        h = (y - 2) / 0.48
        m = s.fwd * np.clip(1 - h / 52, 0, 1)
        p = np.array(
            [
                W * math.copysign(abs(su) ** e, su),
                y - 1.5 * np.clip(cu * 1.7, -1, 1) * np.clip(1 - h / 14, 0, 1) ** 2,
                m + (F - m if cu > 0 else B + m) * math.copysign(abs(cu) ** e, cu),
            ]
        )
        if lift:
            p = p + s.out(u, y) * lift
        return p

    def out(s, u, y):
        a = s.point(u - 0.04, y)
        b = s.point(u + 0.04, y)
        c = s.point(u, min(y + 0.8, 49.9))
        d = s.point(u, max(y - 0.8, 2.1))
        n = np.cross(b - a, c - d)
        l = np.linalg.norm(n)
        if l < 1e-6:
            return np.array([0, 1.0 if y > 26 else -1.0, 0])
        n /= l
        return n if n @ (s.point(u, y) - np.array([0, 26, 0])) > 0 else -n


SKULL = Head()


def normals(v, idx, weld=True):
    n = np.zeros_like(v)
    f = np.asarray(idx).reshape(-1, 3)
    c = np.cross(v[f[:, 1]] - v[f[:, 0]], v[f[:, 2]] - v[f[:, 0]])
    for k in range(3):
        np.add.at(n, f[:, k], c)
    if weld:
        key = {}
        for i, q in enumerate(np.round(v, 3)):
            key.setdefault(tuple(q), []).append(i)
        for g in key.values():
            if len(g) > 1:
                n[g] = n[g].sum(0)
    l = np.linalg.norm(n, axis=1, keepdims=True)
    l[l < 1e-9] = 1
    return n / l


class Mesh:
    """v points, i triangles (seen from outside they run counterclockwise)"""

    def __init__(s, v=(), i=(), n=None):
        s.v = np.array(v, float).reshape(-1, 3)
        s.i = np.array(i, int).reshape(-1, 3)
        s.n = normals(s.v, s.i) if n is None and len(s.v) else n

    def __add__(s, o):
        if not len(s.v):
            return o
        m = Mesh.__new__(Mesh)
        m.v = np.vstack([s.v, o.v])
        m.i = np.vstack([s.i, o.i + len(s.v)])
        m.n = np.vstack([s.n, o.n])
        if hasattr(s, "d") or hasattr(o, "d"):
            m.d = np.r_[getattr(s, "d", np.ones(len(s.v))), getattr(o, "d", np.ones(len(o.v)))]
        return m


def facemap(p):
    x, y, z = p
    x = x if z >= 0 else math.copysign(50 - abs(x), x)
    return (
        float(np.clip(0.5 + x / (2 * MASK[2]), 0, 1)),
        float(np.clip(0.5 + (y - MASK[1]) / (2 * MASK[2]), 0, 1)),
    )


def head_mesh(k):
    """with k.cols (directions from 0 to 180 for each row) it has only the points named there, for games; otherwise 16 around, for measuring"""
    C = k.cols or [np.linspace(0, 180, 9)] * len(k.rows)
    L = k.long
    up = 50 * (L - 1)
    v = []
    n = []
    t = []
    i = []
    R = []
    pic = lambda x, h: facemap(
        (x, Y(np.interp(h, [0, (14 + up) / L, (70 + up) / L, 100], [0, 14, 70, 100])), 0)
    )  # the picture on the skin: on long and short heads it moves along with eyes and mouth
    for h, c in zip(k.rows, C):
        R.append(range(len(v), len(v) + len(c)))
        w = k.section(Y(h))[0]
        for d in c:
            u = rad(d)
            p = k.point(u, Y(h))
            o = k.out(u, Y(h)) + [0, -max(0, 1 - h / 7), 0]
            g = min(
                max(u - math.pi / 2, 0) / (math.pi / 2) * 1.6, 1
            )  # behind the ears the picture runs out
            if d in (0, 180):
                p[0] = o[0] = 0
            if d > 90 and o[1] < 0:
                o[1] *= 1 - 0.5 * min(
                    max((h - 5) / 13, 0), 1
                )  # softer light under the back of the head: no dark fold behind the cheek
            v.append(p)
            n.append(o / np.linalg.norm(o))
            t.append(pic(p[0] + (34 - w) * g + (w - p[0]) * (g > 0), h))
    for r in range(len(R) - 1):  # sew each row to the next
        a = b = 0
        A, B, ca, cb = R[r], R[r + 1], C[r], C[r + 1]
        while a < len(A) - 1 or b < len(B) - 1:
            if b == len(B) - 1 or a < len(A) - 1 and ca[a] + ca[a + 1] <= cb[b] + cb[b + 1]:
                i.append((A[a], A[a + 1], B[b]))
                a += 1
            else:
                i.append((A[a], B[b + 1], B[b]))
                b += 1
    e = len(v)
    v += [np.array([0, Y(-3.6), k.section(2.0)[1] * 0.35]), np.array([0, 50.3, 0])]
    n += [(0, -1, 0), (0, 1, 0)]
    t += [pic(0, 0), pic(0, 100)]
    i += [(e, b, a) for a, b in zip(R[0], R[0][1:])] + [
        (a, b, e + 1) for a, b in zip(R[-1], R[-1][1:])
    ]
    v, n, t, i = map(np.array, (v, n, t, i))
    m = Mesh(
        np.vstack([v, v * [-1, 1, 1]]),
        np.vstack([i, i[:, ::-1] + e + 2]),
        np.vstack([n, n * [-1, 1, 1]]),
    )
    m.t = np.vstack([t, [1, 0] + t * [-1, 1]])
    return m


MASK = (0, 26.0, 30.0)  # what lies on the skin: make-up, wrinkles, stubble
PAINT = (
    90.0,
    95.0,
    31.0,
)  # the painted face: width, height and middle of its square, on the finished head


def mask_mesh(k, lift=0.35, N=13):
    v = []
    t = []
    i = []
    for y in np.linspace(3.0, 46.0, N):
        for u in np.linspace(
            -1.2, 1.2, N
        ):  # even steps around the head, so that lines on it stay smooth when it turns
            p = k.point(u, y, lift)
            v.append(p)
            t.append(
                (
                    0.5 + p[0] / PAINT[0],
                    0.5 + (2 + (p[1] - 2) * TALL * k.long - PAINT[2] - k.up_face()) / PAINT[1],
                )
            )
    for b in range(N - 1):
        for a in range(N - 1):
            q = b * N + a
            i += [(q, q + 1, q + N + 1), (q, q + N + 1, q + N)]
    m = Mesh(v, i)
    m.t = np.array(t)
    return m


# ---------------------------------------------------------------- noses
def nose(rows, sides=7, sink=1.6):
    """rows from top to bottom: (height above or below the middle of the nose in units, half width, how far it sticks out). First and last row should be flat (out 0)."""
    v = []
    i = []
    for y, w, o in rows:
        for c in range(sides):
            a = math.pi * (c / (sides - 1) - 0.5)
            v.append((w * math.sin(a), y, o * math.cos(a) ** 0.8 - sink if abs(a) < 1.5 else -sink))
    for r in range(len(rows) - 1):
        for c in range(sides - 1):
            a = r * sides + c
            b = a + sides
            i += [(a, b, b + 1), (a, b + 1, a + 1)]
    return Mesh(v, i)


def ball(c, r, n=9, m=6, squash=(1, 1, 1)):
    c = np.array(c, float)
    v = []
    i = []
    s = np.array(squash, float) * np.array([1, 1 / TALL, 1])
    for a in range(m):
        for b in range(n):
            t = math.pi * a / (m - 1)
            u = 2 * math.pi * b / (n - 1)
            v.append(
                c
                + r
                * s
                * np.array([math.sin(t) * math.sin(u), -math.cos(t), math.sin(t) * math.cos(u)])
            )
    for a in range(m - 1):
        for b in range(n - 1):
            q = a * n + b
            i += [(q, q + 1, q + n + 1), (q, q + n + 1, q + n)]
    return Mesh(v, i)


# ---------------------------------------------------------------- hair
class Hair:
    """A cap of hair that ends along an edge line you give, plus locks, buns, tails and so on.
    edge: list of (direction, height), going once around the head from -180 to 180. Direction in degrees: 0 = middle of the face, -90 = the ear on the left of the picture, 90 = the ear on the right, +-180 = back.
          Heights on the scale at the top of this file. Two points close together make a tooth or a step. Values between points are joined by straight lines (or softly with soft=True).
    thick: how far the hair stands off the head: a number, or dict(top=, front=, sides=, back=) in units (2 is flat, 4 normal, 8 big).
    puffs: list of (direction, height, size in units, amount): makes the hair bulge there (or dent with a negative amount).
    waves: (how many around, how deep, how much they turn from top to bottom): soft ridges like thick strands or curls.
    hang: how hair below the ears falls: 1 = straight down, less than 1 = closer to the neck, more = flares out.
    cols, rows: how fine the cap is. The whole hairstyle may have 256 points at most."""

    def __init__(
        s, edge, thick=4, puffs=(), waves=None, hang=1.0, soft=False, cols=None, rows=None, rim=1.1
    ):
        s.parts = []
        s.names = []
        e = sorted((float(a), float(h)) for a, h in edge)
        assert e[0][0] <= -179 and e[-1][0] >= 179, "the edge has to run from -180 to 180"
        s.t = (
            dict(top=thick, front=thick, sides=thick, back=thick)
            if not isinstance(thick, dict)
            else {**dict(top=4, front=3, sides=3.5, back=4), **thick}
        )
        s.puffs = list(puffs)
        s.waves = waves
        s.hang = hang
        s.soft = soft
        s.e = np.array(e)
        s.fix = (cols, rows)
        s.rim = rim
        s.extras = []
        s.done = None

    def end(s, d):
        a, h = s.e[:, 0], s.e[:, 1]
        return float(pchip(a, h, d) if s.soft else np.interp(d, a, h))

    def thickness(s, d, h):
        c = math.cos(rad(d))
        f = max(c, 0) ** 1.3
        b = max(-c, 0) ** 1.3
        q = s.t["front"] * f + s.t["back"] * b + s.t["sides"] * (1 - f - b)
        k = np.clip((h - 72) / 28, 0, 1)
        k = k * k * (3 - 2 * k)
        q = q * (1 - k) + s.t["top"] * k
        p = SKULL.point(rad(d), Y(min(h, 99.5)))
        if getattr(s, "press", 0) and h > 62:
            q = min(q, 1.2 + max(0, (74 - h) / 12) * max(q - 1.2, 0))
        for pd, ph, r, a in s.puffs:
            q += a * math.exp(
                -((np.linalg.norm(p - SKULL.point(rad(pd), Y(min(ph, 99.5)))) / r) ** 2)
            )
        if s.waves:
            n, dep, turn = s.waves[:3]
            q += (
                dep
                * math.sin(rad(d) * n + turn * (1 - h / 100) * 6)
                * np.clip((100 - h) / 25, 0, 1)
            )
        return max(q, 0.6)

    def at(s, d, h, more=0.0):
        """the point of the hair's surface in this direction and height"""
        if h >= 99.9:
            return np.array([0, 50 + s.thickness(d, 100) + more, 0])
        t = s.thickness(d, h) + more
        u = rad(d)
        if h >= 50:
            return SKULL.point(u, Y(h), t)
        p = SKULL.point(u, Y(50), 0)
        o = np.array([p[0], 0, p[2]])
        l = np.linalg.norm(o)
        k = (50 - h) / 100
        o = o * (1 + (s.hang - 1) * k * 1.4) + o / l * t
        return np.array([o[0], Y(h), o[2]])

    def cap(s, cols, rows, rim):
        v = []
        i = []
        C = len(cols)
        v.append(s.at(0, 100))
        for r in range(rows):  # rings from the crown down to a little above the edge
            for d in cols:
                e = s.end(d)
                g = (r + 1) / (rows + 0.6)
                R = 24.0
                L = (
                    R * math.acos(np.clip((e - 50) / 50, 0, 1))
                    if e > 50
                    else R * math.pi / 2 + (50 - e) * 0.48
                )
                q = L * g
                h = (
                    50 + 50 * math.cos(q / R)
                    if q < R * math.pi / 2
                    else 50 - (q - R * math.pi / 2) / 0.48
                )
                v.append(s.at(d, min(h, 99.4)))
        for c in range(C - 1):
            i.append((0, 1 + c, 2 + c))
        for r in range(rows - 1):
            for c in range(C - 1):
                a = 1 + r * C + c
                b = a + C
                i += [(a, b, b + 1), (a, b + 1, a + 1)]
        E = [
            (a, h)
            for a, h in (s.e if not s.soft else [(d, s.end(d)) for d in np.linspace(-180, 180, 37)])
        ]
        b0 = 1 + (rows - 1) * C
        o0 = len(v)
        for d, h in E:
            v.append(s.at(d, h))
        n0 = len(v)
        a = 0
        b = 0  # sew the last ring to the edge line
        while a < C - 1 or b < len(E) - 1:
            na = cols[a + 1] if a < C - 1 else 1e9
            nb = E[b + 1][0] if b < len(E) - 1 else 1e9
            if na <= nb:
                i.append((b0 + a, o0 + b, b0 + a + 1))
                a += 1
            else:
                i.append((b0 + a, o0 + b, o0 + b + 1))
                b += 1
        m = Mesh(v, i)
        w = []
        j = []  # the rim: turns in towards the head, with an edge of its own
        for d, h in E:
            p = s.at(d, h)
            q = (
                SKULL.point(rad(d), Y(np.clip(h + 3, 4, 99)), -0.3)
                if h > 8
                else p
                - np.array([p[0], 0, p[2]]) / max(np.hypot(p[0], p[2]), 1) * s.thickness(d, h) * rim
            )
            w.append(q)
        L = len(E)
        off = len(m.v)
        m.v = np.vstack([m.v, np.array(w)])
        m.n = np.vstack([m.n, np.tile([0, -1.0, 0], (L, 1))])
        for c in range(L - 1):
            j += [(o0 + c, off + c, off + c + 1), (o0 + c, off + c + 1, o0 + c + 1)]
        hh = lambda k: (m.v[k][1] - 2) / 0.48  # hanging hair is seen from the inside too
        ins = [(a, c, b) for a, b, c in m.i if max(hh(a), hh(b), hh(c)) < 62]
        m.i = np.vstack([m.i, np.array(j)] + ([np.array(ins)] if ins else []))
        return m

    def add(s, mesh, name="part"):
        s.parts.append(mesh)
        s.names.append(name)
        return s

    def bun(s, d, h, r, out=0.0, squash=(1, 1, 1), n=9, m=6):
        """a ball of hair standing on the surface"""
        p = s.at(d, h)
        o = SKULL.out(rad(d), Y(min(h, 99))) if h < 99 else np.array([0, 1.0, 0])
        return s.add(ball(p + o * (r * 0.6 + out), r, n, m, squash), "bun")

    def tube(s, path, radii, sides=6, tip=True, name="tail", flat=1.0):
        """a tail or strand along points in space (x to the right, y up, z towards the viewer) with a radius at each point"""
        P = [np.array(p, float) for p in path]
        v = []
        i = []
        R = list(radii)
        N = len(P)
        for k, p in enumerate(P):
            t = P[min(k + 1, N - 1)] - P[max(k - 1, 0)]
            t /= np.linalg.norm(t)
            a = np.cross(t, [0, 0, 1.0] if abs(t[2]) < 0.9 else [0, 1.0, 0])
            a /= np.linalg.norm(a)
            b = np.cross(a, t)
            for q in range(sides):
                w = 2 * math.pi * q / (sides - 1)
                v.append(p + R[k] * (a * math.cos(w) + b * math.sin(w) * flat))
        for k in range(N - 1):
            for q in range(sides - 1):
                x = k * sides + q
                y = x + sides
                i += [(x, x + 1, y + 1), (x, y + 1, y)]
        m = Mesh(v, i)
        c = np.mean(
            [
                np.sum(
                    (m.v[f[0]] - P[min(f[0] // sides, N - 1)])
                    * np.cross(m.v[f[1]] - m.v[f[0]], m.v[f[2]] - m.v[f[0]])
                )
                for f in m.i
            ]
        )
        if c < 0:
            m = Mesh(v, [(a, c_, b) for a, b, c_ in i])
        return s.add(m, name)

    def lock(s, d0, h0, d1, h1, width, out0=0.0, out1=1.5, bend=0.0, thick=1.2):
        """a flat pointed strand lying on the hair or the face, from (direction, height) to its tip"""
        n = 4
        v = []
        i = []
        for k in range(n):
            t = k / (n - 1)
            d = d0 + (d1 - d0) * t + bend * math.sin(math.pi * t)
            h = h0 + (h1 - h0) * t
            p = s.at(d, h, out0 + (out1 - out0) * t)
            w = width * 0.5 * (1 - t**1.7) + 0.05
            u = rad(d)
            side = np.array([math.cos(u), 0, -math.sin(u)])
            o = np.array([math.sin(u), 0, math.cos(u)])
            v += [p - side * w, p + o * thick * (1 - t * 0.7), p + side * w]
        for k in range(n - 1):
            for q in range(2):
                a = k * 3 + q
                b = a + 3
                i += [(a, b, b + 1), (a, b + 1, a + 1)]
        return s.add(Mesh(v, i), "lock")

    def spike(s, d, h, length, width, lean=(0, 0, 0), sides=5):
        """a pointed tuft standing out of the hair. lean: added to its direction (x, y, z)"""
        p = s.at(d, h, -1.5)
        o = SKULL.out(rad(d), Y(min(h, 98))) + np.array(lean, float)
        o /= np.linalg.norm(o)
        a = np.cross(o, [0, 0, 1.0] if abs(o[2]) < 0.9 else [0, 1.0, 0])
        a /= np.linalg.norm(a)
        b = np.cross(o, a)
        v = []
        i = []
        for q in range(sides):
            w = 2 * math.pi * q / (sides - 1)
            v.append(p + width * 0.5 * (a * math.cos(w) + b * math.sin(w)))
        v.append(p + o * (length + 1.5))
        for q in range(sides - 1):
            i.append((q, q + 1, sides))
        m = Mesh(v, i)
        if np.cross(m.v[1] - m.v[0], m.v[sides] - m.v[0]) @ (m.v[0] - p) < 0:
            m = Mesh(v, [(a, c, b) for a, b, c in i])
        return s.add(m, "spike")

    def extra(s, mesh, tint=None):
        """a part that is not hair (hat, ribbon, hair tie): the game paints it in the favourite colour.
        tint: how bright that colour is, 1 = full, .5 = half as bright. One number for the whole part, or one for each point (for ribs, stripes, seams)
        """
        if tint is not None:
            mesh.d = np.ones(len(mesh.v)) * np.array(tint, float)
        s.extras.append(mesh)
        return s

    def mesh(s, limit=250):
        if s.done is not None:
            return s.done
        rest = sum(len(p.v) for p in s.parts)
        C = [
            -180,
            -157,
            -135,
            -112,
            -90,
            -72,
            -54,
            -36,
            -18,
            0,
            18,
            36,
            54,
            72,
            90,
            112,
            135,
            157,
            180,
        ]
        best = None
        for n, r in (
            (37, 8),
            (33, 8),
            (31, 7),
            (29, 7),
            (27, 6),
            (25, 6),
            (23, 6),
            (21, 5),
            (None, 5),
            (17, 5),
            (15, 4),
            (13, 4),
        ):
            if s.fix[0] or s.fix[1]:
                cols, rows = s.fix[0] or C, s.fix[1] or 5
            else:
                cols, rows = (list(np.linspace(-180, 180, n)) if n else C), r
            m = s.cap(list(cols), rows, s.rim)
            if len(m.v) + rest <= limit or s.fix[0] or s.fix[1]:
                break
        for q in s.parts:
            m = m + q
        s.done = m
        return m

    def count(s):
        return len(s.mesh().v)

    def under_hat(s):
        """the same hair, pressed flat above the forehead so that a hat fits over it"""
        h = Hair.__new__(Hair)
        h.__dict__.update(s.__dict__)
        h.done = None
        h.t = {**s.t, "top": min(s.t["top"], 1.2)}
        h.puffs = []
        h.press = True
        h.parts = [p for p in s.parts if p.v[:, 1].max() < 2 + 0.48 * 80]
        h.extras = []
        return h


def merge(ms):
    m = ms[0]
    for q in ms[1:]:
        m = m + q
    return m


# ---------------------------------------------------------------- beards
def beard(top, bottom, thick=2.5, cols=15, rows=5, head=None):
    """a beard along the jaw. top and bottom: lists of (direction, height), direction from about -85 to 85 (0 = middle of the face), height on the scale of this file; below 0 it hangs under the chin.
    thick: a number, or a list of (direction, thickness)."""
    k = head or SKULL
    T = np.array(top, float)
    B = np.array(bottom, float)
    lo, hi = max(T[0, 0], B[0, 0]), min(T[-1, 0], B[-1, 0])
    ds = np.linspace(lo, hi, cols)
    taper = lambda d: 0.15 + 0.85 * min(min(d - lo, hi - d) / max((hi - lo) * 0.14, 1e-6), 1)
    tk = (
        (lambda d: float(np.interp(d, *np.array(thick, float).T)))
        if isinstance(thick, (list, tuple))
        else (lambda d: thick)
    )
    v = []
    i = []
    for r in range(rows + 2):
        for d in ds:
            t0, b0 = np.interp(d, T[:, 0], T[:, 1]), np.interp(d, B[:, 0], B[:, 1])
            g = np.clip((r - 1) / (rows - 1), 0, 1)
            h = t0 + (b0 - t0) * g
            q = (
                tk(d) * taper(d) * (0.12 + 0.88 * math.sin(math.pi * min(0.03 + g * 0.72, 1)))
                if 0 < r <= rows
                else -0.8
            )
            u = rad(d)
            hh = max(h, 5.0)
            p = k.point(u, Y(hh), q if 0 < r <= rows else 0.0)
            if r in (0, rows + 1):
                p = p * np.array([0.96, 1, 0.96])
            v.append(np.array([p[0], Y(h), p[2]]))
    for r in range(rows + 1):
        for c in range(cols - 1):
            a = r * cols + c
            b = a + cols
            i += [(a, b, b + 1), (a, b + 1, a + 1)]
    return Mesh(v, i)
