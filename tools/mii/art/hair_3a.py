# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.
"""Hairstyles, set 3a. One closed cap with a shaped edge, and a few thick locks lying on it."""

from tools_3 import *

WX, WF, WB = 25.0, 22.6, 23.4


class Dome(Shell):
    """like Shell, but the crown can lie at a parting beside the middle (pole), with a groove running up from the forehead to it (notch) and a soft dip on top.
    ledge: an upper layer that ends in a step: [(direction, height of its end, how far it swings out there), ...] for one side, span: how high up it begins to swing out
    """

    def __init__(s, pole=0.0, notch=0.0, line=0.0, swing=(), over=None, ledge=None, span=24.0, **k):
        super().__init__(**k)
        s.pole, s.notch, s.line, s.swing, s.over, s.on, s.ledge, s.span, s.lay = (
            pole,
            notch,
            line,
            swing,
            over,
            None,
            ledge,
            span,
            None,
        )

    def shelf(s, d):
        x = abs((d + 180) % 360 - 180)
        a = np.array(s.ledge)
        return float(pchip(a[:, 0], a[:, 1], x)), (
            float(pchip(a[:, 0], a[:, 2], x)) if a[0, 0] < x < a[-1, 0] else 0.0
        )

    def turn(s, d, h):
        x = (d + 180) % 360 - 180
        return (
            x - math.copysign(s.ev(list(s.swing), h) * (1 - step01((abs(x) - 75) / 60)), x)
            if s.swing and h < max(q for q, _ in s.swing) and abs(x) > 36
            else d
        )

    def warp(s, d, h):
        if not s.pole or h <= 60:
            return d, h
        q = min((h - 52) / 48, 1.0)
        r = (1 - q**2.25) ** 0.5
        u = d * D2
        e = 2 / 2.25
        x = r * math.copysign(abs(math.sin(u)) ** e, math.sin(u)) + s.pole / WX * (1 - r) ** 1.2
        z = r * math.copysign(abs(math.cos(u)) ** e, math.cos(u))
        r = min((abs(x) ** 2.25 + abs(z) ** 2.25) ** (1 / 2.25), 1.0)
        return math.atan2(
            math.copysign(abs(x) ** 1.125, x), math.copysign(abs(z) ** 1.125, z)
        ) / D2, 52 + 48 * max(1 - r * r, 0) ** (1 / 2.25)

    def t(s, d, h):
        q = super().t(d, h)
        if s.over and (abs((d + 180) % 360 - 180) > s.over[0] if s.on is None else s.on):
            q += s.over[1] * step01((s.over[2] - h) / 22)
        if s.notch and h > 60:
            for a, w in ((s.line, 17.0), (180.0, 17.0)):
                x = (d - a + 180) % 360 - 180
                q -= (
                    s.notch
                    * math.exp(-((x / w) ** 2))
                    * (step01((h - 72) / 20) if a == 180.0 else 1)
                    * (1 - 0.8 * step01((h - (82 if a != 180.0 else 60)) / 14))
                )
        if s.ledge:
            H, am = s.shelf(d)
            if h >= H if s.lay is None else s.lay:
                q += (
                    am
                    * min(max((H + s.span - h) / s.span, 0), 1.1) ** 1.8
                    * (0.5 - 0.5 * step01((h - 54) / 9) if s.press else 1)
                )
        return max(q, 0.7) if h >= 50 else q

    def at(s, d, h, more=0.0):
        if h >= 99.9:
            d, h2 = s.warp(0, 99.99)
            return SKULL.point(d * D2, Y(min(h2, 99.9)), 0) + [0, s.t(s.line, 99.9) + more, 0]
        if h < 50:
            t = s.t(d, h) + more
            p = SKULL.point(s.turn(d, h) * D2, Y(50))
            o = np.array([p[0], 0, p[2]])
            o *= 1 + t / np.linalg.norm(o)
            return cheek(np.array([o[0], Y(h), o[2]]), h)
        e, g = s.warp(d, h)
        return SKULL.point(e * D2, Y(min(g, 99.9)), s.t(d, h) + more)

    def normal(s, d, h):
        s.on = abs((d + 180) % 360 - 180) > s.over[0] if s.over else None
        s.lay = h >= s.shelf(d)[0] if s.ledge else None
        q = super().normal(d, h)
        s.on = s.lay = None
        return q


