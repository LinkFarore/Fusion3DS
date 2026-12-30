# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.
"""Hairstyles, set 3b. What they share with set 3a is in tools_3.py. Here a style is one closed outline around the head (Cut):
inside it the hair is a soft cushion that gets thin towards its edge, so that the edge lies on the skin.
"""

from tools_3 import *
from functools import lru_cache


@lru_cache(None)
def skin(u, h):
    return SKULL.point(u, Y(h))


@lru_cache(None)
def out(u, h):
    return SKULL.out(u, Y(h))


def flat_(d, q):
    return q * math.sin(d * D2), q * math.cos(
        d * D2
    )  # the head laid flat: the crown in the middle, q = way from the crown


def ear_clip(P):
    """triangles of a closed outline"""
    I = list(range(len(P)))
    o = []
    c = lambda a, b, e: (P[b][0] - P[a][0]) * (P[e][1] - P[a][1]) - (P[b][1] - P[a][1]) * (
        P[e][0] - P[a][0]
    )
    while len(I) > 3:
        best = None
        for k in range(len(I)):
            a, b, e = I[k - 1], I[k], I[(k + 1) % len(I)]
            z = c(a, b, e)
            if z <= 1e-7 or any(
                c(a, b, x) >= -1e-9 and c(b, e, x) >= -1e-9 and c(e, a, x) >= -1e-9
                for x in I
                if x not in (a, b, e)
            ):
                continue
            r = z / (np.hypot(*(P[a] - P[e])) ** 2 + 1e-9)
            if best is None or r > best[0]:
                best = (r, k, (a, b, e))
        if best is None:
            raise RuntimeError("the outline crosses itself")
        o.append(best[2])
        del I[best[1]]
    return o + [tuple(I)]


def net(P, V, K):
    """triangles over the points P (flat; the first K are the outline), as even as possible on the round surface V"""
    c = lambda a, b, e: (P[b][0] - P[a][0]) * (P[e][1] - P[a][1]) - (P[b][1] - P[a][1]) * (
        P[e][0] - P[a][0]
    )
    N = {}
    P = [tuple(map(float, p)) for p in P]
    W = [p + (0.0,) for p in P]

    def put(a, b, e):
        N[a, b] = e
        N[b, e] = a
        N[e, a] = b

    def ang(a, b, e):
        (x, y, z), (p, q, r), (k, l, m) = W[a], W[b], W[e]
        x -= k
        y -= l
        z -= m
        p -= k
        q -= l
        r -= m
        return math.acos(
            max(
                -1,
                min(
                    1,
                    (x * p + y * q + z * r)
                    / (math.sqrt((x * x + y * y + z * z) * (p * p + q * q + r * r)) + 1e-12),
                ),
            )
        )

    def relax(S):
        n = 0
        while S and n < 20000:
            a, b = S.pop()
            n += 1
            e, f = N.get((a, b)), N.get((b, a))
            if (
                e is None
                or f is None
                or c(e, a, f) < 1e-4
                or c(f, b, e) < 1e-4
                or (
                    c(a, b, e) > 1e-4
                    and c(b, a, f) > 1e-4
                    and ang(a, b, e) + ang(a, b, f) < math.pi + 1e-3
                )
            ):
                continue
            del N[a, b], N[b, a]
            put(e, a, f)
            put(f, b, e)
            S += [(a, f), (f, b), (b, e), (e, a)]

    for t in ear_clip(np.array(P[:K])):
        put(*t)
    relax(list(N))
    for p in range(K, len(P)):
        a, b, e = max(
            ((a, b, e) for (a, b), e in N.items() if a < b and a < e),
            key=lambda t: min(c(t[0], t[1], p), c(t[1], t[2], p), c(t[2], t[0], p)),
        )
        put(a, b, p)
        put(b, e, p)
        put(e, a, p)
        relax([(a, b), (b, e), (e, a)])
    W = [tuple(map(float, p)) for p in V]
    relax(list(N))
    return [(a, b, e) for (a, b), e in N.items() if a < b and a < e]


