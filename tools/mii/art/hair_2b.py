# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.
"""Hairstyles, set 2b. What they share with set 2a is in tools_2.py"""

from tools_2 import *


def plan(d, h):
    return np.array([math.sin(rad(d)), math.cos(rad(d))]) * arc(
        h
    )  # the head's surface spread out flat, crown in the middle


def unplan(p):
    return D(math.atan2(p[0], p[1])), unarc(math.hypot(*p))


def glide(x, a, b):
    t = ramp(x, a, b)
    return t * t * (3 - 2 * t)


def sew(a, oa, b, ob):
    """closes the strip between an upper row of points (their places a, first number oa) and a lower one"""
    i = []
    p = q = 0
    m, n = len(a) - 1, len(b) - 1
    while p < m or q < n:
        if q == n or (p < m and a[p + 1] + a[p] <= b[q + 1] + b[q]):
            i.append((oa + p, ob + q, oa + p + 1))
            p += 1
        else:
            i.append((oa + p, ob + q, ob + q + 1))
            q += 1
    return i


def cloth(rows, top=None, rim=None, flip=False):
    """rows of points, each (places, points), sewn together from above. top: a point that closes it above, rim: a last row that turns in and is dark"""
    v = [] if top is None else [top]
    i = []
    o = []
    for a, P in rows:
        o.append(len(v))
        v += list(P)
    if top is not None:
        i += [(0, 1 + c, 2 + c) for c in range(len(rows[0][0]) - 1)]
    for k in range(len(rows) - 1):
        i += sew(rows[k][0], o[k], rows[k + 1][0], o[k + 1])
    m = Mesh(v, [(a, c, b) for a, b, c in i] if flip else i)
    if rim:
        n = len(m.v)
        m.v = np.vstack([m.v, rim[1]])
        m.n = np.vstack([m.n, np.tile([0, -1.0, 0], (len(rim[1]), 1))])
        m.i = np.vstack([m.i, sew(rows[-1][0], o[-1], rim[0], n)])
    return m


class Flow(Cut):
    """A cap whose hair runs from a whorl (apex: direction, height; also away from the crown) to the edge, in rings of (share of the way, number of columns or their directions).
    side: (direction, height), front: (x, height, lift); the lift of the edge may be left out. fn(d,h) adds to the thickness, add(g,e) too: g share of the way, e the direction where the hair ends. form(point,g,e) moves every point. rim: with an edge that turns in
    """

    RINGS = ((0.13, 8), (0.3, 13), (0.47, 17), (0.64, 20), (0.8, 22), (0.93, 22))

    def __init__(
        s, side, front, apex=(0, 100), rings=RINGS, lift=0.9, add=None, rim=True, form=None, **k
    ):
        super().__init__(side, [q[:2] for q in front], **{"floor": -0.4, **k})
        L = [lift if np.ndim(lift) == 0 else np.interp(a, *zip(*lift)) for a, _ in side]
        lift = lift if np.ndim(lift) == 0 else lift[-1][1]
        s.lift = np.array(L + [q[2] if len(q) > 2 else lift for q in front] + L[::-1], float)
        s.apex, s.rings, s.add_, s.rimmed, s.form = apex, rings, add, rim, form

    def pos(s, d, h, t):
        """the point that stands t off the head (or, below the ears, off a line between the head and straight down)"""
        s.thickness = lambda d, h: t
        p = Cut.at(s, d, h)
        del s.thickness
        return p

    def ring(s, g, ds):
        A = plan(*s.apex)
        P = []
        for e in ds:
            d, h = unplan(A + (plan(e, s.end(e)) - A) * g)
            p = s.at(d, min(h, 99.4), s.add_(g, e) if s.add_ else 0)
            P.append(s.form(p, g, e) if s.form else p)
        return ds, P

    def cap(s, k):
        A = s.apex
        ds = [d for d, _ in s.e]
        R = [
            s.ring(
                g,
                list(np.linspace(-180, 180, max(6, round(n * k)) + 1)) if isinstance(n, int) else n,
            )
            for g, n in s.rings
        ] + [(ds, [s.pos(d, h, t) for (d, h), t in zip(s.e, s.lift)])]
        top = s.at(A[0], min(A[1], 100), s.add_(0, 0) if s.add_ else 0)
        return cloth(
            R,
            s.form(top, 0, 0) if s.form else top,
            (
                (
                    ds,
                    [SKULL.point(rad(d), Y(np.clip(h + 3, 4, 99)), -0.6 - DEEP(h)) for d, h in s.e],
                )
                if s.rimmed
                else None
            ),
        )

    def mesh(s, limit=250):
        if s.done is not None:
            return s.done
        for k in (1.1, 1, 0.92, 0.85, 0.78, 0.7, 0.62, 0.55, 0.48):
            m = s.cap(k)
            if len(m.v) + sum(len(p.v) for p in s.parts) <= limit:
                break
        for q in s.parts:
            m = m + q
        s.done = m
        return m

    def under_hat(s):
        h = object.__new__(type(s))
        h.__dict__.update(s.__dict__)
        h.done = None
        h.t = {**s.t, "top": min(s.t["top"], 1.2)}
        h.press = True
        h.fn = HAT
        h.add_ = h.form = None
        h.lift = np.where(s.e[:, 1] > 60, np.minimum(s.lift, 1.0), s.lift)
        h.apex = (0, 100)
        h.floor = 1.0
        h.t.update(sides=max(s.t["sides"], 1.7), back=max(s.t["back"], 2.4))
        h.lift = np.where(s.e[:, 1] > 60, h.lift, np.maximum(h.lift, 1.2))
        h.rimmed = True
        if s.apex[1] < 99:
            h.rings = Flow.RINGS
        h.parts = [p for p in s.parts if p.v[:, 1].max() < Y(80)]
        h.extras = []
        return h