class Cap(Hair):
    """n: columns in the front half and in the back half of one side, or a list of directions. rows: rings from crown to edge, or a list of heights for the long columns; with a ledge: (rings above it, [heights below it])"""

    def __init__(s, edge, n=(5, 4), rows=7, **k):
        Hair.__init__(s, [p[:2] for p in edge])
        s.E = [tuple(map(float, p)) + (0.0,) * (3 - len(p)) for p in edge]
        s.sh = Dome(**k)
        s.k = dict(n=n, rows=rows)
        s.locks = []

    def thickness(s, d, h):
        return s.sh.t(d, h)

    def at(s, d, h, more=0.0):
        return s.sh.at(d, h, more)

    def mesh(s, limit=250):
        if s.done is None:
            m = cap_mesh(s.sh, s.E, **s.k)
            for a in s.locks:
                m = m + strand(s.sh, *a)
            for q in s.parts:
                m = m + q
            s.done = m
        return s.done

    def strand(s, path, w, th, shape=((-1, -0.5), (-0.5, 1), (0.5, 1), (1, -0.5)), both=True):
        """a thick lock lying on the hair: path [(direction, height, lift)], half width and thickness at each point; the last point is its tip. shape: its cross section, from the back edge to the edge at the face"""
        for q in ((1, -1) if both else (1,)):
            s.locks.append((path, w, th, shape, q))
        return s

    def wing(s, *a):
        """a lock that grows out of the hair behind it"""
        return s.strand(*a, ((-1, -1.0), (-0.3, 0.6), (0.6, 1), (1, -0.3)))

    def under_hat(s):
        h = Cap.__new__(Cap)
        h.__dict__.update(s.__dict__)
        h.done = None
        h.sh = Dome.__new__(Dome)
        h.sh.__dict__.update(s.sh.__dict__)
        h.sh.press = True
        h.sh.top = min(s.sh.top, 1.2)
        h.sh.notch = 0
        h.locks = [a for a in s.locks if a[0][0][1] < 80]
        h.extras = []
        return h