class Cut(Hair):
    """edge: (direction, height[, kick outwards]) once around the head. rim: thickness at the edge, soft: how far in the cushion is full. hug: how closely hair below the ears follows cheeks and neck, (sides, back), 0 = hangs straight; long hair (down to the chin and more) bends in evenly.
    part: (x, z in front, z behind, depth, width) a parting from front to back; it ends softly before the crown, so that the outline stays round. panels: soft furrows (direction, depth, width) between broad strands. most: points at the most. The rest as in Shell
    """

    def __init__(s, edge, hug=(0.75, 1.0), rim=1.5, soft=8.0, part=None, panels=(), most=155, **k):
        e = [tuple(map(float, p)) + (0.0,) * (3 - len(p)) for p in edge]
        super().__init__([(-180, e[0][1]), (180, e[0][1])])
        e = e[:-1] if e[0][0] <= -179.9 and e[-1][0] >= 179.9 else e
        s.E = e
        s.hug, s.te, s.w, s.pt, s.most = hug, rim, soft, part, most
        s.sh = Shell(**k)
        s.panels = panels
        s.low = min(p[1] for p in e)
        s.mem = {}
        s.order = None
        s.Q = np.array([(d, h2q(h)) for d, h, _ in e])
        s.P = np.array([flat_(d, q) for d, q in s.Q])
        s.kick = [(d, h2q(h), o) for d, h, o in e if o]

    def inside(s, x, y):
        a = s.P
        b = np.roll(a, -1, 0)
        k = (a[:, 1] > y) != (b[:, 1] > y)
        return bool(
            (x < a[:, 0] + (y - a[:, 1]) / np.where(k, b[:, 1] - a[:, 1], 1) * (b[:, 0] - a[:, 0]))[
                k
            ].sum()
            % 2
        )

    def way(s, d, q):
        """how far it is to the edge"""
        r = 25 * (math.sin(q / R0) if q < R0 * 1.57 else 1)
        a = s.Q
        b = np.roll(a, -1, 0)
        w = lambda x: (x + 180) % 360 - 180
        ax = w(a[:, 0] - d) * D2 * r
        ay = a[:, 1] - q
        ux = w(b[:, 0] - a[:, 0]) * D2 * r
        uy = b[:, 1] - a[:, 1]
        t = np.clip(-(ax * ux + ay * uy) / (ux * ux + uy * uy + 1e-9), 0, 1)
        return float(np.hypot(ax + t * ux, ay + t * uy).min())

    def thickness(s, d, h):
        d = (d + 180) % 360 - 180
        q = h2q(h)
        x, y = flat_(d, q)
        T = s.sh.t(d, min(h, 99.99))
        if s.pt:
            px, z0, z1, dep, wd = s.pt
            T -= dep * math.exp(-(((x - px) / wd) ** 2) - (max(0, y - z0, z1 - y) / 3) ** 2)
        for a, dep, wd in s.panels:
            T -= dep * math.exp(-(((d - a) / wd) ** 2)) * step01((82 - h) / 14)
        f = min(s.way(d, q) / s.w, 1) if s.inside(x, y) else 0
        f = (1 - (1 - f) ** 2) ** 0.6
        t = s.te + (T - s.te) * f if T > s.te or h < 50 else T
        for a, b, o in s.kick:
            t += o * math.exp(-((((d - a + 180) % 360 - 180) * D2 * 25) ** 2 + (q - b) ** 2) / 30)
        return max(t, 0.8)

    def at(s, d, h, more=0.0):
        d, h = key = round(d, 2), round(h, 2)
        if key not in s.mem:
            u = d * D2
            t = s.thickness(d, h)
            if h >= 99.9:
                p, o = np.array([0, 50.0, 0]), np.array([0, 1.0, 0])
            elif h >= 50:
                p, o = skin(u, h), out(u, h)
            else:
                k = max(-math.cos(u), 0) ** 1.3
                k = s.hug[0] * (1 - k) + s.hug[1] * k
                a, b = skin(u, 50), skin(u, max(h, 12))
                o = out(u, 50) * [1, 0, 1]
                o /= np.linalg.norm(o)
                p = (
                    a + (b - a) * k * step01((52 - h) / 24)
                    if s.low > 1
                    else a + (skin(u, 12) - a) * k * (max(50 - h, 0) / (50 - s.low)) ** 1.15
                )
                p[1] = Y(h)
            s.mem[key] = (p, o, t)
        p, o, t = s.mem[key]
        return cheek(p + o * (t + more), h) if h < 50 else p + o * (t + more)

    def on(s, x, y):
        q = math.hypot(x, y)
        return s.at(math.atan2(x, y) / D2, q2h(q) if q > 0.3 else 100)

    @lru_cache(None)
    def normal(s, x, y):
        e = 1.3
        n = np.cross(s.on(x, y + e) - s.on(x, y - e), s.on(x + e, y) - s.on(x - e, y))
        return n / max(np.linalg.norm(n), 1e-6)

    def pick(s):
        """points inside the outline, the most useful ones first, in mirrored pairs"""
        if s.order is not None:
            return s.order
        m = lambda x, y: s.on(x, y) * [1, 0.55 if math.hypot(x, y) > 40 else 1, 1]
        C = [(0.0, 0.0)]
        q = 2.4
        while q < max(s.Q[:, 1]):
            n = max(3, round(math.pi * min(q, 24) / 2.6))
            C += [flat_(180 * k / n, q) for k in range(n + 1)]
            q += 2.4 if q < 40 else 3.2
        ok = lambda x, y: s.inside(x, y) and s.way(math.atan2(x, y) / D2, math.hypot(x, y)) > 2.3
        G = []
        if s.pt:
            px, z0, z1, dep, wd = s.pt
            G = [(px + a * wd * 1.5, y) for y in np.linspace(z0 + 1, z1, 4) for a in (0, -1, 1)]
            G = [g for g in G if ok(*g)]
        G += [
            flat_(a + k * wd * 1.3, h2q(h))
            for a, _, wd in s.panels
            for h in (68, 80)
            for k in (0, -1, 1)
        ]
        F = [(abs(x) < 1e-6 and [(0.0, y)] or [(x, y), (-x, y)]) for x, y in C]
        F = [[p for p in g if ok(*p)] for g in F]
        F = [g for g in F if g]
        have = np.array([m(*p) for p in s.P] + [m(*p) for p in G])
        M = [np.array([m(*p) for p in g]) for g in F]
        A = np.array([g[0] for g in M])
        B = np.array([g[-1] for g in M])
        w = lambda X, Q: np.linalg.norm(X[:, None] - np.asarray(Q)[None], axis=2).min(1)
        D = np.minimum(w(A, have), w(B, have))
        o = list(G)
        while len(o) < 190 and D.max() > 1.5:
            k = int(D.argmax())
            o += F[k]
            D = np.minimum(D, np.minimum(w(A, M[k]), w(B, M[k])))
        s.order = o
        return o

    def mesh(s, limit=250):
        if s.done is not None:
            return s.done
        K = len(s.P)
        O = [s.at(d, h) for d, h, _ in s.E]
        w, nw, J = lining(range(K), [p[:2] for p in s.E], O)
        n = min(limit, s.most) - sum(len(p.v) for p in s.parts) - K - len(w)
        if n < 24:
            raise ValueError("too many points in the outline")
        P = np.vstack([s.P, s.pick()[:n]])
        V = np.vstack([O, [s.on(*p) for p in P[K:]]])
        H_ = [q2h(np.hypot(*p)) for p in P]
        I = net(P * [-1, 1], V, K)
        J = [[x if x < K else x + len(P) - K for x in t] for t in J]
        m = Mesh(np.vstack([V, w]), I + J, np.vstack([[s.normal(*p) for p in P], nw]))
        for q in s.parts:
            m = m + q
        s.done = m
        return m

    def under_hat(s):
        h = Cut.__new__(Cut)
        h.__dict__.update(s.__dict__)
        h.done = None
        h.sh = Shell.__new__(Shell)
        h.sh.__dict__.update(s.sh.__dict__)
        h.sh.press = True
        h.sh.top = min(s.sh.top, 1.2)
        h.pt = None
        h.mem = {}
        h.order = None
        h.parts = [p for p in s.parts if p.v[:, 1].max() < 2 + 0.48 * 80]
        h.extras = []
        return h


