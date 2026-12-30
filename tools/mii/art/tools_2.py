# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.
"""What the hairstyles of sets 2a and 2b share. Edges are given in front-view units where possible: x to the right (-25..25), height on the usual scale."""

from registry import *

D = math.degrees


def mir(l):
    """left half, from the outside to the middle, made whole"""
    return list(l) + [(-q[0], *q[1:]) for q in reversed(l) if abs(q[0]) > 1e-6]


def groove(m, ks, k=0.85):
    """turns the normals of these points downwards, so that a groove stays dark"""
    for q in ks:
        n = m.n[q] * (1 - k) + np.array([0, -1.0, 0]) * k
        m.n[q] = n / max(np.linalg.norm(n), 1e-6)
    return m


def ramp(x, a, b):
    return float(np.clip((x - a) / (b - a), 0, 1))


def bell(x, w):
    return math.exp(-((x / w) ** 2))


class Cut(Hair):
    """The kit's cap with front points as (x, height), extra thickness fn(d,h), and hug: how closely hair below the eyes follows the head"""

    def __init__(s, side, front, thick=4, fn=None, floor=0.5, hug=0.0, **k):
        s.hug, s.fn, s.floor, s.post = hug, fn, floor, None
        super().__init__([(-180, 0), (180, 0)], thick, **k)
        e = [
            [a, h]
            for a, h in list(side)
            + [(s.dirx(x, h), h) for x, h in front]
            + [(-a, h) for a, h in reversed(side)]
        ]
        m = min(range(len(e)), key=lambda k: abs(e[k][0]))
        for k in range(1, m + 1):
            e[k][0] = max(e[k][0], e[k - 1][0] + 0.25)  # no step backwards, seen from both ears
        for k in range(len(e) - 2, m - 1, -1):
            e[k][0] = min(e[k][0], e[k + 1][0] - 0.25)
        s.e = np.array(e, float)
        s.e[-1][0] = 180

    def dirx(s, x, h):
        """the direction in which the hair's surface, seen from the front, is at x"""
        if abs(x) < 1e-6:
            return 0.0
        a, b = 0.0, 89.0
        for _ in range(14):
            m = (a + b) / 2
            if abs(s.at(math.copysign(m, x), h)[0]) < abs(x):
                a = m
            else:
                b = m
        return math.copysign((a + b) / 2, x)

    def thickness(s, d, h):
        d = (d + 180) % 360 - 180 if abs(d) > 180 else d
        return max(Hair.thickness(s, d, h) + (s.fn(d, h) if s.fn else 0), s.floor)

    def at(s, d, h, more=0.0):
        if h >= 99.9:
            return np.array([0, 50 + s.thickness(d, 100) + more, 0])
        t = s.thickness(d, h) + more
        u = rad(d)
        p = SKULL.point(u, Y(max(h, 50)), t if h >= 50 else 0)
        if h < 50 and s.hug:
            p = p * (1 - s.hug) + s.hug * SKULL.point(u, Y(max(h, 6)), 0)
        if h < 50:
            o = np.array([p[0], 0, p[2]])
            t *= 1 + s.hug * 0.8 * ramp(34 - h, 0, 14) * ramp(abs(d), 110, 150)
            o = o + o / np.linalg.norm(o) * t
            p = np.array([o[0], Y(h), o[2]])  # the nape slants: there it takes more to be as thick
        return p

    def on(s, d, h, more=0.0):
        """like at, for a real direction (a skin whose columns lean has directions of its own)"""
        k = int(d > 0)
        return s.at(
            (
                math.copysign(s.nominal(k, abs(d), h), d)
                if getattr(s, "w", None) and h < s.w[k][0][0] and abs(d) < 180
                else d
            ),
            h,
            more,
        )

    def wedge(s, d, h, w, tall, out, back=0.0, up=0.0, tip=2.0, sink=1.2, both=True):
        """a broad tuft that grows out of the hair without a seam and ends blunt, with a side of tip. d, h: its middle, w and tall: its base; the tip lies so far outside, to the back and up from there. both: on both sides of the head"""
        for x in ((-1, 1) if both else (1,)):
            e = x * d
            R = 24 * math.sin(min(arc(h) / 24, math.pi / 2)) if h > 50 else 24.0
            q = lambda a, b: s.on(
                e + D(a / max(R, 7)),
                min(unarc(max(arc(h) - b, 0.5)), 99.4),
                -sink * (2.2 if b > 0 else 1.4),
            )
            u = rad(e)
            o = SKULL.out(u, Y(np.clip(h, 45, 98)))
            t = np.array([math.cos(u), 0, -math.sin(u)])
            c = s.on(e, min(h, 99.4)) + o * out + t * back * x + np.array([0, up, 0])
            v = [
                q(0, tall / 2),
                q(-w / 2, 0),
                q(0, -tall / 2),
                q(w / 2, 0),
                c - t * tip / 2,
                c + t * tip / 2,
            ]
            m = Mesh(v, [(0, 1, 4), (0, 4, 5), (0, 5, 3), (1, 2, 4), (2, 5, 4), (2, 3, 5)])
            n = m.n + o * [[0.9], [0.9], [0.5], [0.9], [0.2], [0.2]]
            m.n = n / np.linalg.norm(n, axis=1, keepdims=True)
            s.add(m, "wedge")
        return s