def cap_mesh(sh, E, n, rows):
    E = tidy(E)
    N = len(E) - 1
    ds = [p[0] for p in E]
    hs = [p[1] for p in E]
    wl = [
        (ds[k], ds[k + 1], hs[k], hs[k + 1], k)
        for k in range(N)
        if ds[k + 1] - ds[k] < 0.6 and abs(hs[k + 1] - hs[k]) > 5
    ]
    q = (
        n
        if isinstance(n, list)
        else [90 * k / n[0] for k in range(n[0] + 1)]
        + [90 + 90 * k / n[1] for k in range(1, n[1] + 1)]
    )
    wide = None if isinstance(n, list) else 50 / n[0]
    near = 1.5 if isinstance(n, list) else 7
    sp = [x for w in wl for x in w[:2]] + (
        [sh.line, sh.line - 13, sh.line + 13] if sh.notch else []
    )
    cols = sorted(
        set(
            sp
            + [
                x
                for x in [-a for a in q] + q
                if abs(x) == 180 or all(abs(x - y) > near for y in sp)
            ]
        )
    )
    C = len(cols)

    def end(d):
        a, b = (
            (d - wide, d + wide)
            if wide
            else (
                max([x for x in cols if x < d] + [-181]) + 1,
                min([x for x in cols if x > d] + [181]) - 1,
            )
        )
        for x, y, ha, hb, _ in wl:
            if abs(d - x) < 1e-6:
                return ha
            if abs(d - y) < 1e-6:
                return hb
            if d < x:
                b = min(b, x - 1e-3)
            else:
                a = max(a, y + 1e-3)
        return max(float(np.interp(x, ds, hs)) for x in [d] + [x for x in ds if a <= x <= b])

    L = [h2q(min(end(d), 97)) for d in cols]
    lo, hi = min(L), max(L)
    v = [sh.at(0, 100)]
    nn = [(0, 1.0, 0)]
    at = [(0, 100)]
    i = []
    ring = []
    up = 0 if not sh.ledge else rows[0]
    low = rows[1] if up else ()
    R = up + 2 + len(low) if up else rows if isinstance(rows, int) else len(rows)

    def put(d, h, o=0):
        v.append(sh.at(d, h, o))
        nn.append(sh.normal(d, h))
        at.append((d, h))
        return len(v) - 1

    for r in range(R):
        row = []
        for c, d in enumerate(cols[:-1]):
            f = (r + 1) / (R + 0.6)
            x = L[c] * f
            if up:
                H, am = sh.shelf(d)
                long = q2h(L[c]) < H - 4
                z = h2q(H - 1.6)
                if r >= up + long and (not long or am < 0.05 and (r == up + 1 or r % 2 == up % 2)):
                    row.append(ring[-1][c])
                    continue  # no points where nothing happens
                x = (
                    L[c] * (r + 1) / (up + 0.6)
                    if not long
                    else (
                        h2q(H) * (r + 1) / (up + 1)
                        if r <= up
                        else (
                            z
                            if r == up + 1
                            else min(
                                h2q(low[r - up - 2]),
                                z + (L[c] - z) * (r - up - 1) / (len(low) + 0.3),
                            )
                        )
                    )
                )
                row.append(put(d, H if r == up and long else min(q2h(x), 99.6)))
                if r == up + 1 and long:
                    m = np.array(nn[-1]) - [0, min(am * 0.32, 0.9), 0]
                    nn[-1] = m / np.linalg.norm(m)
                continue
            if not isinstance(rows, int):
                k = step01((L[c] - lo) / (hi - lo) * 1.6 - 0.3)
                x = x * (1 - k) + k * min(h2q(rows[r]), L[c] * (r + 1) / (R + 0.25))
            row.append(put(d, min(q2h(x), 99.6)))
        ring.append(row + row[:1])
    i += [(0, ring[0][c], ring[0][c + 1]) for c in range(C - 1)]
    cc = {cols.index(w[0]) for w in wl}
    ce = {w[4] for w in wl}
    for a, b in zip(ring, ring[1:]):
        for c in range(C - 1):
            if c not in cc:
                i += (
                    [(a[c], b[c], b[c + 1]), (a[c], b[c + 1], a[c + 1])]
                    if cols[c] < 0
                    else [(a[c], b[c], a[c + 1]), (a[c + 1], b[c], b[c + 1])]
                )
    ei = [put(*p) for p in E[:-1]]
    ei.append(ei[0])
    l = ring[-1]
    m = min(range(C), key=lambda c: abs(cols[c]))
    mid = []
    for q in (1, -1):  # sew the edge on, from the back to the middle on both sides
        a, b = (0, 0) if q > 0 else (C - 1, N)
        g = (
            max(k for k in range(N + 1) if ds[k] <= 1e-6)
            if q > 0
            else min(k for k in range(N + 1) if ds[k] >= -1e-6)
        )
        while a != m or b != g:
            na = q * cols[a + q] if a != m else 1e9
            nb = q * ds[b + q] if b != g else 1e9
            if na < nb:
                t = (l[a], ei[b], l[a + q]) if min(a, a + q) not in cc else None
                a += q
            else:
                t = (l[a], ei[b], ei[b + q]) if min(b, b + q) not in ce else None
                b += q
            if t:
                i.append(t[::q])
        mid.append(ei[g])
    if mid[0] != mid[1]:
        i.append((l[m], *mid))
    for (
        x,
        y,
        ha,
        hb,
        k,
    ) in wl:  # sew both sides of a cut together, down to where the short side ends
        c, H1 = cols.index(x), max(ha, hb)
        A = [w[c] for w in ring] + [ei[k]]
        B = [w[c + 1] for w in ring] + [ei[k + 1]]
        g = A if ha < hb else B
        m = next(q for q, z in enumerate(g) if at[z][1] < H1 - 3)
        del g[m + 1 :]
        a = b = 0
        while a < len(A) - 1 or b < len(B) - 1:
            if b == len(B) - 1 or (a < len(A) - 1 and at[A[a + 1]][1] >= at[B[b + 1]][1]):
                i.append((A[a], A[a + 1], B[b]))
                a += 1
            else:
                i.append((A[a], B[b + 1], B[b]))
                b += 1
        if sh.over:  # the side hair lies on the fringe: its edge is round
            for z in (A if ha < hb else B):
                m = np.array(nn[z])
                m = m + np.cross([0, 1.0, 0], m) * (1 if ha < hb else -1) * 0.3 * sh.over[1]
                nn[z] = m / np.linalg.norm(m)
    P = []  # the way along the rim: the edge, and at a cut up or down the points of the long side
    for k in range(N):
        P.append(ei[k])
        for x, y, ha, hb, kk in wl:
            if kk == k:
                c = cols.index(x if ha < hb else y)
                w = [w[c] for w in ring if at[w[c]][1] < max(ha, hb) - 3]
                P += w[::-1] if ha < hb else w
    w, n, j = lining(P, [(sh.turn(*at[k]), at[k][1]) for k in P], v)
    return Mesh(v + w, [t for t in i if len(set(t)) == 3] + j, np.array(nn + n))