NAPE = [
    (-180, 9),
    (-157, 9.5),
    (-139, 17),
    (-121, 35),
    (-110, 47),
    (-100, 54.5),
]  # the usual hairline behind the ear of a short cut


class Ropes(Cut):
    """eight thick ropes of hair side by side: each starts with a knob at the hairline, runs back over the head and hangs down behind, where all of them are one solid body. low: how far down each ends, from the middle to the side; fan: directions in which the lines between them hang"""

    P = [
        [(0, 88), (0, 99.9), (180, 87)],
        [(35, 86), (92, 96.5), (153, 83)],
        [(59, 75), (90, 87.5), (127, 75)],
        [(73, 62), (95, 74), (114, 63)],
        [(84, 46.5), (100, 54), (112, 48.5)],
    ]
    press = 0

    def __init__(s, low, fan, hug, wall=(9.5, -10), h4=36):
        super().__init__([(-180, 40)], [(0, 80)], thick=0, hug=hug)
        s.low, s.wall = low, wall
        s.P = [
            p + [(d, h), (d, g)]
            for p, d, h, g in zip(
                s.P, fan, (60, 58, 54, 49, 44), (h4 + 4, h4 + 3, h4 + 1, h4 - 2, h4 - 6)
            )
        ]

    def way(s, a, k):
        """where rope position a (0 the middle, whole numbers are the lines between ropes) is at step k (0..4) of the way"""
        j = min(int(abs(a)), 3)
        f = abs(a) - j
        x = [
            [float(np.interp(k, range(5), [plan(*q)[c] for q in s.P[b]])) for c in (0, 1)]
            for b in (j, j + 1)
        ]
        d, h = unplan(np.array(x[0]) * (1 - f) + np.array(x[1]) * f)
        return math.copysign(abs(d), a) if a else d, h

    def put(s, a, k, t):
        d, h = s.way(a, min(k, 4))
        e = s.low[min(int(abs(a)), 3)]
        h = h + (e - h) * max(k - 4, 0) / 2
        return (
            s.pos(d, h, min(t, 1.0) if s.press and h > 60 else t)
            if not s.press or h < 66 or abs(d) > 88
            else s.pos(d, h, -2.2)
        )

    def pos(s, d, h, t):
        s.thickness = lambda *_: t
        return s.at(d, h)

    def mesh(s, limit=250):
        R = []
        dark = []
        B = range(-4, 4)
        two = [x for b in B for x in ((b, b), (b + 0.27, b + 0.5), (b + 0.73, b + 0.5))] + [(4, 4)]
        one = [x for b in B for x in ((b, b), (b + 0.5, b + 0.5))] + [(4, 4)]
        num = 0
        for k, c, line, rope in (
            (0, one, -4, -1.0),
            (0.14, two, -4, 3.9),
            (1.0, one, 1.6, 4.8),
            (2.0, one, 3.4, 5.8),
            (3.1, one, 4.2, 5.8),
        ):
            P = []
            for a, m in c:
                gap = a == int(a)
                edge = gap and abs(a) == 4
                P.append(s.put(a, k, -1.7 if edge and k > 1.5 else line if gap else rope))
                dark += [num + len(P) - 1] * (gap and not edge)
            R.append(([a for a, _ in c], P))
            num += len(c)
        P = []
        c = []
        for b in B:
            up = max(s.low[int(abs(b + 0.5))], s.low[int(abs(b - 0.5))] if b > -4 else 0) + 8
            c += [b, b + 0.16, b + 0.84]
            e = s.low[int(abs(b + 0.5))]
            P += [s.pos(s.way(b, 4)[0], e if b == -4 else up, 2.4 if b == -4 else 2.6)] + [
                s.pos(s.way(q, 4)[0], e, 3.2) for q in (b + 0.16, b + 0.84)
            ]
            dark += [num + len(P) - 3] * (b > -4)
        c.append(4)
        P.append(s.pos(s.way(4, 4)[0], s.low[3], 2.4))
        R.append((c, P))
        m = groove(cloth(R, flip=True), dark, 0.6)
        o = len(m.v)
        z = np.cumsum([0] + [len(x) for x, _ in R])
        W = [
            np.array([x, Y(h), s.wall[1]])
            for x in (-s.wall[0], s.wall[0])
            for h in (40, max(s.low) + 2)
        ]
        J = [
            (o, o + 1, o + 3),
            (o, o + 3, o + 2),
            (o + 1, z[5] + 12, o + 3),
        ]  # the wall behind the neck and the bottom
        a, b, c_, d = z[4], z[5], z[5] - 1, z[6] - 1
        J += [(a, b, o + 1), (a, o + 1, o), (d, c_, o + 3), (o + 3, c_, o + 2)]
        J += [(o + 1 if k < 12 else o + 3, z[5] + k, z[5] + k + 1) for k in range(24)]
        m.v = np.vstack([m.v, W])
        m.n = np.vstack([m.n, [[0, -0.4, 0.92]] * 4])
        m.i = np.vstack([m.i, J])
        s.done = m
        return m

    def under_hat(s):
        h = object.__new__(Ropes)
        h.__dict__.update(s.__dict__)
        h.done = None
        h.press = 1
        return h