class Bare(Cut):
    """no cap: only the parts that are added (or nothing at all)"""

    def __init__(s, **k):
        super().__init__([(-180, 40)], [(0, 80)], **k)

    def mesh(s, limit=250):
        m = merge(s.parts) if s.parts else Mesh([(0, 30, 0), (1, 30, 0), (0, 31, 0)], [(0, 1, 2)])
        s.done = m
        return m

    def under_hat(s):
        return s


Q = 24 * math.pi / 2


def arc(h):
    return (
        24 * math.acos(np.clip((h - 50) / 50, -1, 1)) if h > 50 else Q + (50 - h) * 0.48
    )  # the way from the crown down to this height


def unarc(q):
    return 50 + 50 * math.cos(q / 24) if q < Q else 50 - (q - Q) / 0.48


def solve(q):
    """direction and height of the skull's surface in the direction q from the middle of the head"""
    c = np.array([0, 26.0, 0])
    q = np.array(q, float) / np.linalg.norm(q)
    a, b = 1.0, 40.0
    for _ in range(22):
        m = (a + b) / 2
        p = c + q * m
        ok = 2.2 < p[1] < 49.98
        if ok:
            W, F, B = SKULL.section(p[1])
            ok = (abs(p[0]) / W) ** 2.25 + (abs(p[2]) / (F if p[2] > 0 else B)) ** 2.25 < 1
        if ok:
            a = m
        else:
            b = m
    p = c + q * a
    W, F, B = SKULL.section(p[1])
    return (
        D(
            math.atan2(
                math.copysign(min(abs(p[0]) / W, 1) ** 1.125, p[0]),
                math.copysign(min(abs(p[2]) / (F if p[2] > 0 else B), 1) ** 1.125, p[2]),
            )
        ),
        (p[1] - 2) / 0.48,
    )


SK = [SKULL.section(Y(50))]
HAT = (
    lambda d, h: 1.2 * bell(abs(d) - 122, 32) * bell(h - 46, 20)
)  # short hair under a hat stays thick enough behind the ears


def sunk(p):
    """how deep this place lies in the head (below 0: outside)"""
    x, y, z = p
    if not 5 < y < 44:
        return -9.0
    W, F, B = SKULL.section(y)
    m = SKULL.fwd * max(1 - (y - 2) / 0.48 / 52, 0)
    return 24 * (
        1
        - ((abs(x) / W) ** 2.25 + (abs(z - m) / (F - m if z > m else B + m)) ** 2.25) ** (1 / 2.25)
    )