def strand(sh, path, w, th, shape, q):
    P = []
    N = len(path)
    nn = []
    for k, (d, h, o) in enumerate(path):
        d *= q
        p = sh.at(d, h, o)
        P.append((p, sh.normal(d, h) if h < 99 else np.array([0, 1.0, 0])))
    v = []
    i = []
    for k in range(N - 1):
        p, n = P[k]
        t = P[min(k + 1, N - 1)][0] - P[max(k - 1, 0)][0]
        a = np.cross(t, n)
        a *= math.copysign(1 / np.linalg.norm(a), a[2] - 0.5 * a[1])
        n = np.cross(a, t)
        n *= math.copysign(1 / np.linalg.norm(n), n @ P[k][1])
        for x, y in shape:
            v.append(p + a * w[k] * x + n * th[k] * y)
            nn.append(n + a * x * 0.35)
    v.append(P[-1][0])
    nn.append(P[-1][1])
    z = len(v) - 1
    for k in range(N - 2):
        for c in range(4):
            a, b = k * 4 + c, k * 4 + (c + 1) % 4
            i += [(a, a + 4, b + 4), (a, b + 4, b)]
    a = (N - 2) * 4
    i += [(a + c, z, a + (c + 1) % 4) for c in range(4)]
    i.append((0, 1, 2))
    i.append((0, 2, 3))
    m = Mesh(v, i)
    o = np.mean(m.v, 0)
    if (
        np.sum(
            np.einsum(
                "ij,ij->i",
                m.v[m.i[:, 0]] - o,
                np.cross(m.v[m.i[:, 1]] - m.v[m.i[:, 0]], m.v[m.i[:, 2]] - m.v[m.i[:, 0]]),
            )
        )
        < 0
    ):
        m = Mesh(v, m.i[:, ::-1])
    for k, p in enumerate(m.v):  # where it leaves the hair it is shaded like the hair
        c = 0.95 - 0.75 * k / z
        d = (
            math.atan2(
                math.copysign(abs(p[0] / WX) ** 1.125, p[0]),
                math.copysign(abs(p[2] / (WF if p[2] > 0 else WB)) ** 1.125, p[2]),
            )
            / D2
        )
        m.n[k] = (
            m.n[k] * (1 - c) + (sh.normal(d, min((p[1] - 2) / 0.48, 97)) if k < z else nn[k]) * c
        )
        m.n[k] /= np.linalg.norm(m.n[k])
    return m


def around(l, fringe):
    """side and back on the left, the fringe, and the same side mirrored. A cut ends where the fringe ends"""
    a = -l[-1][0] - 0.6
    f = [(min(max(d, -a), a), h) for d, h in fringe]
    m = [(-p[0],) + tuple(p[1:]) for p in reversed(l)]
    if l[-1][0] == l[-2][0]:
        l = l[:-1] + [(-a - 0.6, f[0][1])]
        m = [(a + 0.6, f[-1][1])] + m[1:]
    return l + f + m


FLAT = [(-0.86, 61.6), (-0.4, 62.2), (0, 62.2)]