def crop(front, burn=(46, 46), t=(2.4, 1.6, 1.2, 2.0), **k):
    """a short cut: thin sides, a sideburn that ends at the heights burn (behind, in front), round back"""
    k = {"lift": [(-180, 2.0), (-150, 1.6), (-117, 1.8), (-105, 0.9)], **k}
    return Flow(
        NAPE + [(-91, burn[0] + 7), (-88.5, burn[0]), (-76, burn[1])],
        front,
        thick=dict(top=t[0], front=t[1], sides=t[2], back=t[3]),
        **{"hug": 1.0, "fn": lambda d, h: 1.2 * bell(abs(d) - 126, 32) * bell(h - 44, 20), **k}
    )


def patch(s, rows, lift):
    """a small flat piece of hair on each side of the head. rows: (height, directions from back to front)"""
    for x in (-1, 1):
        s.add(
            cloth(
                [
                    (range(len(ds)), [s.pos(-x * d, h, t) for d, t in zip(ds[::-x], lift)])
                    for h, ds in rows
                ]
            ),
            "patch",
        )
    return s


@hair(45, "Classic Crop")
def f():
    return crop(
        mir([(-23.2, 57), (-21.4, 67), (-18, 76.5), (-13, 81.6), (-6.5, 84), (0, 84.8)]),
        t=(2.4, 1.6, 1.2, 2.6),
    )


@hair(23, "Clipper Cut")
def f():
    add = lambda g, e: 5.2 * bell(g - 0.93, 0.3) * glide(-abs(e), -52, -24)
    return crop(
        mir(
            [
                (-22.9, 61),
                (-20.6, 70),
                (-17.6, 79),
                (-13.6, 82.6, 3.4),
                (-6, 83.4, 4.6),
                (0, 83.6, 4.6),
            ]
        ),
        (52, 52),
        (1.0, 0.7, 0.6, 2.4),
        add=add,
    )


@hair(30, "Polished Dome")
def f():
    return Bare()


@hair(36, "Table Top")
def f():
    def form(
        p, g, e
    ):  # a low, wide board on top, as wide as the temples, that slopes to the back, with an upright front
        u = rad(e)
        B = 22.6 if math.cos(u) > 0 else 23.0
        r = (abs(math.sin(u) / 24.6) ** 3.2 + abs(math.cos(u) / B) ** 3.2) ** -0.3125
        x, z = r * math.sin(u), r * math.cos(u)
        k = 0.6
        top = lambda z: 50.8 + 0.035 * z
        w = glide(math.cos(u), -1.0, 0.1)
        if g <= k:
            t = g / k
            b = np.array([x * t, top(z * t) - 0.7 * t**5, z * t])
        else:
            t = (g - k) / (1 - k)
            q = t ** (3 if abs(e) < 55 else 1)
            a = np.array([x, top(z) - 0.7, z])
            b = a * [1 - q, 1 - t, 1 - q] + p * [q, t, q]
        return p * (1 - w) + b * w

    return crop(
        mir([(-22.6, 60), (-20.4, 70), (-18.6, 77.4), (-15, 78.6), (-7, 78.8), (0, 78.8)]),
        (49, 48),
        (5, 1.8, 1.3, 2.6),
        form=form,
        rings=((0.3, 9), (0.54, 16), (0.6, 20), (0.68, 20), (0.82, 18), (0.94, 18)),
    )


@hair(118, "Brushed Back Roll")
def f():
    return Fall(
        mir([(-22, 48), (-21.6, 62), (-19.4, 73), (-14.6, 80.5), (-8, 82.8), (0, 83)]),
        [(34, 74), (24, 80)],
        [(92, 16.5), (112, 12), (136, 4), (180, -1)],
        [
            (38, 25, 22.4, 24.4, 0),
            (22, 23.4, 19, 22, -1),
            (6, 18.4, 13.5, 18.6, -2.5),
            (-4, 14, 10, 15, -3),
        ],
        dict(top=4.4, front=4, sides=4.4, back=4.4),
        hb=9,
        low=(42, 31, 20, 9),
        fn=lambda d, h: 0.9 * bell(d, 60) * bell(h - 88, 9),
    )