def around2(side, fringe):
    return side + fringe + [(-p[0],) + tuple(p[1:]) for p in reversed(side) if p[0] > -179.9]


def zig(*p):
    """half a fringe, from the temple to the middle"""
    return X(*p) + X(*[(-q[0],) + tuple(q[1:]) for q in reversed(p) if q[0] < 0])


# ---- layers down to the neck
@hair(11, "Flicked Layers")
def f():
    return Cut(
        around2(
            [
                (-180, -6, 2.5),
                (-159, 8),
                (-138, 1, 5),
                (-117, 16),
                (-95, 12, 7),
                (-80, 42),
                (-68, 31, 0.6),
                (-56, 51),
            ],
            zig((-0.82, 61), (-0.7, 75), (-0.49, 62), (-0.33, 79), (-0.2, 66), (0, 88)),
        ),
        most=135,
        hug=(0.5, 1.0),
        top=5,
        front=4.4,
        side=[(80, 4), (50, 3.6), (32, 2), (10, 2)],
        back=[(80, 4.6), (40, 3.4), (24, 2.4), (0, 1.8)],
    )


class Guided(Cut):
    """guide: points (direction, height) that the surface has to have, on both sides; brow: directions where the hair under a hat has to have one above the forehead"""

    def __init__(s, edge, guide=(), brow=(), **k):
        s.guide, s.brow = guide, brow
        super().__init__(edge, **k)

    def pick(s):
        if s.order is None:
            g = [
                flat_(q * d, h2q(h)) for d, h in s.guide for q in ((1, -1) if 0 < d < 180 else (1,))
            ]
            g = [p for p in g if s.inside(*p)]
            o = super().pick()
            s.order = g + [p for p in o if all(math.hypot(p[0] - x, p[1] - y) > 3.4 for x, y in g)]
        return s.order

    def under_hat(s):
        """flat hair needs points of its own around the forehead, or the head would come through"""
        h = super().under_hat()
        h.__class__ = type(s)
        h.guide = [p for p in s.guide if p[1] < 70] + [(d, 76) for d in s.brow]
        return h