# ------------------------------------------------------------------ long and straight
def sheet(fringe, end, out, top=61.5, **k):
    l = [(-180, end), (-150, end), (-120, end), (-95, end), (-75, end), (-59, end), (-59, top)]
    return Cap(
        around(l, fringe),
        **{
            **dict(
                n=(4, 3),
                rows=[97, 90, 79, 65, 43, 20, -8],
                swing=[(60, 0), (24, 4), (-50, 4)],
                top=3.8,
                front=[(80, 3), (60, 2.6), (30, 1.6), (end, out)],
                side=[(80, 3.4), (60, 2.6), (40, 2), (0, 2 + out * 0.4), (end, 1.6 + out)],
                back=[(80, 4), (40, 3), (end, 2 + out * 0.5)],
            ),
            **k,
        }
    )


@hair(4, "Long Silk Fringe")
def f():
    return sheet(
        front(*two(FLAT)),
        -19,
        6.0,
        swing=[(60, 0), (24, 6), (-19, 14)],
        front=[(80, 3), (60, 2.8), (40, 2.6), (20, 4), (-19, 6.5)],
    )


@hair(93, "Long Silk Swoop")
def f():
    return sheet(
        front(
            (-0.86, 57),
            (-0.6, 59),
            (-0.3, 64),
            (0, 72),
            (0.22, 81),
            (0.36, 89),
            (0.5, 81),
            (0.68, 70),
            (0.84, 61),
        ),
        -28,
        3.5,
        top=57,
        pole=7,
        line=34,
        notch=2.2,
        vol=[(-10, 80, 30, 14, 1.2)],
    )


# ------------------------------------------------------------------ layered, drawn in to the neck
DROP = dict(
    n=(5, 4),
    rows=7,
    top=4.8,
    front=[(80, 3.6), (60, 3.4), (40, 2.4), (20, 0), (0, -3)],
    side=[(80, 5), (60, 5.2), (45, 4.4), (30, 2.6), (12, -1), (-20, -3)],
    back=[(80, 5), (60, 5), (45, 4.4), (30, 2), (12, -2.6), (-10, -5), (-24, -5)],
)


@hair(17, "Ragged Swing")
def f():
    l = [
        (-180, -15),
        (-158, 1),
        (-136, -13),
        (-115, 3),
        (-99, -5),
        (-89, 16),
        (-77, 38),
        (-70, 33),
        (-52.1, 34),
        (-51.6, 60),
    ]
    return Cap(
        around(l, front(*two([(-0.8, 59.5), (-0.67, 61), (-0.47, 69), (-0.25, 78), (0, 88)]))),
        **{
            **DROP,
            "notch": 1.6,
            "vol": [(-32, 74, 22, 16, 1.6), (32, 74, 22, 16, 1.6)],
            "n": [0, 24, 64, 80, 97, 137, 180],
            "rows": (3, [26]),
            "span": 20.0,
            "ledge": [(24, 66, 0), (48, 60, 2.0), (64, 55, 2.8), (80, 57.5, 1.4), (98, 66, 0)],
            "swing": [(52, 0), (36, 4), (18, 2), (0, 0)],
        }
    )


@hair(102, "Ragged Swoop")
def f():
    l = [
        (-180, -15),
        (-158, 1),
        (-136, -13),
        (-115, 3),
        (-99, -4),
        (-86, 14),
        (-76, 26),
        (-66, 20),
        (-57, 40),
    ]
    return Cap(
        around(
            l,
            front(
                (-0.9, 43),
                (-0.76, 48),
                (-0.62, 59),
                (-0.44, 50),
                (-0.2, 62),
                (0.08, 74),
                (0.3, 84),
                (0.4, 88),
                (0.52, 81),
                (0.72, 66),
                (0.88, 52),
            ),
        ),
        pole=7,
        line=33,
        notch=2.2,
        vol=[(0, 78, 30, 16, 1.6)],
        **{**DROP, "n": (4, 4), "rows": 6}
    )


# ------------------------------------------------------------------ long waves
COLS = [0, 30, 78, 91, 110, 145, 180]


def winged(out, h=55, tip=46):
    """an upper layer that swings out beside the eyes and ends in a point"""
    return [
        (38, h + 7, 0),
        (65, h, out * 0.3),
        (78, h - 4, out * 0.55),
        (91, tip, out),
        (103, tip + 5, out * 0.5),
        (123, tip + 12, 0),
    ]