@hair(54, "Big Dandelion")
def f():
    c = np.array([0, 32.4, -5.0])

    def form(p, g, e):  # out to the big ball, which curves in towards the edge
        r = np.array([36.8, 32, 27.4 if p[2] > c[2] else 33.0])
        q = (p - c) / r
        k = np.linalg.norm(q)
        return c + r * q * (
            1 + (1 / k - 1) * (1 - ramp(g, 0.9 if abs(e) < 56 else 0.72, 1.06) ** 2) ** 0.5
        )

    s = Flow(
        [(-180, 6), (-158, 7), (-138, 15), (-122, 27), (-109, 39), (-98, 50), (-88, 60)],
        mir([(-22.8, 64), (-21, 71.5), (-17, 77.4), (-9, 79), (0, 79.4)]),
        thick=1.0,
        hug=1,
        lift=-0.8,
        form=form,
        rim=False,
        rings=((0.14, 6), (0.28, 11), (0.42, 14), (0.56, 16), (0.71, 16), (0.85, 16), (0.95, 16)),
    )
    s.under_hat = lambda: crop(
        mir([(-22.8, 60), (-21.4, 71), (-17, 80), (-8, 82), (0, 82)]),
        (40, 40),
        (1.0, 1.4, 3.0, 4.0),
    ).under_hat()
    return patch(
        s, [(68, (-86, -70, -54)), (52, (-84, -70, -56)), (35, (-80, -70, -60))], (-0.8, 2.4, -0.8)
    )


@hair(41, "Old Professor")
def f():
    s = Bare(thick=0.0, floor=-3.0, hug=1)
    A = [65, 66, 74, 84, 93, 102, 115, 132, 155, 180]
    A += [360 - a for a in A[-2::-1]]
    n = len(A)
    m = lambda a: min(a, 360 - a)
    w = lambda d: (d + 180) % 360 - 180
    R = []  # the front edge runs beside the outline of the head at an even distance
    hi = lambda a: pchip(
        [65, 66, 75, 86, 100, 125, 180], [79.4, 79.4, 81.2, 82, 82, 81.6, 84.6], m(a)
    )
    lo = lambda a: float(
        np.interp(m(a), [65, 84, 93, 102, 115, 132, 155, 180], [46, 46, 53, 53, 40, 20, 9.5, 9])
    )
    for g, t in ((0, -2.8), (0.04, 1.9), (0.26, 2.9), (0.72, 2.8), (1, 1.7)):
        R.append(
            (
                A,
                [
                    s.at(
                        w(a),
                        float(hi(a) + (lo(a) - hi(a)) * g),
                        t * (0.62 + 0.38 * glide(m(a), 65, 80)) if t < 0 or 65 < a < 295 else -2.8,
                    )
                    for a in A
                ],
            )
        )
    return s.add(cloth(R, rim=(A, [s.at(w(a), lo(a) + 2, -2.6) for a in A])))


@hair(39, "Slicked Notch")
def f():
    N = 27
    add = lambda g, e: (
        3.6 * bell(g - 0.62, 0.5) * glide(-abs(e - 2), -76, -48)
        + (1.0 if e < N else -0.4) * glide(g, 0, 0.4) * glide(-abs(e - N), -50, -8)
        - 4.2 * bell(e - N, 4.5) * glide(g, 0, 0.25)
    )
    c = [
        -180,
        -155,
        -130,
        -110,
        -90,
        -72,
        -54,
        -36,
        -18,
        0,
        12,
        22,
        N,
        32,
        38,
        46,
        56,
        72,
        90,
        110,
        130,
        155,
        180,
    ]
    return crop(
        [
            (-22.9, 58),
            (-21.2, 68),
            (-18.4, 76),
            (-13, 80),
            (-5, 81.2),
            (5, 82),
            (10, 82.8, 0.2),
            (12, 82.4, 0.2),
            (14, 80.4),
            (18.4, 75.6),
            (21.2, 68),
            (22.9, 58),
        ],
        (47, 47),
        (4.4, 2.0, 1.3, 3.4),
        apex=(147, 88.6),
        add=add,
        rings=((0.16, 10), (0.36, c), (0.56, c), (0.76, c), (0.92, c)),
    )


def layer(s, top, locks, notch, mid=None):
    """a layer of locks that grow out of the hair without a seam and lie over the hair below. top: the height where they begin; locks for the right side from the front to the back, mirrored:
    (direction, height, how far the tip stands off, half its width there in degrees, 0 = a point); notch: (direction, height) of the places between them, one more than locks (or as many, if the last lock is the one in the middle of the back).
    mid: (share of the way from top to tip, share of the tip's distance, half width): the locks are thick already there
    """
    V = []
    N = []
    I = []
    o = lambda d, h: SKULL.out(rad(d), Y(np.clip(h, 40, 98)))

    def put(d, h, t, n=None):
        V.append(s.on(d, h, t))
        N.append(o(d, h) if n is None else n)
        return len(V) - 1

    for x in (1, -1):
        at = [put(x * d, h, -0.8) for d, h in notch]
        for k, (d, h, out, w) in enumerate(locks):
            if d == 180 and x < 0:
                continue
            a, b = at[k], at[k + 1] if d < 180 else put(-notch[k][0], notch[k][1], -0.8)
            u = put(x * d, top, -2.2)
            t = o(x * d, max(h, 46)) * [1, 0.4, 1] + [0, 0.4, 0]
            t /= np.linalg.norm(t)
            q = [put(x * (d + y), h, out, t) for y in ((-w, w) if w else (0,))]
            f = [(a, q[0], b)] + ([(b, q[0], q[1])] if w else [])
            if mid:
                g = top + (h - top) * mid[0]
                y = [
                    put(x * (d + y), g, out * mid[1], o(x * (d + y * 2), g))
                    for y in (-mid[2], mid[2])
                ]
                f += [
                    (u, y[0], a),
                    (u, b, y[1]),
                    (u, y[1], y[0]),
                    (a, y[0], q[0]),
                    (b, q[-1], y[1]),
                    (y[0], y[1], q[-1]),
                ] + ([(y[0], q[-1], q[0])] if w else [])
            else:
                f += [(u, q[0], a), (u, b, q[-1])] + ([(u, q[1], q[0])] if w else [])
            I += [(p, r, q_) if x > 0 else (p, q_, r) for p, q_, r in f]
    return s.add(Mesh(V, I, np.array(N)), "layer")