class Winged(Guided):
    """short hair that lies close to the nape and then flicks out in broad ends: flare = [(height, how far out at the sides, at the back)], from the ears to the back"""

    def __init__(s, edge, flare=(), **k):
        s.flare = flare
        super().__init__(edge, **k)

    def thickness(s, d, h):
        x = abs((d + 180) % 360 - 180)
        t = super().thickness(d, h)
        if h >= s.flare[-1][0] or x < 76:
            return t
        H, a, b = zip(*s.flare)
        k = step01((x - 105) / 50)
        return t + float(pchip(H, a, h) * (1 - k) + pchip(H, b, h) * k) * step01((x - 76) / 20)

    def mesh(s, limit=250):
        """the underside of the wings ends low at the nape: the usual way, up to the head behind the ears, would cut through the hollow"""
        if s.done is None:
            m = super().mesh(limit)
            O = [s.at(d, h) for d, h, _ in s.E]
            w = lining(range(len(O)), [p[:2] for p in s.E], O)[0]
            j0 = j = len(m.v) - sum(len(p.v) for p in s.parts) - len(w)
            for (d, h, _), p in zip(s.E, O):
                if np.allclose(w[j - j0], p):
                    j += 1
                if abs((d + 180) % 360 - 180) > 95 and h < 18:
                    m.v[j] = SKULL.point(d * D2, Y(15), -1.0)
                j += 1
        return s.done