def waves(fringe, ledge, **k):
    l = [(-180, -33), (-145, -31), (-95, -24), (-73, -34), (-65, -21), (-65, 54)]
    return Cap(
        around(l, fringe),
        **{
            **dict(
                n=COLS,
                rows=(3, [20, 2, -16]),
                ledge=ledge,
                top=4.4,
                front=[(80, 3.4), (60, 3), (40, 1.4), (20, 3.4), (2, 0.6), (-16, 3), (-32, 0)],
                side=[
                    (80, 4.2),
                    (60, 4),
                    (46, 3),
                    (34, 4.4),
                    (19, 8),
                    (2, 5),
                    (-16, 8.8),
                    (-33, 3),
                ],
                back=[(80, 4.4), (50, 4.2), (-34, 2.6)],
            ),
            **k,
        }
    )


@hair(27, "Swallow Curtains")
def f():
    return waves(
        front(*two([(-0.9, 55), (-0.74, 61), (-0.52, 72), (-0.32, 83), (-0.15, 87.5), (0, 83.5)])),
        winged(6.5),
        notch=1.6,
        line=0,
    )


@hair(110, "Swallow Fringe")
def f():
    return waves(
        front(*two([(-0.9, 57), (-0.84, 61), (-0.68, 71), (-0.42, 59.5), (-0.2, 73), (0, 60)])),
        winged(5.5, 57),
    )


@hair(8, "Old Rocker")
def f():
    l = [(-180, -23), (-159, -5), (-138, -22), (-114, -5), (-88, -20), (-65, -4), (-65, 52)]
    return Cap(
        around(
            l,
            front(*two([(-0.9, 53), (-0.72, 60), (-0.52, 72), (-0.34, 83), (-0.2, 86.5), (0, 86)])),
        ),
        n=COLS,
        rows=(3, [20]),
        ledge=winged(4.5, 53, 48),
        top=4.4,
        notch=1.4,
        line=0,
        front=[(80, 3.4), (60, 3), (40, 1.6), (10, 1.4), (-10, -1)],
        side=[(80, 4.4), (60, 4.2), (44, 3.4), (20, 3), (0, 1.6), (-20, -1.5)],
        back=[(80, 4.6), (50, 4.4), (25, 3), (0, -1), (-24, -5)],
    )


# ------------------------------------------------------------------ bobs
def triangle(fringe, **k):
    l = [
        (-180, -8),
        (-150, -8),
        (-120, -5),
        (-100, -4),
        (-84, -7),
        (-72, -10),
        (-60, -6),
        (-60, 64),
    ]
    return Cap(
        around(l, fringe),
        **{
            **dict(
                n=(5, 3),
                rows=[97, 90, 79, 65, 43, 26, 10],
                top=4.4,
                front=[(85, 3.4), (58, 3), (42, 2), (14, 1), (-8, -2)],
                side=[(85, 4.4), (62, 5.6), (40, 8.6), (18, 12.5), (8, 10.5), (-10, 1)],
                back=[(80, 5), (40, 5), (14, 4), (-9, -3)],
                over=(60.1, 2.6, 92),
                swing=[(62, 0), (40, 0), (18, 3), (-8, 14)],
            ),
            **k,
        }
    )


@hair(72, "Pyramid Fringe")
def f():
    return triangle(front(*two(FLAT)))


@hair(123, "Pyramid Swoop")
def f():
    return triangle(
        front((-0.86, 48), (-0.66, 50.5), (-0.45, 54.5), (0, 64), (0.4, 71), (0.8, 76)),
        pole=8,
        line=48,
        notch=2,
        vol=[(5, 76, 30, 16, 1.6)],
    )


def flatbob(fringe, end, top=62.5, **k):
    l = [
        (-180, 1),
        (-150, 2),
        (-122, max(end - 9, 5)),
        (-95, end - 1),
        (-76, end),
        (-60, end + 1),
        (-60, top),
    ]
    return Cap(
        around(l, fringe),
        **{
            **dict(
                n=(5, 4),
                rows=[97, 90, 79, 65, 50, 36, 24],
                top=4.6,
                front=[(85, 3.4), (58, 3), (42, 2.4), (20, 0)],
                side=[(85, 4.6), (62, 5.8), (44, 6.4), (32, 5.6), (22, 3.6), (12, 1.6), (2, -6)],
                back=[(80, 5), (46, 5), (30, 2.4), (18, -4), (8, -10), (0, -13)],
                swing=[(60, 0), (40, 2), (20, 9)],
            ),
            **k,
        }
    )