def level(l):
    return lambda d: float(
        pchip(*zip(*l), abs(d))
    )  # a height that depends on the direction, the same on both sides


def under(H):
    """short hair under a hat whose rim is at height H(direction): pressed flat, a wedge in front of the ear, the nape free to see"""
    return crop(
        mir([(-22.5, 60, 0.7), (-21.2, 71, 1.1), (-18.6, 81, 0.9), (-10, 88, 0.2), (0, 90, 0.2)]),
        (43, 46),
        (0.4, 1.2, 1.6, 2.4),
        fn=lambda d, h: 0.7 * bell(abs(d) - 126, 32) * bell(h - 38, 20)
        - 3.0 * ramp(h - H(d) + 5 * glide(abs(d), 76, 100), 6, 12),
    )


@hair(57, "Panelled Cap")
def f():
    H = level([(0, 79), (30, 77.5), (60, 71), (95, 60), (140, 51), (180, 49)])
    s = under(H)
    b = Flow([(-180, 40)], [(0, 80)], thick=0, hug=1)
    W = 3.4
    seam = lambda d: round(d) % 60 == 0
    C = sorted(
        {round(a + q, 1) for a in range(-180, 181, 60) for q in (-W, 0, W) if abs(a + q) <= 180}
        | set(range(-150, 180, 60))
    )
    n = len(C)
    T = [1.0]
    R = []
    I = np.linspace(-180, 180, 13)
    for g, t in ((0.86, 5.7), (0.62, 5.4), (0.32, 4.4), (0, 2.6)):
        w = 1 if g < 0.5 else 1.8
        ds = [
            (
                d
                if seam(d) or (d - 30) % 60 == 0
                else round(d / 60) * 60 + math.copysign(W * w, d - round(d / 60) * 60)
            )
            for d in C
        ]
        R.append(
            (
                C,
                [
                    b.pos(
                        d,
                        H(d) + (96 - H(d)) * g,
                        t + 1.6 * bell(d, 60) * (1 - g) * g * 2 + (1 - g) * glide(abs(d), 90, 130),
                    )
                    for d in ds
                ],
            )
        )
        T += [0.45 if seam(d) else 0.82 if g == 0 else 1.0 for d in C]
    R.append((I, [b.pos(d, H(d) + 1, -2.8) for d in I]))
    T += [0.6] * 13
    s.extra(cloth(R, b.pos(0, 100, 5.8)), T)
    s.extra(ball((0, 56.4, 0), 3, 6, 4, (1, 0.8, 1)), 0.75)
    ds = 61 * np.sin(np.linspace(-1.571, 1.571, 9))
    N = len(ds)
    up = []  # the peak, bent down at its sides
    for g in (0, 1):
        for d in ds:
            u = d / 61
            o = (23 - 5 * u * u) * max(1 - abs(u) ** 3, 0) ** 0.5 * g
            a = b.pos(d, H(d) + 0.5, 1.8)
            up.append(
                a
                + np.array(
                    [
                        a[0] * 0.10 * g,
                        (4.6 - 3.6 * u * u) * g * o / 23 - 1.5 * g * g * abs(u) ** 3,
                        o * (g > 0),
                    ]
                )
            )
    i = lambda r: [
        t
        for r in range(r)
        for c in range(N - 1)
        for q in [r * N + c]
        for t in ((q, q + N, q + N + 1), (q, q + N + 1, q + 1))
    ]
    m = Mesh(up, i(1))
    s.extra(m, 1.0)
    u = Mesh(np.array(up) - [0, 0.8, 0], [(a, c, b) for a, b, c in i(1)])
    return s.extra(u, 0.72)