@hair(98, "Breezy Side Sweep")
def f():
    return Winged(
        around2(
            [
                (-180, -4),
                (-158, 8),
                (-134, -1),
                (-114, 13),
                (-101, 5),
                (-88, 27),
                (-72, 21, 1),
                (-61, 45),
            ],
            front(
                (-0.86, 56.5),
                (-0.62, 61),
                (-0.44, 59.5),
                (-0.3, 51.5),
                (-0.1, 59),
                (0.08, 67.5),
                (0.3, 75),
                (0.43, 61),
                (0.515, 75),
                (0.6, 87),
                (0.73, 71),
                (0.86, 52),
            ),
        ),
        flare=[(-4, 12.5, 18), (5, 10.5, 13.5), (13, 5, 6), (21, 1, 1), (27, 0, 0)],
        guide=[(d, h) for h in (22, 36) for d in (100, 126, 153, 180)]
        + [(90, h) for h in (61, 75, 87, 96)],
        brow=(0, 22, 44, 66, 90, 120, 150),
        most=126,
        hug=(0.7, 0.9),
        top=5,
        front=4.8,
        side=[(80, 4.8), (50, 4), (32, 2.4), (10, 1.6)],
        back=[(80, 5), (40, 3), (24, 1.4), (0, 1.4)],
    )


def breezy(fringe, **k):
    return Cut(
        around2(
            [
                (-180, -16),
                (-167, -5),
                (-155, 6),
                (-138, -4),
                (-120, -13),
                (-104, 0),
                (-93, 15),
                (-85, 44),
                (-76, 31),
                (-61, 23, 0.7),
                (-51, 37),
            ],
            fringe,
        ),
        **{
            **dict(
                hug=(0.12, 0.7),
                top=5,
                front=4.4,
                side=[(80, 4.4), (50, 4), (20, 2.4)],
                back=[(80, 4.8), (40, 3.4), (0, 2)],
            ),
            **k,
        }
    )


@hair(120, "Breezy Points")
def f():
    return breezy(zig((-0.84, 55), (-0.76, 66), (-0.54, 58.5), (-0.37, 72), (-0.19, 60), (0, 74)))


@hair(63, "Breezy Side Wisp")
def f():
    return breezy(
        X(
            (-0.84, 52),
            (-0.7, 62),
            (-0.5, 70),
            (-0.28, 78),
            (-0.15, 61.5),
            (0.05, 83),
            (0.27, 91),
            (0.42, 82),
            (0.62, 70),
            (0.8, 57),
        ),
        part=(7, 9, 3, 1.6, 3.2),
        vol=[(-25, 82, 30, 14, 1.6), (50, 80, 22, 14, 1)],
    )


# ---- short and close to the head
def moppet(edge, fringe, **k):
    return Cut(around2(edge, fringe), **{**dict(top=4.5, front=4, side=4, back=4), **k})


@hair(94, "Moppet Fringe")
def f():
    return moppet(
        [(-180, -12), (-158, 3), (-136, -10), (-115, 6), (-98, 0), (-85, 31), (-70, 20), (-55, 42)],
        front(*two([(-0.88, 53), (-0.76, 61.5), (-0.58, 55), (-0.39, 63), (-0.19, 56), (0, 63)])),
        hug=(0.45, 0.6),
        top=6,
        front=5.4,
        side=[(80, 6), (40, 5.6), (10, 4)],
        back=[(80, 6), (40, 5.4), (0, 4)],
    )


