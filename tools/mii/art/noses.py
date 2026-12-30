# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.
"""The 18 noses: solid shape and line picture. Everything is written in nose units (x to the right, y up, 0,0 = the place of the nose; the eyes end at 2, the mouth is at -6.7).
First a fine skin is laid (form, blob), then lean() picks at most 32 points of it, the same on both sides, and gives them the direction of the fine skin, so that few points look round.
The lines are not drawn by hand: they run along the outline of the solid nose, so they always lie against it.
"""

from registry import *
from PIL import ImageFilter

T = 1.04
LAP = 0.18
BASE = (
    -2.2
)  # thickness of the lines, how much of it hides under the nose, how deep a nose reaches into the head


def form(rows, p=2.2, k=3.5, N=90, n=45):
    """one smooth skin. rows from top to bottom: (y, half width, out[, half width of the ridge, out of the wings]), as one sees them above the face. With a ridge the rest of the width is a pair of round wings.
    p: 2 = round, 3 = boxy across"""
    R = np.array([(list(r) + [0] * 5)[:5] for r in rows], float)
    d = np.r_[0, np.cumsum(np.hypot(np.hypot(*np.diff(R[:, :2], axis=0).T), np.diff(R[:, 2])))]
    R = np.array(
        [pchip(d, c, np.linspace(0, d[-1], N)) if np.ptp(c) else np.full(N, c[0]) for c in R.T]
    ).T
    v = []
    U = np.sin(np.linspace(-1, 1, n) * math.pi / 2)
    for y, w, o, rw, g in R:
        P = np.interp(o, [0, 3], [1.6, p])
        Z = max(o, 0) * (1 - abs(U) ** P).clip(0) ** (
            1 / P
        )  # flat things are pointed across, so they melt into the face
        if g > 0.05:
            c = min(rw / w, 0.8)
            a = max(o, 0) * (1 - abs(U * w / rw).clip(0, 1) ** p) ** (1 / p)
            b = g * (1 - ((abs(U) - c) / (1 - c)).clip(0) ** 2).clip(0) ** 0.5
            Z = (a**k + b**k) ** (1 / k)
        v += zip(U * w, [y] * n, Z + min(o, 0))
    m = Mesh(
        v,
        [
            t
            for r in range(N - 1)
            for c in range(n - 1)
            for a in (r * n + c,)
            for t in ((a, a + n, a + n + 1), (a, a + n + 1, a + 1))
        ],
    )
    top = np.arange(N) < R[:, 2].argmax()
    return (
        m,
        np.c_[-R[:, 1], R[:, 0], np.minimum(R[:, 2] - 0.6 * top, 0.45)][
            R[:, 2] > np.where(top, -0.2, 0.25)
        ],
    )  # at the top the sides sink in first, so that the bridge ends round