@hair(34, "Winter Hat")
def f(
    N=38,
    M=8,
    cables=(
        (-90, (0.1, 1, 1.5, 2, 2.6)),
        (0, (0.1, 1, 2, 2.6)),
        (90, (0.1, 1, 1.5, 2, 2.6)),
        (180, (0.1, 0.55, 1, 1.5, 2, 2.6)),
    ),
):
    """a cuff of N/2 bright and N/2 dark upright ribs, a closed crown of M columns that starts behind it, and cables up to the top (direction, where it has points: 0 at the cuff, 1 and 2 at the crown's rings, 3 at the top). There is room for about 150 points, and all of them are used: with more, the ribs get lost"""
    H = level([(0, 67), (35, 66), (70, 58.5), (100, 48), (140, 37), (180, 34)])
    s = under(H)
    b = Flow([(-180, 40)], [(0, 80)], thick=0, hug=1)
    w = 15
    turn = lambda d: (d + 180) % 360 - 180
    bright = lambda k: (k + N // 2) % 2 == 0  # the rib over the nose is a bright one
    ring = lambda a, n, at: (
        [a + 360 * k / n for k in range(n + 1)],
        [at(turn(a + 360 * k / n), k) for k in range(n + 1)],
    )
    rib = lambda k: 4.2 + 0.9 * bright(k)
    dome = lambda g: ring(
        -180 + 180 / M,
        M,
        lambda d, k: b.pos(d, H(d) + w * 0.94 + (97 - H(d) - w * 0.94) * g, 2.6 + 3.4 * g**0.7),
    )
    T = [1.0 if bright(k) else 0.28 for k in range(N + 1)]
    m = cloth(
        [
            dome(0.8),
            dome(0.4),
            dome(0),
            ring(-180, N, lambda d, k: b.pos(d, H(d) + w, rib(k))),
            ring(-180, N, lambda d, k: b.pos(d, H(d), rib(k))),
            ring(-150, 6, lambda d, k: b.pos(d, H(d) + 2, -2.8)),
        ],
        b.pos(0, 100, 5.8),
    )
    s.extra(m, [0.82] * (2 * M + 3) + [0.5] * (M + 1) + T + T + [0.4] * 7)
    top, rows = m.v[0], [
        m.v[1 + j * (M + 1) : 1 + (j + 1) * (M + 1)] for j in (2, 1, 0)
    ]  # the crown's rings from below: each cable lies flat on the faces between two of its columns
    for (
        d,
        R,
    ) in (
        cables
    ):  # two rows of points, dark and brighter by turns, so that dark and brighter slanting stitches follow one another
        c = round((d + 180) * M / 360) - 1
        P = []
        i = []
        o = np.cross(rows[0][c + 1] - rows[0][c], rows[1][c] - rows[0][c])
        o /= np.linalg.norm(o)
        for r in R:
            k = int(r)
            f = r - k
            l, q = [
                rows[k][c + e] * (1 - f) + (rows[k + 1][c + e] if k < 2 else top) * f
                for e in (0, 1)
            ]
            v = q - l
            W = min(3.4 * (1 - 0.13 * r * r) / np.linalg.norm(v), 0.5) if r < 2.3 else 0.38
            P += [
                (l + q) / 2 + v * W * e + (o * 0.2 if k < 2 else np.array([0, 0.12, 0]))
                for e in (-1, 1)
            ]
        for j in range(0, 2 * len(R) - 2, 2):
            i += (
                [(j, j + 1, j + 3), (j, j + 3, j + 2)]
                if d >= 0
                else [(j, j + 1, j + 2), (j + 1, j + 3, j + 2)]
            )
        s.extra(Mesh(P, i), [0.12 if (k + e) % 2 else 0.8 for k in range(len(R)) for e in (0, 1)])
    return s


@hair(89, "Rope Rows")
def f():
    return Ropes((-5, -5, -5, -5), (180, 160, 142, 126, 111), 0.72, wall=(7, -4))


@hair(80, "Rope Curtain Rows")
def f():
    return Ropes((-21, -12, -20, -10), (180, 158, 138, 119, 101), 0.45)


@hair(117, "Sleek and Spiky")
def f():
    s = Fall(
        mir([(-22, 46), (-21, 60), (-18.6, 73), (-14.6, 82), (-8.6, 87), (-4, 86.4), (0, 84.8)]),
        [(34, 71), (24, 73), (14, 78), (2, 85)],
        [(99, -9), (112, -17), (128, -3), (148, -22), (163, -9), (180, -34)],
        [
            (42, 25, 22.6, 25.4, 0),
            (28, 24.8, 21, 24, -0.5),
            (16, 23.2, 17.6, 21.6, -1.4),
            (6, 19.4, 14, 18.6, -2.2),
            (-5, 14.6, 10, 15.6, -3),
            (-34, 8.5, 6, 10, -4.4),
        ],
        dict(top=3.6, front=3, sides=3.0, back=3.4),
        hb=2,
        low=(42, 31, 20, 8, -6),
    )
    for x in (
        1,
        -1,
    ):  # the pointed end of the side hair, a flat strand that lies on the longer hair behind it, closed at its edges
        q = [
            (70, 47, -1.4),
            (98, 46, -1.4),
            (70, 30, 1.3),
            (91, 28, 1.6),
            (72, 12, 2.3),
            (79, 11, 2.2),
            (76, 31, -2.6),
            (97, 27, -2.4),
            (78, 12, -2.6),
            (85, 7, -2.4),
        ]
        m = Mesh(
            [s.on(x * d, h, l) for d, h, l in q],
            [
                c[::x]
                for c in (
                    (0, 2, 3),
                    (0, 3, 1),
                    (2, 4, 5),
                    (2, 5, 3),
                    (0, 6, 2),
                    (2, 6, 8),
                    (2, 8, 4),
                    (1, 3, 7),
                    (3, 5, 9),
                    (3, 9, 7),
                    (4, 8, 9),
                    (4, 9, 5),
                )
            ],
        )
        n = (
            m.n
            + shades(s, m.v)
            * np.array([9 if k < 2 else 2.5 if l > 0 else 0.4 for k, (_, _, l) in enumerate(q)])[
                :, None
            ]
        )
        m.n = n / np.linalg.norm(n, axis=1, keepdims=True)
        s.add(m)
    return s


class Strands(Fall):
    """a Fall whose hair is broad rounded strands side by side from the crown to the hem: every second column behind the front borders is a groove. ends: (height, how far up it is separate from the next) of each strand from the front to the middle of the back; full: how far the strands stand out, grow: (heights between which they rise out of the smooth crown)"""

    def __init__(s, front, side, ends, body, full=2.4, grow=(95, 74), blunt=0.3, **k):
        s.full, s.grow, N = full, grow, len(ends) * 2 - 1
        super().__init__(
            front, side, [(90, -20), (180, -20)], body, fn=s.round, n=(N, k.pop("nf")), **k
        )
        P = s.P[0]
        s.step = (180 - P) / N
        hem = []
        for j, (h, gap) in enumerate(ends):
            m = P + s.step * (2 * j + 1)
            w = s.step * blunt
            hem += [(m - w, h), (m + w, h)] if m < 179 else [(180 - w, h), (180, h - 1)]
            if j < len(ends) - 1:
                hem.append((m + s.step, max(h, ends[j + 1][0]) + gap))
        s.H = [hem, hem]

    def round(s, d, h):
        if not hasattr(s, "step") or abs(d) < s.P[0]:
            return 0
        return (
            s.full
            * (0.5 - 0.5 * math.cos(math.pi * (abs(d) - s.P[0]) / s.step))
            * ramp(-h, -s.grow[0], -s.grow[1])
        )

    def net(s, ns, nf):
        m = Fall.net(s, s.n[0], nf)
        q = [x * (s.P[0] + s.step * 2 * j) for j in range(1, s.n[0] // 2 + 1) for x in (-1, 1)]
        V = [s.ring(d, h) for d in q for h in s.rings if h < s.grow[0] - 3] + [
            s.edge(d, h) for d in q for a, h in s.H[0] if abs(a - abs(d)) < 0.01
        ]
        s.dark = [k for k, v in enumerate(m.v) if min(np.linalg.norm(v - p) for p in V) < 0.02]
        return groove(m, s.dark, 0.62)

    def under_hat(s):
        h = Fall.under_hat(s)
        h.rings = [96, 86, 75, 62, 48] + s.rings[3:]
        h.most = 175
        h.fn = lambda a, b: 0.6 * s.round(a, min(b, 60)) * ramp(-b, -64, -46)
        return h

    def over(s, root, front, ridge, back, tips, k=0.3):
        """a shorter strand on both sides that lies over the others. All points are (direction, height, how far it stands off): its root, then from above to below its front edge, its ridge and its back edge, which come out of the hair without a seam, and the round end (front, lowest and back point)"""
        n = len(ridge)
        q = (
            [root]
            + [p for r in zip(front, ridge, back) for p in r]
            + list(tips)
            + [(tips[1][0], tips[1][1] + 7, -2.6)]
        )
        e = 3 * n + 1
        I = [(0, 1, 2), (0, 2, 3)]
        for r in range(n):
            a = 1 + 3 * r
            I += [
                (a, a + 3, a + 4),
                (a, a + 4, a + 1),
                (a + 1, a + 4, a + 5),
                (a + 1, a + 5, a + 2),
            ]
        I += [(e - 3, e + 3, e), (e, e + 3, e + 1), (e + 1, e + 3, e + 2), (e + 2, e + 3, e - 1)]
        for x in (1, -1):
            m = Mesh([s.on(x * d, h, l) for d, h, l in q], [c[::x] for c in I])
            r = (
                m.n
                + shades(s, m.v)
                * np.array([9.0] + [9.0, 1.5, 9.0] * n + [1.0, 1.5, 1.0, 0.1])[:, None]
            )
            m.n = r / np.linalg.norm(r, axis=1, keepdims=True)
            s.add(groove(m, [e, e + 2], k))
        return s


@hair(42, "Rocker Curtain")
def f():
    s = Strands(
        mir([(-21, 38), (-19, 52), (-15.6, 64), (-11, 75), (-6, 84.5), (-2.4, 88), (0, 88)]),
        [(26, 68), (10, 67), (-6, 66), (-16, 67)],
        [(-22, 20), (-30, 21), (-25, 20), (-32, 0)],
        [
            (40, 26, 23, 24.5, 0),
            (26, 25.8, 21.8, 24.2, 0),
            (8, 24.8, 19, 23.4, -0.3),
            (-10, 22.6, 16, 21, -0.8),
            (-30, 18.6, 12.6, 17.4, -1.5),
        ],
        thick=dict(top=5.4, front=4, sides=3.4, back=3.6),
        groove=(0, 2.4, 9),
        most=130,
        nf=10,
        rings=(95, 77, 49),
        low=(16,),
        hb=-10,
    )
    s.over(
        (26, 92, -1.6),
        [(50, 62, -1.4)],
        [(67, 58, 2.1)],
        [(82, 62, -1.6)],
        [(61, 42, 2.0), (70, 36, 3.0), (80, 42, 2.2)],
    )
    return s.over(
        (141, 86, -1.4),
        [(123, 64, -1.6)],
        [(142, 54, 2.0)],
        [(159, 64, -1.6)],
        [(135, 30, 1.8), (146, 23, 2.6), (156, 30, 1.8)],
        0.45,
    )


def shades(s, P):
    """the way the finished cap looks at the places of the cap nearest to these points: parts that lie on it with this shade have no visible root"""
    if not hasattr(s, "plain"):
        k = s.parts
        s.parts = []
        s.plain = s.mesh(700)
        s.parts, s.done = k, None
    m = s.plain
    i = m.i
    w = np.array([(a / 6, b / 6, 1 - (a + b) / 6) for a in range(7) for b in range(7 - a)])
    q = np.einsum("sc,tcx->tsx", w, m.v[i]).reshape(-1, 3)
    n = np.einsum("sc,tcx->tsx", w, m.n[i]).reshape(-1, 3)
    r = np.array([n[np.linalg.norm(q - p, axis=1).argmin()] for p in P])
    return r / np.linalg.norm(r, axis=1, keepdims=True)


def tile(s, d, top, mid, low, w, e, h, out, tip=2.2):
    """a tuft like a roof tile, on both sides of the head: a closed body of its own, whose root (direction d, heights top, mid and low, half width w in degrees) lies in the hair; its blunt end is at (direction e, height h) and stands so far off. The root of a lower one begins far above the end of the one over it, so that nothing shines through between them"""
    for x in (1, -1):
        o = lambda a, b: SKULL.out(rad(x * a), Y(b))
        c = s.on(x * e, h, out)
        u = rad(x * e)
        g = np.array([math.cos(u), 0, -math.sin(u)]) * x * tip / 2
        m = Mesh(
            [
                s.on(x * d, top, -2.6),
                s.on(x * (d - w), mid, -1.8),
                s.on(x * d, low, -2.4),
                s.on(x * (d + w), mid, -1.8),
                c - g,
                c + g,
            ],
            [t[::x] for t in ((0, 1, 4), (0, 4, 5), (0, 5, 3), (1, 2, 4), (2, 5, 4), (2, 3, 5))],
        )
        z = shades(s, m.v[:4])
        n = m.n + np.array(
            [z[0] * 5, z[1] * 3, z[2] * 0.5, z[3] * 3, o(e, max(h, 46)), o(e, max(h, 46))]
        )
        m.n = n / np.linalg.norm(n, axis=1, keepdims=True)
        s.add(m, "tile")
    return s


TILES = (
    (70, 90, 82, 58, 30, 72, 69, 8.5),
    (98, 80, 74, 38, 28, 92, 47, 8.7),
    (84, 60, 54, 12, 28, 86, 19, 8),
    (134, 82, 76, 42, 26, 138, 46, 5),
    (130, 56, 48, 14, 26, 136, 16, 5),
)


@hair(73, "Wild Shingles")
def f():
    s = Fall(
        [
            (-22.6, 46),
            (-19.4, 46),
            (-16.4, 65),
            (-9, 51),
            (-2.4, 68),
            (1.6, 57.5),
            (7, 82),
            (9.4, 86),
            (12.6, 77),
            (18.6, 48),
            (22.6, 44),
        ],
        [(34, 66), (14, 63), (-2, 60), (-17, 57)],
        [(72, 5), (88, -11), (104, 6), (122, -18), (146, 1), (180, -28)],
        [
            (40, 25.4, 23, 24.6, 0),
            (24, 25.6, 20.8, 23.6, 0),
            (6, 23, 17, 20.4, -1),
            (-12, 17.6, 12, 16.4, -2),
            (-28, 13, 9, 12.5, -2),
        ],
        dict(top=5, front=4, sides=4, back=4.4),
        crown=(6, -2),
        most=100,
        n=(7, 11),
        rings=(95, 80, 58),
        low=(38, 18, -2),
        hb=0,
    )
    for q in TILES:
        tile(s, *q)
    return s


@hair(75, "Hero Mop")
def f():
    s = Fall(
        mir([(-21, 38), (-18.6, 53), (-15.4, 61), (-8.6, 79), (-5, 72), (-1.2, 57), (0, 56.4)]),
        [(34, 66), (18, 64), (0, 60)],
        [(74, 15), (87, 0), (101, 15), (120, -13), (137, 2), (154, -20), (167, -4), (180, -26)],
        [
            (40, 25.6, 23, 24.4, 0),
            (24, 26, 20.6, 23.6, 0),
            (6, 23.8, 17, 20.6, -1),
            (-12, 18.4, 11.4, 16.6, -2),
            (-28, 13, 9, 13, -2),
        ],
        dict(top=4.2, front=3.8, sides=4, back=4.6),
        most=112,
        n=(9, 12),
        rings=(96, 84, 64),
        low=(40, 20, 2),
        hb=2,
    )
    for x in (-1, 1):  # the two tufts begin near the middle of the head and lean outwards
        q = [s.on(x * d, h, -1.2) for d, h in ((12, 98), (48, 84), (88, 86), (140, 93))]
        m = Mesh(
            q + [np.array([x * 23.6, 58, 0])],
            [(a, b, 4)[::x] for a, b in ((0, 1), (1, 2), (2, 3), (3, 0))],
        )
        m.n[:4] = [
            SKULL.out(rad(x * d), Y(h)) for d, h in ((12, 98), (48, 84), (88, 86), (140, 93))
        ]
        s.add(m)
    return layer(
        s,
        82,
        [(57, 45, 2.8, 2), (87, 53, 7, 2), (114, 35, 7, 2), (150, 29, 6.4, 2)],
        [(48, 64), (73, 56), (100, 46), (132, 38), (172, 38)],
    )