@hair(5, "Moppet Swoop")
def f():
    return moppet(
        [
            (-180, -14),
            (-158, 1),
            (-136, -12),
            (-115, 4),
            (-97, -1),
            (-84, 31),
            (-69, 21),
            (-56, 42),
        ],
        front(
            (-0.88, 48),
            (-0.7, 54),
            (-0.4, 57.5),
            (0, 62),
            (0.3, 68),
            (0.48, 76),
            (0.6, 83),
            (0.7, 74),
            (0.8, 64),
            (0.88, 54),
        ),
        part=(12.5, 14, 4, 1.8, 3.4),
        hug=(0.45, 0.6),
        top=6,
        front=6,
        side=[(80, 5.6), (40, 5.4), (10, 4)],
        back=[(80, 6), (40, 5.4), (0, 4)],
        vol=[(-10, 78, 40, 16, 1.6)],
    )


# ---- bobs
@hair(124, "Acorn Fringe")
def f():
    return Cut(
        both(
            [
                (-180, -6),
                (-160, 5),
                (-140, -4),
                (-119, 7),
                (-98, -2),
                (-81, 9),
                (-66, 2),
                (-56, 16),
                (-55, 30),
                (-54, 46),
            ]
            + X((-0.82, 61), (-0.6, 62), (-0.3, 62), (0, 62))
        ),
        hug=(0.12, 0.6),
        top=6,
        front=5,
        side=[(80, 5.4), (50, 5.2), (20, 4), (0, 2.4)],
        back=[(80, 5.4), (40, 5), (0, 2)],
    )


@hair(74, "Acorn Swoop")
def f():
    return Guided(
        around2(
            [
                (-180, -6),
                (-163, 4),
                (-146, -4),
                (-128, 7),
                (-111, -1),
                (-95, 11, 0.6),
                (-79, 3, 1.2),
                (-64, 13, 0.6),
            ],
            [(-56, 34)]
            + front(
                (-0.75, 29),
                (-0.67, 38),
                (-0.55, 49),
                (-0.38, 59.5),
                (-0.14, 70.5),
                (0.09, 80.5),
                (0.3, 89),
                (0.42, 83),
                (0.62, 70),
                (0.82, 54),
            )
            + [(55, 33)],
        ),
        hug=(0.35, 0.5),
        part=(7, 9, 3, 1.6, 3.4),
        top=6,
        front=5.4,
        guide=[(76, 17), (98, 20)],
        most=140,
        side=[(80, 5.8), (50, 6.8), (26, 6.4), (14, 7), (0, 4)],
        back=[(80, 5.8), (48, 5.6), (16, 4)],
        vol=[(-25, 78, 34, 16, 1.4)],
    )


@hair(25, "Blunt and Simple")
def f():
    return Cut(
        both(
            [
                (-180, 4),
                (-155, 4),
                (-130, 4.5),
                (-105, 6),
                (-84, 8.5),
                (-63, 11),
                (-61, 30),
                (-58, 47),
            ]
            + X((-0.82, 61.5), (-0.6, 62), (-0.3, 62), (0, 62))
        ),
        hug=(0.0, 0.15),
        top=4.6,
        front=[(60, 4.4), (30, 4), (10, 4.6)],
        side=[(80, 4.6), (50, 4.6), (10, 4.8)],
        back=[(80, 5), (40, 4.8), (0, 4)],
    )


@hair(108, "Open Gable Bob")
def f():
    return Cut(
        both(
            [
                (-180, 4),
                (-155, 4),
                (-130, 4.5),
                (-105, 5.5),
                (-84, 6),
                (-62, 5),
                (-59, 26),
                (-58, 46),
            ]
            + X((-0.82, 60), (-0.7, 71), (-0.55, 79.5), (-0.38, 85.5), (-0.19, 89.5), (0, 91))
        ),
        hug=(0.08, 0.35),
        part=(0, 8, -4, 1.4, 2.2),
        top=4.6,
        front=[(60, 4), (30, 3.6), (6, 4)],
        side=[(80, 4.6), (50, 4.6), (10, 4.4)],
        back=[(80, 4.8), (40, 4.6), (0, 4)],
    )


# ---- short, with a light nape
def snug(side, fringe, **k):
    return Cut(
        around2([(-180, -14), (-157, 2), (-135, -12), (-114, 8)] + side, fringe),
        **{
            **dict(
                hug=(0.35, 0.6),
                top=4.6,
                front=4,
                side=[(80, 4.4), (40, 4), (0, 3)],
                back=[(80, 4.8), (40, 4.4), (0, 3.4)],
            ),
            **k,
        }
    )