@hair(21, "Tidy Level Bob")
def f():
    l = [
        (-180, 3),
        (-150, 3.5),
        (-122, 5),
        (-95, 8),
        (-74, 11),
        (-66, 22),
        (-60, 40),
        (-54, 52),
        (-46, 59),
        (-35, 62),
    ]
    return Cap(
        l + [(0, 62.8)] + [(-d, h) for d, h in l[::-1]],
        n=(5, 4),
        rows=[97, 90, 79, 65, 48, 33, 18],
        top=4.6,
        front=[(85, 3.6), (58, 3.2), (42, 3), (8, 3)],
        side=[(85, 4.6), (62, 5.8), (44, 7), (28, 8), (16, 7), (6, 4)],
        back=[(80, 5), (46, 5), (28, 4.6), (14, 3), (3, 0)],
        swing=[(60, 0), (30, 6), (8, 10)],
    )


@hair(106, "Tidy Swoop Bob")
def f():
    return flatbob(
        front(
            (-0.86, 49),
            (-0.66, 53),
            (-0.4, 60),
            (-0.05, 69),
            (0.25, 80),
            (0.42, 88),
            (0.56, 80),
            (0.72, 69),
            (0.86, 59),
        ),
        10,
        58,
        pole=8,
        line=37,
        notch=2.2,
        vol=[(-8, 78, 28, 16, 1.6)],
    )


# ------------------------------------------------------------------ hourglass and flips
@hair(3, "Hourglass Wave")
def f():
    l = [(-180, -24), (-150, -24), (-120, -24), (-95, -25), (-78, -23), (-64, -15), (-64, 50)]
    return Cap(
        around(
            l,
            front(*two([(-0.9, 50), (-0.74, 55), (-0.55, 68), (-0.36, 80), (-0.15, 87), (0, 81)])),
        ),
        n=(4, 3),
        rows=[97, 90, 79, 66, 54, 42, 20, -8],
        top=5,
        notch=1.4,
        line=0,
        front=[(80, 4), (60, 3.6), (40, 1), (20, 2.5), (0, 4), (-24, 1)],
        side=[
            (94, 6),
            (80, 8.4),
            (66, 9.4),
            (55, 6.5),
            (41, 2.4),
            (24, 6),
            (4, 10.5),
            (-12, 9.5),
            (-25, 3.5),
        ],
        back=[(80, 5), (50, 4.4), (30, 3.6), (0, 4.6), (-24, 1)],
        vol=[(-50, 68, 24, 14, 2), (50, 68, 24, 14, 2)],
    )


def flip(fringe, **k):
    l = [(-180, 3), (-150, 3), (-120, 2), (-98, 2), (-82, 3), (-66, 6), (-66, 54)]
    return Cap(
        around(l, fringe),
        **{
            **dict(
                n=(5, 3),
                rows=[97, 90, 79, 65, 43, 24, 14, 8],
                swing=[(50, 0), (24, 6), (5, 8)],
                top=4,
                front=[(80, 3.4), (60, 3), (36, 1.8), (24, 2), (14, 5), (8, 4)],
                side=[
                    (80, 3.8),
                    (60, 3.2),
                    (42, 2.6),
                    (24, 2.7),
                    (18, 5.4),
                    (13, 9.4),
                    (8, 11.6),
                    (2, 7.5),
                ],
                back=[(80, 4), (40, 3), (27, 2), (18, 3.4), (9, 6.4), (2, 3.6)],
            ),
            **k,
        }
    )


@hair(0, "Swing and Flip")
def f():
    return flip(
        front(
            (-0.9, 52),
            (-0.7, 56),
            (-0.4, 64),
            (-0.05, 73),
            (0.24, 82),
            (0.4, 89),
            (0.54, 81),
            (0.72, 69),
            (0.88, 58),
        ),
        pole=8,
        line=36,
        notch=2.2,
        vol=[(-5, 80, 34, 14, 1.8)],
    )


@hair(90, "Spikes and Flip")
def f():
    return flip(
        front(*two([(-0.9, 56), (-0.8, 61), (-0.64, 71), (-0.44, 60), (-0.23, 73), (0, 61)]))
    )