DEEP = lambda h: 0.5 + 2.0 * float(
    np.clip((h - 34) / 14, 0, 1)
)  # so far the rim goes into the skin: heads have flat faces there


class Fall(Cut):
    """Hair as one closed skin: rings from the crown down, whose columns end in the fringe, in the front border of the side hair, or in the hem.
    front: (x, height) of the fringe as seen from the front, left to right; its two ends are where the side hair's front border begins.
    side: (height, direction, or if below 0 the distance x from the middle in the front view) down that border to its tip; hem: (direction, height) from there to the back (180). right: the same two for the right side. All directions are real ones.
    deg: the front is given in directions instead of x. closed: short hair, nobody sees its inside.
    All other hair is a solid body: from the front borders a dark wall runs behind the jaw to the points wall=(+-x, z) and down to the height hb, and a bottom closes it.
    Few points (most) make good hair: the program that makes everything small has nothing to spoil then.
    body: rows of (height, half width, front, back, middle) for hair below the eyes, without its thickness. crown: where all columns meet (x, z). groove: (direction, depth, width) of a parting that runs to the crown.
    """

    RINGS = (97.5, 91, 81, 68.5, 55)

    def __init__(
        s,
        front,
        side,
        hem,
        body=None,
        thick=3,
        right=None,
        crown=(0, 0),
        groove=None,
        fn=None,
        post=None,
        floor=0.5,
        low=(41, 28, 15, 0, -15, -30),
        most=150,
        n=(11, 20),
        puffs=(),
        rings=None,
        drop=2.4,
        wall=(9.5, -10),
        hb=None,
        deg=False,
        closed=False,
    ):
        Hair.__init__(s, [(-180, 0), (180, 0)], thick, puffs=puffs)
        s.fn, s.post, s.floor, s.crown, s.groove, s.most, s.n, s.drop = (
            fn,
            post,
            floor,
            crown,
            groove,
            most,
            n,
            drop,
        )
        s.rings = list(rings or s.RINGS) + list(low)
        s.wall, s.hb, s.closed = wall, hb, closed
        dx = (lambda x, h: x) if deg else s.dirx
        s.body = np.array(
            [(50, *SK[0], 0.2)]
            + list(
                body
                or [
                    (h, *SKULL.section(Y(h)), 5 * (52 - h) / 52)
                    for h in (45, 40, 34, 28, 22, 16, 11, 6)
                ]
            ),
            float,
        )[::-1]
        s.w = [None, None]
        P = [abs(dx(*front[0])), abs(dx(*front[-1]))]
        sides = [(side, hem), right or (side, hem)]
        sides = [([(h, s.dirx(-a, h) if a < 0 else a) for h, a in x], y) for x, y in sides]
        s.w = [np.array(([(front[k][1], P[k])] + list(sides[-k][0])), float) for k in (0, -1)]
        s.P = P
        s.tip = [s.w[k][-1][0] for k in (0, 1)]
        s.F = [[dx(x, h), h] for x, h in front]
        m = min(range(len(s.F)), key=lambda k: abs(s.F[k][0]))
        for k in range(1, m + 1):
            s.F[k][0] = max(s.F[k][0], s.F[k - 1][0] + 0.2)
        for k in range(len(s.F) - 2, m - 1, -1):
            s.F[k][0] = min(s.F[k][0], s.F[k + 1][0] - 0.2)
        s.H = [[(s.nominal(k, a, h), h) for a, h in sides[k][1]] for k in (0, 1)]

    def T(s, k, h):
        w = s.w[k]
        return float(pchip(w[::-1, 0], w[::-1, 1], h)) if len(w) > 1 else w[0][1]

    def nominal(s, k, a, h):
        T, P = s.T(k, h), s.P[k]
        return a * P / T if a <= T else 180 - (180 - a) * (180 - P) / (180 - T)

    def leant(s, d, h):
        k = int(d > 0)
        w = s.w[k]
        if w is None or h >= w[0][0]:
            return d
        T, P, a = s.T(k, h), s.P[k], abs(d)
        return math.copysign(a * T / P if a <= P else 180 - (180 - a) * (180 - T) / (180 - P), d)

    def at(s, d, h, more=0.0):
        if h >= 99.9:
            p = np.array([0, 50 + s.thickness(d, 100) + more, 0])
        else:
            t = s.thickness(d, h) + more
            u = rad(s.leant(d, h))
            if h >= 50:
                p = SKULL.point(u, Y(h), t)
            else:
                W, F, B, Z = [float(pchip(s.body[:, 0], s.body[:, q], h)) for q in (1, 2, 3, 4)]
                e = 2 / 2.25
                su, cu = math.sin(u), math.cos(u)
                a, c = abs(su) ** e, abs(cu) ** e
                f = F - Z if cu > 0 else B + Z
                q = np.array([math.copysign(a**1.25 / W, su), 0, math.copysign(c**1.25 / f, cu)])
                p = (
                    np.array([math.copysign(a * W, su), Y(h), Z + math.copysign(c * f, cu)])
                    + q / np.linalg.norm(q) * t
                )
        return p if s.post is None else s.post(p, d, h)

    def ring(s, d, h):
        """a point of the net above the edge: the columns lean towards the crown"""
        cx, cz = s.crown
        g = s.groove
        m = 0
        a = math.acos(np.clip((h - 50) / 50, 0, 1)) / (math.pi / 2)
        if g:
            m = (
                -g[1]
                * bell(d - g[0], g[2])
                * np.clip((h - 50) / 30, 0, 1)
                * np.clip((100 - h) / 20, 0, 1)
            )
        if (cx or cz) and h > 52:
            q = SKULL.point(rad(d), Y(min(h, 99.9)))
            w = (1 - a) ** 1.3
            q = q + [cx * w, 0, cz * w]
            d, h = solve(q - [0, 26, 0])
            h = min(h, 99.88)
        return s.at(d, h, m)

    def edge(s, d, h):
        g = s.groove
        return s.at(d, h, -g[1] * bell(d - g[0], g[2]) if g and h > 50 else 0)

    def net(s, ns, nf):
        A = lambda h: (
            24 * math.acos(np.clip((h - 50) / 50, 0, 1))
            if h > 50
            else 24 * math.pi / 2 + (50 - h) * 0.48
        )
        V = [s.ring(0, 99.95)]
        I = []
        put = lambda p: (V.append(p), len(V) - 1)[1]
        P = s.P
        g = s.groove
        sub = lambda x, y, n: [x + (y - x) * k / n for k in range(n)]
        K = [-P[0], P[1]]
        st = (P[0] + P[1]) / nf
        if g:
            K = sorted(
                K
                + [
                    d
                    for d in (g[0] - g[2] * 1.6, g[0], g[0] + g[2] * 1.6)
                    if 5 - P[0] < d < P[1] - 5
                ]
            )
        M = [d for x, y in zip(K, K[1:]) for d in sub(x, y, max(1, round((y - x) / st)))][1:]
        L = sub(-180, -P[0], ns)
        R = sub(P[1], 180, ns)[1:]
        cols = L + [-P[0]] + M + [P[1]] + R
        a, b = ns, ns + 1 + len(M)
        n = len(cols)
        hem = [[(-d, h) for d, h in reversed(s.H[0])], [(d, h) for d, h in s.H[1]]]
        EL = hem[0] + [(-P[0], s.tip[0])]
        ER = [(P[1], s.tip[1])] + hem[1]
        F = s.F
        Q = [A(h) for h in s.rings]
        val = lambda E, x: A(float(np.interp(x, [d for d, _ in E], [h for _, h in E])))
        T = [None, None]
        C = cols + [180.0]
        hs = [list(s.rings) for _ in cols]
        aq = [list(Q) for _ in cols]
        for k, c in enumerate(
            (a, b)
        ):  # one ring point of the column at the front border is the end of the fringe
            t = F[-k][1]
            j = min(range(len(Q)), key=lambda j: abs(Q[j] - A(t)))
            j = j + (Q[j] > A(t) + 4)
            T[k] = j
            hs[c] = [*hs[c][:j], t] + [h for h in hs[c][j + 1 :] if h < t - 4]
            aq[c] = [A(h) for h in hs[c]]

        def many(E, cs):
            """how many ring points each of these columns has, so that all of the edge lies below its last ones"""
            pts = [
                [(x, A(h)) for x, h in E if C[c] < x < C[e]]
                + [(C[c], val(E, C[c])), (C[e], val(E, C[e]))]
                for c, e in zip(cs, cs[1:])
            ]
            q = [aq[c % n] for c in cs]
            m = [max(1, sum(v < val(E, C[c]) - s.drop for v in w)) for c, w in zip(cs, q)]
            if E is F:
                m[0], m[-1] = min(m[0], T[0]), min(m[-1], T[1])
            go = True
            while go:
                go = False
                for i, (c, e) in enumerate(zip(cs, cs[1:])):
                    x, y = q[i][m[i] - 1], q[i + 1][m[i + 1] - 1]
                    if any(
                        v < x + (y - x) * (p - C[c]) / (C[e] - C[c]) + (0.3 if s.closed else 1.2)
                        for p, v in pts[i]
                    ):
                        k = i + (y > x)
                        if m[k] == 1:
                            k = 2 * i + 1 - k
                        if m[k] > 1:
                            m[k] -= 1
                            go = True
            return m

        mL, mR, mF = many(EL, range(a + 1)), many(ER, range(b, n + 1)), many(F, range(a, b + 1))
        mL[0] = min(mL[0], mR[-1])
        size = mL + mF[1:-1] + mR[:-1]
        cid = [
            [
                put(s.edge(d, h) if c in (a, b) and h <= 50 else s.ring(d, h))
                for h in hs[c][: size[c]]
            ]
            for c, d in enumerate(cols)
        ]
        cid.append(cid[0])
        ra, rb = min(mF[:2]), min(mF[-2:])
        fr = [cid[a][:ra]] + cid[a + 1 : b] + [cid[b][:rb]]
        near = lambda x, y: np.linalg.norm((V[x] - V[y]) * [1, 0.6, 1])

        def strip(x, y):
            m = min(len(x), len(y))
            I.append((0, x[0], y[0]))
            for r in range(m - 1):
                p, q, u, v = x[r], x[r + 1], y[r + 1], y[r]
                I.extend(
                    [(p, q, u), (p, u, v)]
                    if near(p, u) + 1e-6 * V[p][0] <= near(q, v)
                    else [(p, q, v), (q, u, v)]
                )
            for r in range(m - 1, len(x) - 1):
                I.append((x[r], x[r + 1], y[-1]))
            for r in range(m - 1, len(y) - 1):
                I.append((x[-1], y[r + 1], y[r]))

        def bad(x, y, z):  # triangles that look inwards or are thin cost more
            p, q, r = V[x], V[y], V[z]
            k = np.cross(q - p, r - p)
            l = np.linalg.norm(k)
            o = (p + q + r) / 3 - [0, 24, 0]
            return (
                40 * (k @ o <= 0)
                - 6 * (k @ o) / max(l * np.linalg.norm(o), 1e-6)
                + 12
                * max(
                    sunk((p + q + r) / 3) + 0.4,
                    sunk((p + q) / 2) + 0.4,
                    sunk((q + r) / 2) + 0.4,
                    sunk((r + p) / 2) + 0.4,
                    0,
                )
            )

        def sew(ids, E, eid):
            """the net between the last ring points and the edge that needs the shortest seams"""
            n, m = len(ids), len(eid)
            best = {(0, 0): (0, None)}
            for i in range(n):
                for j in range(m):
                    if i + j:
                        c = near(ids[i], eid[j])
                        o = []
                        if i:
                            o.append(
                                (
                                    best[i - 1, j][0] + c + bad(ids[i - 1], eid[j], ids[i]),
                                    (i - 1, j),
                                )
                            )
                        if j:
                            o.append(
                                (
                                    best[i, j - 1][0] + c + bad(ids[i], eid[j - 1], eid[j]),
                                    (i, j - 1),
                                )
                            )
                        best[i, j] = min(o)
            q = (n - 1, m - 1)
            while best[q][1]:
                p = best[q][1]
                I.append((ids[p[0]], eid[p[1]], ids[q[0]] if q[1] == p[1] else eid[q[1]]))
                q = p

        for c in range(a):
            strip(cid[c], cid[c + 1])
        for c in range(len(fr) - 1):
            strip(fr[c], fr[c + 1])
        for c in range(b, n):
            strip(cid[c], cid[c + 1])
        eL = [put(s.edge(d, h)) for d, h in EL]
        eR = [put(s.edge(d, h)) for d, h in ER[:-1]] + [eL[0]]
        eF = [cid[a][T[0]]] + [put(s.edge(d, h)) for d, h in F[1:-1]] + [cid[b][T[1]]]
        sew([q[-1] for q in cid[: a + 1]], EL, eL)
        sew(cid[a][ra : T[0]][::-1] + [q[-1] for q in fr] + cid[b][rb : T[1]], F, eF)
        sew([q[-1] for q in cid[b:]], ER, eR)
        m = Mesh(V, I)
        hh = lambda k: (V[k][1] - 2) / 0.48
        un = lambda x: x / max(np.linalg.norm(x), 1e-6)
        w = []
        N = []
        J = []
        o = len(V)
        cl = cid[a][T[0] :] + [eL[-1]]
        cr = cid[b][T[1] :] + [eR[0]]
        k0 = k1 = 0  # the front borders, from the end of the fringe down to the tip
        if not s.closed:
            k0, k1 = [max([k for k, i in enumerate(c) if hh(i) >= 33] or [0]) for c in (cl, cr)]
        bd = (
            [(i, -P[0], hh(i)) for i in (cl[: k0 + 1] if not s.closed else cl)[:0:-1]]
            + [(i, d, h) for i, (d, h) in zip(eF, F)]
            + [(i, P[1], hh(i)) for i in (cr[: k1 + 1] if not s.closed else cr)[1:]]
        )
        if s.closed:
            bd = (
                [(i, d, h) for i, (d, h) in zip(eL[:-1], EL)]
                + bd
                + [(i, d, h) for i, (d, h) in zip(eR[1:-1], ER[1:])]
            )
        q = len(bd)
        for k, (i, d, h) in enumerate(
            bd
        ):  # the rim: from the edge to the skin, a little into the hair
            x, y = (
                (bd[(k + 1) % q][0], bd[k - 1][0])
                if s.closed
                else (bd[min(k + 1, q - 1)][0], bd[max(k - 1, 0)][0])
            )
            r = un(un(V[x] - V[i]) + un(V[i] - V[y]))
            c = un(np.cross(m.n[i], r))
            g = SKULL.point(rad(s.leant(d, h)), Y(np.clip(h, 4, 99.9)), -DEEP(h))
            w.append(g + c * 1.2)
            N.append(un(m.n[i] * 0.8 - c * 0.8))
        for k in range(q if s.closed else q - 1):
            x, y = bd[k][0], bd[(k + 1) % q][0]
            J += [(x, o + k, o + (k + 1) % q), (x, o + (k + 1) % q, y)]
        if (
            not s.closed
        ):  # hanging hair is a solid body: a dark wall behind the jaw and the neck, and a bottom
            wx, wz = s.wall
            low_ = min(s.tip) if s.hb is None else s.hb
            hs_ = np.linspace(40, low_, max(2, round((40 - low_) / 20) + 1))
            CO = []
            for x in (-wx, wx):
                CO.append(list(range(o + len(w), o + len(w) + len(hs_))))
                w += [np.array([x, Y(h), wz]) for h in hs_]
                N += [np.array([0, -0.4, 0.92])] * len(hs_)
            U = V + w
            first = (o, o + q - 1)
            n_ = len(hs_)
            for c, col, f, z in ((cl[k0:], CO[0], first[0], 1), (cr[k1:], CO[1], first[1], -1)):
                c = [f] + c
                i = j = 0
                while i < len(c) - 1 or j < n_ - 1:
                    if (
                        j == n_ - 1
                        or i < len(c) - 1
                        and np.linalg.norm(U[c[i + 1]] - U[col[j]])
                        <= np.linalg.norm(U[c[i]] - U[col[j + 1]])
                    ):
                        J.append((c[i], c[i + 1], col[j])[::z])
                        i += 1
                    else:
                        J.append((c[i], col[j + 1], col[j])[::z])
                        j += 1
            L_, R_ = CO
            for j in range(n_ - 1):
                J += [(L_[j], L_[j + 1], R_[j + 1]), (L_[j], R_[j + 1], R_[j])]
            J += (
                [(L_[-1], y, x) for x, y in zip(eL, eL[1:])]
                + [(R_[-1], y, x) for x, y in zip(eR, eR[1:])]
                + [(L_[-1], eL[0], R_[-1])]
            )
        m.v = np.vstack([m.v, w])
        m.n = np.vstack([m.n, N])
        m.i = np.vstack([m.i, J])
        return m

    def mesh(s, limit=250):
        if s.done is not None:
            return s.done
        rest = sum(len(p.v) for p in s.parts)
        m = None
        for ns, nf in (
            (11, 20),
            (11, 18),
            (10, 18),
            (10, 16),
            (9, 14),
            (9, 12),
            (8, 12),
            (8, 10),
            (7, 10),
            (7, 9),
            (6, 9),
            (6, 8),
            (5, 8),
            (5, 7),
            (4, 7),
            (4, 6),
            (3, 6),
        ):
            if ns > s.n[0] or nf > s.n[1]:
                continue
            m = s.net(ns, nf)
            if len(m.v) + rest <= min(limit, s.most):
                break
        for q in s.parts:
            m = m + q
        s.done = m
        return m

    def under_hat(s):
        h = type(s).__new__(type(s))
        h.__dict__.update(s.__dict__)
        h.done = None
        h.t = {**s.t, "top": min(s.t["top"], 1.2)}
        h.puffs = []
        h.press = True
        h.groove = None
        h.crown = (0, 0)
        h.post = None
        h.fn = HAT if s.closed else None
        h.parts = [p for p in s.parts if p.v[:, 1].max() < Y(80) and p.v[-1][1] < Y(50)]
        h.extras = []
        return h


def crop(
    front, tip=(42, 76), top=3, front_t=2.6, sides=1.9, back=2.6, nape=9, ear=50, fn=None, **k
):
    """short: a slim sideburn, free round the ear, down almost to where the neck begins, getting thin there"""
    h, d = tip
    return Fall(
        front,
        [tip],
        [
            (d + 5, h + 0.7),
            (d + 8.5, ear),
            (d + 15, ear + 4),
            (d + 26, ear),
            (118, 35),
            (129, nape + 15),
            (141, nape + 6.4),
            (157, nape + 0.5),
            (180, nape),
        ],
        None,
        dict(top=top, front=front_t, sides=sides, back=back),
        fn=lambda a, b: (fn(a, b) if fn else 0)
        - 0.5 * np.clip((26 - b) / 14, 0, 1)
        + 1.1 * bell(180 - abs(a), 24) * np.clip((40 - b) / 12, 0, 1)
        + 1.4 * bell(abs(a) - 124, 30) * bell(b - 38, 20),
        **{**dict(low=(44, 34, 22), most=152, closed=True), **k}
    )