@hair(13, "Snug Zigzag")
def f():
    return snug(
        [(-98, 34), (-86, 43), (-74, 34), (-61, 50)],
        front(*two([(-0.86, 57), (-0.66, 70), (-0.42, 59.5), (-0.2, 72), (0, 60)])),
        most=135,
    )


@hair(99, "Snug Lone Lock")
def f():
    return snug(
        [(-98, 24), (-78, 43), (-58, 30), (-47, 43)],
        front(
            (-0.76, 53),
            (-0.6, 65),
            (-0.34, 76),
            (-0.14, 83),
            (0, 66),
            (0.15, 86),
            (0.3, 91),
            (0.44, 84),
            (0.6, 69),
            (0.76, 53),
        ),
        part=(7, 9, 3, 1.5, 3.2),
        vol=[(-25, 84, 30, 14, 1)],
    )


# ---- round caps
def cap(E, **k):
    return Cut(
        both(E),
        **{
            **dict(
                top=6,
                front=4.6,
                side=[(90, 6), (64, 6), (48, 4)],
                back=[(80, 6), (50, 5), (20, 2.4)],
            ),
            **k,
        }
    )


@hair(122, "Button Mushroom")
def f():
    return cap(
        [(-180, 6), (-158, 6.5), (-138, 9), (-121, 17), (-106, 29), (-91, 42), (-77, 53), (-64, 59)]
        + X((-0.77, 56.3), (-0.56, 58), (-0.38, 62.6), (-0.2, 58.8), (0, 58.4)),
        side=[(90, 6.4), (66, 7.2), (50, 7.4), (36, 4)],
        front=5,
        panels=[(-20, 0.9, 7), (20, 0.9, 7)],
        most=130,
    )


@hair(69, "Round Wisp")
def f():
    return Cut(
        around2(
            [(-180, 6), (-158, 6.5), (-138, 9), (-121, 18), (-106, 31), (-91, 43), (-76, 48)],
            X(
                (-0.88, 55),
                (-0.76, 63),
                (-0.55, 72),
                (-0.36, 80),
                (-0.24, 84),
                (-0.12, 62),
                (0.04, 86),
                (0.22, 91),
                (0.4, 84),
                (0.6, 73),
                (0.76, 63),
                (0.88, 55),
            ),
        ),
        part=(5.5, 9, 3, 1.6, 3.2),
        most=130,
        top=6,
        front=4.6,
        side=[(90, 6), (64, 6), (48, 4)],
        back=[(80, 6), (50, 5), (20, 2.4)],
        vol=[(-25, 82, 30, 14, 1.2)],
    )


@hair(35, "Smooth Toadstool")
def f():
    return cap(
        [(-180, 5), (-160, 6), (-140, 10), (-122, 17), (-106, 26), (-91, 37), (-77, 45), (-64, 53)]
        + X((-0.72, 58.5), (-0.5, 64), (-0.22, 67.5)),
        top=4.6,
        front=4,
        side=[(84, 4.6), (60, 4.6), (44, 3.4)],
        back=[(80, 4.8), (50, 4.4), (20, 2.4)],
        most=135,
    )


@hair(113, "Pudding Bowl")
def f():
    return cap(
        [
            (-180, 7),
            (-158, 7),
            (-138, 9),
            (-121, 14.5),
            (-106, 23),
            (-91, 31),
            (-77, 37.5),
            (-63, 43.5),
        ]
        + X((-0.78, 50.5), (-0.6, 54.3), (-0.4, 56.6), (-0.2, 57.6), (0, 58)),
        top=4.4,
        front=3.8,
        side=[(84, 4.4), (60, 4.4), (44, 3.4)],
        back=[(80, 4.6), (50, 4.2), (20, 2.4)],
        most=135,
    )