def blob(half, out, mid, p=2.1, m=72, n=30):
    """a round lump. half: its outline on the left from the top to the bottom; out: how far it sticks out, a number or a function of x; mid: height of its foremost point"""
    q = np.array(smooth(half + [(-a, b) for a, b in half[::-1] if a], True, 20))
    q = np.vstack([q, q[:1]])
    d = np.r_[0, np.cumsum(np.hypot(*np.diff(q, axis=0).T))]
    r = np.array([np.interp(np.linspace(0, d[-1], m + 1), d, c) for c in q.T]).T
    o = np.array([0, mid])
    f = out if callable(out) else lambda x: out
    v = []
    for k in np.sin(np.linspace(0, 1, n) * math.pi / 2):
        g = o + (r - o) * k
        v += [(x, y, f(x) * (1 - k**p) ** (1 / p)) for x, y in g]
    a = m + 1
    e = Mesh(
        v,
        [
            t
            for j in range(n - 1)
            for c in range(m)
            for i in (j * a + c,)
            for t in ((i, i + a, i + a + 1), (i, i + a + 1, i + 1))
        ],
    )
    g = r[: m // 2 + 1]
    return e, np.c_[g, np.full(len(g), 0.45)]


def lean(skin, inner, side=7, low=(0, 4, 8), hole=(), bend=1.6, err=4.0):
    """the skin with few points. inner: places (x,y) on the left half and in the middle; side: points of the outline on each side; low: which of them (0 = top, side+1 = bottom) go down into the head; hole: a triangle that stays open"""
    m, e = skin
    e = np.array([p for p in e if p[0] <= 0])
    e = np.vstack([[0, e[0, 1], max(e[0, 2], -0.2)], e, [0, *e[-1, 1:]]])
    g = np.diff(e[:, :2], axis=0)
    l = np.hypot(*g.T)
    e = e[np.r_[True, l > 1e-6]]
    g = np.diff(e[:, :2], axis=0)
    l = np.hypot(*g.T)
    a = np.unwrap(np.arctan2(g[:, 1], g[:, 0]))
    s = np.r_[0, np.cumsum(l)]
    w = np.r_[0, np.cumsum(l + bend * np.r_[0, abs(np.diff(a))])]
    E = np.array([np.interp(np.linspace(0, w[-1], side + 2), w, c) for c in e.T]).T
    E[[0, -1], 0] = 0
    A = m.v[m.i[:, 0]]
    B = m.v[m.i[:, 1]] - A
    C = m.v[m.i[:, 2]] - A
    D = B[:, 0] * C[:, 1] - B[:, 1] * C[:, 0]
    k = D > 1e-6
    A, B, C, D = A[k], B[k], C[k], D[k]
    V = list(E)
    for x, y in [*inner, *hole]:
        u = ((x - A[:, 0]) * C[:, 1] - (y - A[:, 1]) * C[:, 0]) / D
        t = (B[:, 0] * (y - A[:, 1]) - B[:, 1] * (x - A[:, 0])) / D
        ok = (u > -1e-4) & (t > -1e-4) & (u + t < 1 + 1e-4)
        assert ok.any(), (x, y)
        V.append((x, y, (A[:, 2] + u * B[:, 2] + t * C[:, 2])[ok].max()))
    V = np.array(V)
    n = len(V)
    h = n - len(hole)
    near = lambda q: np.linalg.norm(m.v - q, axis=1)
    mid = sorted([i for i in range(n) if V[i, 0] == 0], key=lambda i: -V[i, 1])
    K = (
        {(i, i + 1) for i in range(side + 1)}
        | {(min(p), max(p)) for p in zip(mid, mid[1:])}
        | ({(h, h + 1), (h + 1, h + 2), (h, h + 2)} if hole else set())
    )
    X = lambda a, b, c: (V[b, 0] - V[a, 0]) * (V[c, 1] - V[a, 1]) - (V[b, 1] - V[a, 1]) * (
        V[c, 0] - V[a, 0]
    )
    cross = (
        lambda a, b, c, d: not {a, b} & {c, d}
        and X(a, b, c) * X(a, b, d) < -1e-9
        and X(c, d, a) * X(c, d, b) < -1e-9
    )
    P = V[: side + 2]
    inside = (
        lambda q: sum(
            (a[1] > q[1]) != (b[1] > q[1])
            and q[0] < a[0] + (q[1] - a[1]) / (b[1] - a[1]) * (b[0] - a[0])
            for a, b in zip(P, np.roll(P, -1, 0))
        )
        % 2
    )
    for a, b in sorted(
        [(a, b) for a in range(n) for b in range(a + 1, n)],
        key=lambda k: np.linalg.norm(V[k[0]] - V[k[1]])
        + err * max(near(V[k[0]] * (1 - t) + V[k[1]] * t).min() for t in (0.3, 0.5, 0.7)),
    ):
        if (
            (a, b) not in K
            and inside((V[a] + V[b]) / 2)
            and not any(cross(a, b, *k) for k in K)
            and not (V[a, 0] == 0 == V[b, 0])
        ):
            K.add((a, b))
    I = []
    for a in range(n):
        for b in range(a + 1, n):
            for c in range(b + 1, n):
                if (
                    {(a, b), (b, c), (a, c)} <= K
                    and abs(X(a, b, c)) > 1e-9
                    and not (hole and a == h)
                    and not any(
                        X(a, b, d) * X(a, b, c) > 1e-9
                        and X(b, c, d) * X(a, b, c) > 1e-9
                        and X(c, a, d) * X(a, b, c) > 1e-9
                        for d in range(n)
                    )
                ):
                    I.append((a, b, c) if X(a, b, c) > 0 else (a, c, b))
    N = []
    for q in V:
        d = near(q)
        j = np.argsort(d)[:6]
        N.append((m.n[j] / (d[j] + 0.05)[:, None]).sum(0) * [q[0] != 0, 1, 1])
    for j in low:
        V = np.vstack([V, [*V[j, :2], BASE]])
        N.append(N[j] * [1, 1, 0] + [0, 0, 1e-3])
    a = b = 0
    z = lambda j: n + j  # the wall between outline and head
    while a < side + 1 or b < len(low) - 1:
        if b == len(low) - 1 or a < side + 1 and a + 1 <= (low[b] + low[b + 1]) / 2 + 0.01:
            I.append((a, z(b), a + 1))
            a += 1
        else:
            I.append((a, z(b), z(b + 1)))
            b += 1
    N = np.array(N)
    N /= np.linalg.norm(N, axis=1, keepdims=True)
    F = [i for i in range(len(V)) if V[i, 0] != 0]
    W = {i: len(V) + k for k, i in enumerate(F)}
    q = Mesh(
        np.vstack([V, V[F] * [-1, 1, 1]]),
        I + [tuple(W.get(j, j) for j in t[::-1]) for t in I],
        np.vstack([N, N[F] * [-1, 1, 1]]),
    )
    r = e[e[:, 2] > 0.3][:, :2]
    q.rim = np.vstack([r, (r * [-1, 1])[::-1]])
    return q


def disc(w, top, low):
    return [
        (-w * math.sin(t), (top + low) / 2 + (top - low) / 2 * math.cos(t))
        for t in np.linspace(0, math.pi, 9)
    ]


def round_(half, mid, a=0.84, b=0.42):
    """places for a lump: a ring of eight and a crown of four"""
    q = np.array(smooth(half + [(-a, b) for a, b in half[::-1] if a], True, 20))
    o = np.array([0, mid])
    q = q - o
    t = np.arctan2(-q[:, 0], q[:, 1]) % (2 * math.pi)
    f = lambda u, k: tuple(np.round(o + k * q[np.argmin(abs(t - u))], 3))
    g = math.pi / 4
    return [
        (0, f(0, a)[1]),
        f(g, a),
        f(2 * g, a),
        f(3 * g, a),
        (0, f(4 * g - 0.001, a)[1]),
        (0, f(0, b)[1]),
        f(2 * g, b),
        (0, f(4 * g - 0.001, b)[1]),
    ]


def nearest(P, q):
    return int(np.argmin(np.hypot(*(P - q).T)))


def hug(p, n, a, b, over=False):
    """the line along the outline of nose n from the place nearest to a to the one nearest to b, round the bottom, or over the top"""
    P = PARTS["nose"][n].get().rim
    P = np.vstack([P, P[:1]])
    d = np.r_[0, np.cumsum(np.hypot(*np.diff(P, axis=0).T))]
    L = d[-1]
    M = int(L * 12)
    g = np.linspace(0, L, M, endpoint=False)
    P = np.array([np.interp(g, d, c) for c in P.T]).T
    K = np.exp(-((np.arange(-9, 10) / 4.0) ** 2))
    K /= K.sum()
    P = sum(w * np.roll(P, j, 0) for j, w in zip(range(-9, 10), K))  # soft corners
    t = np.roll(P, -3, 0) - np.roll(P, 3, 0)
    t /= np.linalg.norm(t, axis=1)[:, None]
    Q = P + np.c_[t[:, 1], -t[:, 0]] * (T / 2 - LAP) * (
        1 if (P[:, 0] * np.roll(P[:, 1], -1) - P[:, 1] * np.roll(P[:, 0], -1)).sum() > 0 else -1
    )
    i, j = nearest(P, a), nearest(P, b)
    i, j = (j, i) if over else (i, j)
    j += M * (j < i)
    p.stroke(at(Q[np.arange(i, j + 1) % M]), T * 6.25, SOLID, False)


def at(q):
    return [(50 + 6.25 * x, 50 - 6.25 * y) for x, y in q]


def ink(p):
    p.im = Image.merge(
        "RGBA",
        [Image.new("L", p.im.size, 255)] * 3
        + [p.im.getchannel("A").filter(ImageFilter.GaussianBlur(2.6))],
    )  # a breath softer, so that slanting edges show no steps


def line(n, name, *runs, more=None):
    @noseline(n, name)
    def f(p):
        for r in runs:
            hug(p, n, *r)
        if more:
            more(p)
        ink(p)


def hidden():
    return nose(
        [(-1.6, 0.4, 0), (-2, 0.5, 0.3), (-2.4, 0.4, 0)], 5
    )  # only painted: nothing sticks out of the face


@nose_(0, "Tiny pyramid")
def f():
    return hidden()


line(
    0,
    "Tiny pyramid",
    more=lambda p: p.shape(at([(0, -1.05), (2.5, -3.6), (-2.5, -3.6)]), SOLID, False),
)


@nose_(1, "Little ski slope")
def f():
    return lean(
        form(
            [
                (2.55, 0.65, -1),
                (1.55, 1.05, 0.65),
                (0, 1.45, 1.55),
                (-1.45, 2, 2.7),
                (-2.45, 2.1, 3.1),
                (-3.35, 1.55, 2),
                (-3.7, 0.75, 0.5),
                (-3.8, 0.4, -2),
            ],
            2,
        ),
        [(0, 1), (0, -0.6), (-0.9, -1), (0, -2), (-1.2, -2.2), (0, -2.6), (-0.8, -3), (0, -3.4)],
    )


line(1, "Little ski slope", ((-1, 1.9), (1, -3.7)))


@nose_(2, "Two little dots")
def f():
    return hidden()


line(
    2,
    "Two little dots",
    more=lambda p: [p.oval(50 + 8.4 * s, 65.5, 5.8, 6.9, SOLID, 0.2 * s) for s in (-1, 1)],
)


@nose_(3, "Little acorn")
def f():
    return lean(
        form(
            [
                (3.4, 0.5, -1),
                (2.6, 1.15, 0.5),
                (1, 2.4, 1.5),
                (-0.3, 3.2, 2.5),
                (-1, 3.3, 3),
                (-1.8, 2.95, 3.5),
                (-2.6, 2.25, 3.7),
                (-3.4, 1.5, 3),
                (-4, 0.95, 1.8),
                (-4.35, 0.5, 0.7),
                (-4.48, 0.2, 0.3),
                (-4.5, 0.15, -2),
            ],
            2.1,
        ),
        [
            (0, 1.7),
            (0, 0.2),
            (-1.7, -0.5),
            (0, -1.3),
            (0, -2.2),
            (-1.5, -2),
            (0, -3),
            (-0.8, -3.2),
            (0, -3.8),
        ],
    )


line(3, "Little acorn", ((-3.2, -1.2), (3.2, -1.2)))

H4 = [
    (0, 0.45),
    (-1.25, 0.15),
    (-2.25, -0.75),
    (-2.8, -2),
    (-2.95, -2.9),
    (-2.6, -3.35),
    (-1.4, -3.45),
    (0, -3.45),
]


@nose_(4, "Little hill")
def f():
    return lean(
        blob(H4, 2.9, -2.4, 2.4),
        [(0, -0.4), (0, -1.5), (0, -2.75), (-1.4, -0.9), (-2.35, -2.2), (-1.3, -2.05), (-1.5, -3)],
        6,
        (0, 3, 7),
    )


line(4, "Little hill", ((-2.95, -2.9), (2.95, -2.9), True))

H5 = [(0, 0.95), (-2, 0.8), (-3.4, 0.05), (-3.95, -1.4), (-3.5, -2.95), (-2.1, -3.75), (0, -3.95)]


@nose_(5, "Big potato")
def f():
    return lean(blob(H5, 4, -1.6), round_(H5, -1.6))


line(5, "Big potato", ((-2.9, 0.45), (2.9, 0.45)))


@nose_(6, "Carved bulb")
def f():
    return lean(
        form(
            [
                (6.4, 0.9, -1),
                (5, 1.2, 0.8),
                (2.5, 1.3, 2.2),
                (-0.4, 1.4, 3.6),
                (-1.4, 1.9, 4.2),
                (-2.4, 2.9, 4.6),
                (-3, 2.9, 4.1),
                (-3.9, 1.6, 2.3),
                (-4.5, 0.4, 0.4),
                (-4.6, 0.3, -2),
            ],
            2.2,
        ),
        [(0, 4), (0, -0.4), (0, -2), (-1.9, -2.4), (0, -2.7), (-1.5, -3), (0, -3.6)],
        8,
        (0, 5, 9),
    )


line(6, "Carved bulb", ((-1.2, 4.4), (2.9, -2.2)))

H7 = [
    (0, 0.95),
    (-1.5, 0.75),
    (-2.9, 0.75),
    (-4, 0.2),
    (-4.45, -0.95),
    (-4.05, -2.2),
    (-3.05, -2.75),
    (-2.15, -2.7),
    (-1.75, -3.4),
    (-0.9, -4.05),
    (0, -4.2),
]


@nose_(7, "Three buns")
def f():
    return lean(
        blob(H7, lambda x: 2.2 + 1.9 * math.exp(-abs(x / 1.7) ** 2.5), -1.5, 2.3),
        [(0, 0.35), (0, -0.9), (0, -2.4), (0, -3.6), (-1.5, -0.4), (-1.5, -2.5), (-3.2, -0.9)],
        8,
        (0, 5, 9),
        bend=3,
    )


line(7, "Three buns", ((-3.95, 0.3), (3.95, 0.3)))


@nose_(8, "Slow drop")
def f():
    return lean(
        form(
            [
                (4.75, 1, -1),
                (3.75, 1.6, 1),
                (1.7, 2.1, 2.25),
                (-0.47, 2.65, 3.6),
                (-2.2, 2.9, 4.25),
                (-3.45, 2.5, 3.5),
                (-4.3, 1.6, 1.8),
                (-4.7, 0.65, 0.45),
                (-4.75, 0.45, -2),
            ],
            2,
        ),
        [(0, 2.6), (0, 0), (-1.5, -0.6), (0, -1.9), (-1.8, -2.5), (0, -2.8), (-1.1, -3.6), (0, -4)],
    )


line(8, "Slow drop", ((-1.75, 3), (1.75, 3)))


@nose_(9, "Ship anchor")
def f():
    return lean(
        form(
            [
                (6.4, 1.1, -1, 1.1, 0),
                (5, 1.35, 0.8, 1.35, 0),
                (2, 1.4, 2.6, 1.4, 0),
                (-0.7, 1.5, 4, 1.5, 0.1),
                (-1.5, 2.4, 4.4, 1.5, 0.8),
                (-2.2, 4, 4.6, 1.6, 1.4),
                (-2.9, 4, 4.2, 1.6, 1.3),
                (-3.8, 1.9, 2.4, 1.2, 0.5),
                (-4.5, 0.5, 0.4, 0.5, 0),
                (-4.6, 0.4, -2, 0.4, 0),
            ],
            2.2,
        ),
        [(0, 4), (0, -0.5), (0, -1.9), (-1.3, -2.2), (-3.2, -2.5), (0, -2.8), (0, -3.6)],
        8,
        (0, 4, 9),
    )


line(9, "Ship anchor", ((-1.3, 4.4), (1.3, 4.4)))

H10 = disc(2.75, 0.1, -3.9)


@nose_(10, "Resting egg")
def f():
    return lean(blob(H10, 3.3, -1.9), round_(H10, -1.9))


line(10, "Resting egg", ((-2.75, -1.9), (2.75, -1.9)))


@nose_(11, "Marble statue")
def f():
    return lean(
        form(
            [
                (6.4, 1, -1),
                (5, 1.5, 0.8),
                (2, 1.6, 2.7),
                (-0.6, 1.8, 4.7),
                (-1.3, 2.25, 5.35),
                (-1.65, 2.5, 5.5),
                (-2, 2.75, 5.05),
                (-2.3, 2.9, 4),
                (-3.2, 3, 1.1),
                (-3.4, 3, 0.4),
                (-3.45, 2.95, -2),
            ],
            2.6,
        ),
        [(0, 4), (0, -0.7), (0, -1.4), (0, -2.05), (-1.75, -1.75), (0, -2.95)],
        6,
        (0, 3, 7),
        [(-0.45, -3), (-2, -3), (-0.55, -2.12)],
    )


line(
    11,
    "Marble statue",
    ((-1.5, 4.1), (-3, -2.8)),
    ((3, -2.8), (1.5, 4.1)),
    more=lambda p: p.shape(
        at([(-2.8, -3.15), (2.8, -3.15), (1.5, 0), (1.2, 3), (-1.2, 3), (-1.5, 0)]), SOLID, False
    ),
)


@nose_(12, "Long finger")
def f():
    return lean(
        form(
            [
                (6.7, 1.5, -1),
                (5.3, 2.3, 0.9),
                (2.6, 2.5, 3.1),
                (-0.4, 2.6, 5.3),
                (-1.9, 2.65, 6.2),
                (-2.9, 2.5, 6),
                (-3.6, 2, 4),
                (-4.1, 1.3, 1.4),
                (-4.2, 0.8, -2),
            ],
            2.5,
        ),
        [(0, 3.6), (-1.6, 1.2), (0, 0), (-1.6, -1.6), (0, -2.2), (-1.4, -3), (0, -3.5)],
    )


line(12, "Long finger", ((-2.4, 4), (2.65, -1.6)))


@nose_(13, "Weathervane")
def f():
    return lean(
        form(
            [
                (2.8, 0.3, -1),
                (2.6, 0.5, 0.4),
                (1, 1.15, 1.7),
                (-0.9, 1.95, 3.1),
                (-2.3, 2.55, 3.9),
                (-3, 2.6, 3.5),
                (-3.5, 2, 1.6),
                (-3.6, 1.5, 0.3),
                (-3.6, 1.2, -2),
            ],
            2.2,
        ),
        [(0, 1), (0, -1.6), (0, -2.5), (-1.6, -2.2), (-1.4, -2.9), (0, -3.1)],
    )


line(13, "Weathervane", ((-0.6, 2.2), (2.2, -3.4)))

H14 = disc(2.5, 1, -4)


@nose_(14, "Clown ball")
def f():
    return lean(blob(H14, 4, -1.5), round_(H14, -1.5))


line(14, "Clown ball", ((-1.7, 0.4), (1.7, 0.4)))


@nose_(15, "Shield tip")
def f():
    return lean(
        form(
            [
                (6.4, 0.8, -1),
                (5, 1.35, 1),
                (2.6, 2, 2.8),
                (0.4, 2.8, 4.7),
                (-1.1, 3.15, 5.7),
                (-2.3, 2.8, 5.6),
                (-3.5, 1.8, 4.2),
                (-4.4, 0.8, 2),
                (-4.9, 0.3, 0.4),
                (-5, 0.2, -2),
            ],
            2.1,
        ),
        [(0, 3.6), (-1.4, 1.2), (0, 0), (-2, -1), (0, -1.7), (-1.5, -2.5), (0, -2.9), (0, -4)],
    )


line(15, "Shield tip", ((-2.7, 0.4), (2.7, 0.4)))


@nose_(16, "Grand portrait")
def f():
    return lean(
        form(
            [
                (4.7, 1, -1, 1, 0),
                (3.9, 1.55, 0.8, 1.55, 0),
                (1.8, 1.85, 2.6, 1.85, 0),
                (-0.3, 2.1, 4, 1.95, 0.3),
                (-0.85, 2.7, 4.4, 2, 1.3),
                (-1.3, 3.65, 4.7, 2, 1.9),
                (-2.1, 4.05, 5, 2, 2.3),
                (-2.9, 3.85, 4.9, 2, 2.1),
                (-3.4, 3.1, 4.6, 1.9, 1.5),
                (-3.7, 1.9, 4, 1.8, 0.6),
                (-4.3, 1.45, 2.2, 1.4, 0),
                (-4.7, 0.4, 0.4, 0.4, 0),
                (-4.75, 0.3, -2, 0.3, 0),
            ],
            2.2,
            2.5,
        ),
        [(0, 2.2), (0, -1.2), (-1.5, -1.4), (-3, -1.9), (0, -2.7), (-1.3, -3.1), (0, -3.9)],
        8,
        (0, 3, 9),
        bend=3.5,
    )


line(16, "Grand portrait", ((-1.6, 3.3), (1.6, 3.3)))


def bowed(skin, a, top=0.0, low=-4.9):
    """the skin with a lower end that rises by a towards both sides, growing from the height top to low"""
    m, e = skin
    w = e[:, 0].min()
    e = np.vstack([e, [(x, *e[-1, 1:]) for x in np.linspace(e[-1, 0], 0, 13)[1:]]])
    f = lambda x, y: y + a * (x / w) ** 2 * np.clip((top - y) / (top - low), 0, 1) ** 2
    v = m.v.copy()
    v[:, 1] = f(*v[:, :2].T)
    e = e.copy()
    e[:, 1] = f(*e[:, :2].T)
    return Mesh(v, m.i), e


@nose_(17, "Slim slide")
def f():
    return lean(
        bowed(
            form(
                [
                    (6.6, 0.8, -1),
                    (5.4, 1.15, 0.9),
                    (2.6, 1.75, 2.7),
                    (-0.4, 2.6, 4.5),
                    (-2.6, 3.25, 5.6),
                    (-3.8, 3.5, 5.3),
                    (-4.6, 3.4, 3.6),
                    (-4.95, 3.15, 1.0),
                    (-5, 2.95, -2),
                ],
                2.8,
            ),
            0.6,
        ),
        [
            (0, 3.6),
            (0, -0.6),
            (-1.6, -0.5),
            (0, -2.6),
            (-2.7, -3.6),
            (0, -3.8),
            (-1.5, -3),
            (0, -4.7),
        ],
    )


line(17, "Slim slide", ((-2.4, 0.2), (2.4, 0.2)))
