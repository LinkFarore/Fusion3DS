# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.
"""What the hairstyles of set 1 share: a closed skin of hair over the skull (Trim), between an edge around the face and an edge around the neck.
Places in the front view are (x, height): x in units from the middle of the face (25 = side of the skull), height on the kit's scale. A third value marks a sharp corner.
"""

from registry import *
from solid import Hair, Mesh, Head, head_mesh, normals, pchip, Y, ball
from itertools import combinations

H = lambda y: (y - 2) / 0.48
bow = lambda r: max(1 - min(abs(r), 1) ** 2.25, 0) ** (1 / 2.25)


def smooth(pts, k=14):
    """a dense line through the points, round except at the sharp ones. Returns points (x,y in units) and their protection"""
    P = np.array([(p[0], Y(p[1])) for p in pts], float)
    s = [len(p) > 2 or i in (0, len(pts) - 1) for i, p in enumerate(pts)]
    o = []
    w = []
    for i in range(len(P) - 1):
        a, b = P[i], P[i + 1]
        l = np.linalg.norm(b - a)

        def tan(j):
            if s[j]:
                return None
            u, v = P[j] - P[j - 1], P[j + 1] - P[j]
            lu, lv = np.linalg.norm(u), np.linalg.norm(v)
            t = u / lu * lv + v / lv * lu
            return t / max(np.linalg.norm(t), 1e-9)

        ta, tb = tan(i), tan(i + 1)
        ta = ta if ta is not None else ((b - a) / l if tb is None else None)
        tb = tb if tb is not None else None
        if ta is None:
            ta = 2 * (b - a) / l - tb
            ta /= max(np.linalg.norm(ta), 1e-9)
        if tb is None:
            tb = (b - a) / l if s[i] else 2 * (b - a) / l - ta
            tb = tb / max(np.linalg.norm(tb), 1e-9)
        for q in range(k):
            t = q / k
            o.append(
                a * (2 * t**3 - 3 * t * t + 1)
                + l * ta * (t**3 - 2 * t * t + t)
                + b * (3 * t * t - 2 * t**3)
                + l * tb * (t**3 - t * t)
            )
            w.append(q == 0 and s[i])
    o.append(P[-1])
    w.append(True)
    return np.array(o), np.array(w)


DARK = np.array([0, -0.75, 0.66])
MID = np.array([0, 26.0, 0])
BIG = np.array([25, 24, 23.0])
POLE = np.array([0, 0.88, -0.475])
POLE /= np.linalg.norm(POLE)
FWD = np.cross([1.0, 0, 0], POLE)
FWD *= np.sign(FWD[2])
EAST = np.array([1.0, 0, 0])


class Drop(Head):
    """the body that long back hair hangs on. low: (height, half width, how far back) from the bottom up to the ears"""

    def __init__(s, low):
        Head.__init__(s)
        s.low = np.array(list(low) + [(52, 25, 23.4), (60, 25, 23.4)], float).T
        s.rows = [*s.low[0][:-2], 48, 56, *Head.rows[-3:]]

    def section(s, y):
        h = (y - 2) / 0.48
        if h >= 52:
            return Head.section(s, y)
        return float(pchip(s.low[0], s.low[1], h)), 22.6, float(pchip(s.low[0], s.low[2], h))


INNER = np.array(
    [
        (a / 6, b / 6, (6 - a - b) / 6)
        for a in range(7)
        for b in range(7 - a)
        if max(a, b, 6 - a - b) < 6
    ]
)
REF = Head(jaw=(24.8, 23.4, 19.8, 14))


def faces(k):
    m = head_mesh(k)
    return m.v[m.i] - MID


def hit(D, T):
    """how far it is from the middle of the head to the surface T, in the directions D"""
    a, b, c = T[:, 0], T[:, 1], T[:, 2]
    e, f = b - a, c - a
    N = np.cross(e, f)
    d = D @ N.T
    d = np.where(abs(d) < 1e-9, 1e-9, d)
    t = (a * N).sum(1) / d
    P = t[..., None] * D[:, None] - a
    p, q = np.cross(f, N), np.cross(N, e)
    u = (P * p).sum(2) / np.where(abs((e * p).sum(1)) < 1e-9, 1, (e * p).sum(1))
    w = (P * q).sum(2) / np.where(abs((f * q).sum(1)) < 1e-9, 1, (f * q).sum(1))
    return np.where((u > -1e-4) & (w > -1e-4) & (u + w < 1.0002) & (t > 0), t, 0).max(1)


SK = faces(REF)
TALLER = (
    (faces(REF) + MID - [0, 50, 0]) * [1, 1.1, 1] + [0, 50, 0] - MID
)  # on taller heads the nape sits lower in the hair: it has to clear them too


def unit(v):
    v = np.asarray(v, float)
    return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-9)


def on(x, h):
    """the place on the front of the skull that is seen at x, h"""
    y = Y(h)
    W, F, B = REF.section(min(y, 49.9))
    m = 5 * np.clip((52 - h) / 52, 0, 1)
    return np.array([x, y, m + (F - m) * bow(min(abs(x) / W, 1))])


def at(d, h, k=REF):
    return k.point(rad(d), Y(h)) if h < 99.9 else np.array([0, 50.0, 0])


def X(d, h=50):
    """x of a direction at this height"""
    return REF.section(Y(h))[0] * math.copysign(abs(math.sin(rad(d))) ** (2 / 2.25), d)


def thin3(P, w, n):
    I = list(range(len(P)))
    ar = lambda j: (
        1e9
        if w[I[j]]
        else np.linalg.norm(np.cross(P[I[j]] - P[I[j - 1]], P[I[j + 1]] - P[I[j - 1]]))
        + 0.02 * np.linalg.norm(P[I[j + 1]] - P[I[j - 1]]) ** 2
    )
    A = [1e9] + [ar(j) for j in range(1, len(I) - 1)] + [1e9]
    while len(I) > n:
        j = int(np.argmin(A))
        if A[j] >= 1e9:
            break
        del I[j], A[j]
        for q in (j - 1, j):
            if 0 < q < len(I) - 1:
                A[q] = ar(q)
    return I


def net(U, ne, Q):
    """triangles between points in the chart U; the first ne of them are the border (a closed line), the rest lie inside. Q: the points in space, which decide how the triangles are laid"""
    X = lambda a, b, c: (U[b, 0] - U[a, 0]) * (U[c, 1] - U[a, 1]) - (U[c, 0] - U[a, 0]) * (
        U[b, 1] - U[a, 1]
    )
    L = list(range(ne))
    L = (
        L
        if sum(U[a, 0] * U[b, 1] - U[b, 0] * U[a, 1] for a, b in zip(L, L[1:] + L[:1])) > 0
        else L[::-1]
    )
    T = []
    while len(L) > 3:
        for i in range(len(L)):
            a, b, c = L[i - 1], L[i], L[(i + 1) % len(L)]
            if X(a, b, c) > 1e-9 and not any(
                X(a, b, p) >= -1e-9 and X(b, c, p) >= -1e-9 and X(c, a, p) >= -1e-9
                for p in L
                if p not in (a, b, c)
            ):
                break
        else:
            i = max(range(len(L)), key=lambda i: X(L[i - 1], L[i], L[(i + 1) % len(L)]))
            a, b, c = L[i - 1], L[i], L[(i + 1) % len(L)]
        T.append((a, b, c))
        del L[i]
    T.append(tuple(L))
    for p in range(ne, len(U)):
        k = max(
            range(len(T)),
            key=lambda k: min(
                X(T[k][0], T[k][1], p), X(T[k][1], T[k][2], p), X(T[k][2], T[k][0], p)
            ),
        )
        a, b, c = T[k]
        T[k] = (a, b, p)
        T += [(b, c, p), (c, a, p)]
    for R in (U, Q):  # first even in the chart, then even in space
        seen = {}

        def ang(c, a, b):
            if (c, a, b) not in seen:
                u, v = R[a] - R[c], R[b] - R[c]
                seen[c, a, b] = math.acos(
                    max(
                        -1,
                        min(1, float(u @ v) / max(math.sqrt(float(u @ u) * float(v @ v)), 1e-12)),
                    )
                )
            return seen[c, a, b]

        for _ in range(80):
            E = {}
            used = set()
            n = 0
            for k, t in enumerate(T):
                for j in range(3):
                    E[t[j], t[(j + 1) % 3]] = (k, t[(j + 2) % 3])
            for (a, b), (k, c) in E.items():
                if a > b or (b, a) not in E:
                    continue
                l, d = E[b, a]
                if k in used or l in used:
                    continue
                if (
                    X(c, d, b) > 1e-7
                    and X(d, c, a) > 1e-7
                    and ang(c, a, b) + ang(d, b, a) > math.pi + 1e-6
                ):
                    T[k] = (c, d, b)
                    T[l] = (d, c, a)
                    used |= {k, l}
                    n += 1
            if not n:
                break
    for _ in range(
        60
    ):  # a triangle with all its corners on the border would lie flat on the skin: turned towards the inside
        E = {}
        n = 0
        for k, t in enumerate(T):
            for j in range(3):
                E[t[j], t[(j + 1) % 3]] = (k, t[(j + 2) % 3])
        for k, t in enumerate(T):
            if max(t) >= ne:
                continue
            for j in range(3):
                a, b, c = t[j], t[(j + 1) % 3], t[(j + 2) % 3]
                l, d = E.get((b, a), (0, 0))
                if d >= ne and X(c, d, b) > 1e-7 and X(d, c, a) > 1e-7:
                    T[k] = (c, d, b)
                    T[l] = (d, c, a)
                    n += 1
                    break
            if n:
                break
        if not n:
            break
    T = [
        t
        for t in T
        if len(set(t)) == 3
        and np.linalg.norm(np.cross(Q[t[1]] - Q[t[0]], Q[t[2]] - Q[t[0]])) > 1e-6
    ]
    T = np.array(T)
    c = np.cross(Q[T[:, 1]] - Q[T[:, 0]], Q[T[:, 2]] - Q[T[:, 0]])
    return T if (c * (Q[T].mean(1) - MID)).sum() > 0 else T[:, [0, 2, 1]]


NAPE = (
    (78, 51),
    (92, 57),
    (103, 50),
    (114, 41),
    (128, 30.5),
    (151, 17),
    (180, 14.5),
)  # over the ear, behind it, and down to a soft point just above the neck


class Trim(Hair):
    wall = 4.0  # hanging hair: how far in front the dark wall inside of it may begin
    furrow = True  # a dent between neighbouring tufts; without it (class Spiky) the hollows are given one by one

    def __init__(
        s,
        front,
        back=NAPE,
        top=4,
        fore=3,
        side=1.8,
        rear=2.6,
        puffs=(),
        lift=(),
        part=None,
        ridge=0.0,
        drop=None,
        n=48,
        rings=(29, 25, 21, 13, 7),
        at=(0.82, 0.63, 0.44, 0.26, 0.1),
        soft=6.0,
        base=0.5,
        rise=6.0,
        near=3.6,
        gap=4.6,
        fine=None,
        peaks=(),
        snug=0,
        pins=(),
        form=None,
        inner=8.0,
        curl=0.0,
    ):
        """front: the edge around the face as (x, height), a third value = sharp corner; it ends with the tip of the sideburn; half (from x=0) or whole.
        back: the rest of the edge from there to the nape as (direction, height), half or whole. top, fore, side, rear: how thick. puffs: (x or direction+1000, height, size, amount); lift: the same for the edge itself.
        part: (x, height, depth, bulge on its left, on its right): a parting from there back over the crown. ridge: how much the locks of the fringe swell. drop: the body on which long back hair hangs.
        peaks: tufts (x or direction+1000, height, how far the tip is pulled out as (x,y,z), size of the foot); snug: keeps the hair around them flat.
        pins: single points (x or direction+1000, height, exact thickness), for steps between layers. form: a bigger shape that the hair fills, see block. curl: how uneven the surface is
        """
        s.parts = []
        s.names = []
        s.extras = []
        s.done = None
        s.flat = False
        s.core = None
        s.even = front[0][0] > -1e-6
        s.f = [tuple(p) for p in front]
        s.b = [tuple(p) for p in back]
        s.t = (top, fore, side, rear)
        s.o = dict(
            part=part,
            ridge=ridge,
            n=n,
            rings=rings,
            at=at,
            soft=soft,
            base=base,
            rise=rise,
            near=near,
            gap=gap,
            fine=fine or (0.75 if drop else 0.72),
            snug=snug,
            inner=inner,
            curl=curl,
        )
        s.peaks = sorted(peaks)
        both = lambda L: [
            q
            for x, h, g, a in L
            for q in (
                [(x, h, g, a)]
                + (
                    [(-x, h, g, a)]
                    if s.even and 0 < x < 500
                    else [(2000 - x, h, g, a)] if s.even and x > 1000 else []
                )
            )
        ]
        s.k = Drop(drop) if drop else REF
        s.T = faces(s.k)
        s.form = form
        s.pins = [(x, h, g) for x, h, g, _ in both([(*q, 0) for q in pins])]
        s.puffs = [(s.spot(x, h), r, a) for x, h, r, a in both(puffs)]
        s.lift = [(s.spot(x, h), r, a) for x, h, r, a in both(lift)]

    def spot(s, x, h):
        return at(x - 1000, h) if x > 500 else on(x, h)

    def base(s, w):
        """points on the skull (or on the body of the long hair) in the directions w"""
        D = unit(w * BIG)
        r = np.maximum(hit(D, SK), hit(D, TALLER))
        return D, (np.maximum(r, hit(D, s.T)) if s.k is not REF else r)

    def edge(s, n):
        def back(L):
            P, w = smooth([(q[0] * 0.4363,) + tuple(q[1:]) for q in L])
            return np.array([s.k.point(rad(x / 0.4363), y) for x, y in P]), w

        def front(L):
            P, w = smooth(L)
            return np.array([on(x, H(y)) for x, y in P]), w

        d = lambda p: math.degrees(math.asin(min(abs(p[0]) / REF.section(Y(p[1]))[0], 1) ** 1.125))
        F, fw = front(s.f)
        m = lambda P: P[::-1] * [-1, 1, 1]
        if s.even:
            B, bw = back([(d(s.f[-1]), s.f[-1][1], 0)] + s.b)
            P = np.vstack([F, B[1:]])
            w = np.r_[fw, bw[1:]]
            w[0] = w[-1] = True
            I = thin3(P, w, n // 2 + 1)
            J = [len(P) - 1 - i for i in I[::-1]][:-1] + [len(P) - 1 + i for i in I]
            return np.vstack([m(P)[:-1], P]), J
        R = s.b if s.b[0][0] > 0 else [q for q in s.b if q[0] > 0]
        L = R if s.b[0][0] > 0 else [(-q[0],) + tuple(q[1:]) for q in s.b[::-1] if q[0] < 0]
        B, bw = back([(d(s.f[-1]), s.f[-1][1], 0)] + R)
        A, aw = back([(d(s.f[0]), s.f[0][1], 0)] + L)
        P = np.vstack([m(A)[:-1], F, B[1:]])
        w = np.r_[aw[::-1][:-1], fw, bw[1:]]
        return P, thin3(P, w, n)

    def thick(s, w):
        t, f, sd, b = s.t
        c = w[:, 2] / np.maximum(np.hypot(w[:, 0], w[:, 2]), 1e-6)
        a, z = np.clip(c, 0, 1) ** 1.6, np.clip(-c, 0, 1) ** 1.6
        q = f * a + b * z + sd * (1 - a - z)
        k = np.clip((w[:, 1] - 0.3) / 0.62, 0, 1)
        k = k * k * (3 - 2 * k)
        return q * (1 - k) + t * k

    def blobs(s, L, P):
        return sum((a * np.exp(-((P - c) ** 2).sum(1) / r**2) for c, r, a in L), np.zeros(len(P)))

    def build(s, scale=1.0):
        o = s.o
        E, I = s.edge(max(int(o["n"] * scale) | 1, 9))
        flat = s.flat
        V = []
        Q = []
        U = []
        ups = []  # V finished points, Q their places on the skull, U in the chart

        def polar(P):
            w = unit((P - MID) / BIG)
            return np.degrees(np.arctan2(w @ EAST, w @ FWD)), np.degrees(
                np.arccos(np.clip(w @ POLE, -1, 1))
            )

        def way(a, t):
            a, t = np.radians(a), np.radians(t)
            return np.cos(t)[:, None] * POLE + np.sin(t)[:, None] * (
                np.sin(a)[:, None] * EAST + np.cos(a)[:, None] * FWD
            )

        chart = lambda a, t: np.c_[t * np.sin(np.radians(a)), t * np.cos(np.radians(a))]
        A, Th = polar(E)
        A[:2] = -abs(A[:2])
        A[-2:] = abs(A[-2:])
        poly = chart(A, Th)
        G = np.linspace(-180, 180, 181)
        AA = np.r_[A - 360, A, A + 360]
        TT = np.r_[Th, Th, Th]
        dA = abs(AA[None] - G[:, None])
        low = lambda r: np.where(dA < r, TT * (1 + 0.004 * dA), 1e9).min(1)
        L1, L0 = low(9), low(3.5)
        g = np.exp(-((np.linspace(-20, 20, 21) / o["soft"]) ** 2) / 2)
        g /= g.sum()
        S = np.minimum(np.convolve(np.r_[L1[-11:-1], L1, L1[1:11]], g, "valid"), L0) - o["near"]

        def add(D, r, l):
            V.extend(MID + D * (r + l)[:, None])
            Q.extend(MID + D * r[:, None])

        ii = I[:-1]
        D = unit(E[ii] - MID)
        r = np.maximum(
            np.maximum(hit(D, SK), hit(D, TALLER)), np.linalg.norm(E[ii] - MID, axis=1) - 0.05
        )
        K = (E[ii] + E[np.roll(ii, -1)]) / 2 - MID
        l = np.linalg.norm(K, axis=1)
        sag = np.clip(np.maximum(hit(unit(K), SK), hit(unit(K), TALLER)) - l, 0, 1.2)
        ef = (
            o["base"]
            + np.maximum(sag, np.roll(sag, 1))
            + 0.3 * np.clip((abs(A[ii]) - 50) / 20, 0, 1)
            + 0.35 * np.clip((abs(A[ii]) - 85) / 15, 0, 1)
            + (s.k is not REF)
            * 0.7
            * np.clip((r - hit(D, SK)) / 2, 0, 1)
            * np.clip((20 - H(E[ii][:, 1])) / 12, 0, 1)
            + (0.5 * (abs(A[ii]) < 88) if flat else s.blobs(s.lift, E[ii]))
        )
        add(D, r, ef)
        U += list(poly[ii])
        ne = len(ii)

        def thick(P, w):
            d = np.sqrt(((P[:, None] - E[None]) ** 2).sum(2).min(1))
            T = s.thick(w) + s.blobs(s.puffs, P)
            D = unit(P - MID)
            return d, (
                np.maximum(T, s.form(D) - np.linalg.norm(P - MID, axis=1))
                if s.form and not flat
                else T
            )

        tops = []

        def put(a, t, x, near, skin, move=None, exact=None):
            """adds those of these points that lie inside the edge and have room"""
            a, t, x = (np.atleast_1d(np.asarray(k, float)) for k in (a, t, x))
            u = chart(a, t)
            p, z = poly[:-1], poly[1:]
            c = (p[None, :, 1] > u[:, None, 1]) != (z[None, :, 1] > u[:, None, 1])
            dy = z[:, 1] - p[:, 1]
            dy = np.where(abs(dy) < 1e-9, 1e-9, dy)
            ok = (
                c & (u[:, None, 0] < (z[:, 0] - p[:, 0]) * (u[:, None, 1] - p[:, 1]) / dy + p[:, 0])
            ).sum(1) % 2 == 1
            w = way(a, t)
            D, r = s.base(w)
            P = MID + D * r[:, None]
            d, T = thick(P, w)
            T = T + (0 if flat else x)
            T = 0.1 + (T - 0.1) * (1 - (1 - np.clip(d / o["rise"], 0, 1)) ** 2)
            if flat:
                h = H(P[:, 1])
                T = np.where(
                    h > 60,
                    np.minimum(T, 1.2 + np.clip((74 - h) / 12, 0, 9) * np.maximum(T - 1.2, 0)),
                    T,
                )
            T = (
                np.maximum(T, 1.0 if flat else 0.5)
                if exact is None or flat
                else np.full(len(a), float(exact))
            )
            done = set()
            n = len(a)
            for j in range(n):
                pair = [j] + (
                    [n - 1 - j]
                    if (s.even or not s.furrow and abs(a[j]) > 90)
                    and n > 1
                    and abs(a[j] + a[n - 1 - j]) < 1e-6
                    and n - 1 - j != j
                    else []
                )
                if j in done:
                    continue
                done.update(pair)
                if all(
                    ok[k]
                    and d[k] > skin
                    and all(((c - P[k]) ** 2).sum() > q * q for c, q in tops)
                    and min(((np.array(Q) - P[k]) ** 2).sum(1)) > near**2
                    for k in pair
                ) and (len(pair) < 2 or np.linalg.norm(P[pair[0]] - P[pair[1]]) > near):
                    for k in pair:
                        add(D[k][None], r[k : k + 1], T[k : k + 1])
                        U.append(u[k])
                        if move is not None and not flat:
                            V[-1] = V[-1] + np.array(move, float)

        if (
            s.peaks
        ):  # tufts: points of the hair pulled out to spikes, with a furrow between neighbours
            C = [
                (*(float(k[0]) for k in polar(s.spot(x, h)[None])), m, q) for x, h, m, q in s.peaks
            ]
            for a, t, m, q in C:
                put([a], [t], [0], 1.0, 0.8, m)
            for (a, t, _, q), (a2, t2, _, _) in (zip(C, C[1:]) if s.furrow else ()):
                if abs(a - a2) < 60 and abs(t - t2) < 30:
                    put([(a + a2) / 2], [(t + t2) / 2], [-0.4], 1.5, 0.8)
            if o["snug"]:  # a close ring of points around each tuft keeps the hair beside it flat
                for a, t, _, q in C:
                    k = np.radians(np.arange(6) * 60 + 30)
                    put(
                        a + np.degrees(q / 25 * np.cos(k) / math.sin(rad(t))),
                        t + np.degrees(q / 25 * np.sin(k)),
                        k * 0,
                        1.9,
                        1.0,
                    )
            tops += [(s.spot(x, h), q) for x, h, m, q in s.peaks]
        for x, h, g in s.pins:
            a, t = polar(s.spot(x, h)[None])
            put(a, t, [0], 1.2, 0.6, None, g)
        if o[
            "part"
        ]:  # the parting: a furrow with a swelling on both sides, which runs out before the crown, so that the outline stays round
            x, h, deep, l, m = o["part"]
            pa, pt = (float(k[0]) for k in polar(on(x, h)[None]))
            ts = [t for t in np.arange(pt - 6, 16, -10 / min(scale, 1.1))]
            for k in (0, -1, 1):
                for t in ts:
                    f = min(max((t - 27) / 24, 0), 1)
                    put(
                        [pa + k * math.degrees(3.4 / 25 / math.sin(rad(t)))],
                        [t],
                        [(-deep, m, l)[k] * f],
                        1.8,
                        1.2,
                    )
        a, t = A[I], Th[I]
        z = np.r_[0, np.convolve(t, [-0.5, 1, -0.5], "valid"), 0]
        F = np.argsort(-abs(z), kind="stable")
        F = [k for k in F if abs(a[k]) < 175]
        F = sorted(F, key=lambda k: -round(abs(z[k]), 3))
        for (
            k
        ) in F:  # one point above every corner of the edge, so that each lock gets its own swelling
            if s.even and a[k] < -1e-6:
                continue
            put(
                [a[k]] if not s.even or abs(a[k]) < 1e-6 else [-a[k], a[k]],
                [np.interp(a[k], G, S)] * (2 if s.even and abs(a[k]) > 1e-6 else 1),
                np.sign(z[k]) * o["ridge"] * (abs(a[k]) < 75),
                2.6 / scale,
                1.6,
            )
            if z[k] > 4 and abs(a[k]) < 90:
                tt = 0.45 * np.interp(a[k], G, S) + 0.55 * t[k]
                put(
                    [a[k]] if not s.even or abs(a[k]) < 1e-6 else [-a[k], a[k]],
                    [tt] * (2 if s.even and abs(a[k]) > 1e-6 else 1),
                    o["ridge"] + 0.6,
                    1.6,
                    0.8,
                )
        bumps = lambda u, k: o["curl"] * np.cos(np.arange(len(u)) * 2.4 + k * 1.9) * (abs(u) > 30)
        for k, (n, f) in enumerate(zip(o["rings"], o["at"])):
            n = max(int(n * scale), 5) // 2 * 2 + 1
            u = np.linspace(-180, 180, n)[:-1] + (180 / (n - 1) * (f * 10 % 2 > 1))
            u = u if abs(u + u[::-1]).max() < 1e-6 else u[1:]
            put(u, np.interp(u, G, S) * f, bumps(u, k), o["gap"] / scale, 2.6)
            put([180], [float(np.interp(180, G, S)) * f], [0], o["gap"] / scale, 2.6)
        for t in np.arange(20, 130, 13.0):
            n = max(int(t * 0.62 * scale), 5) // 2 * 2 + 1
            u = np.linspace(-180, 180, n + 1)
            u = (u[:-1] + u[1:]) / 2
            put(u, u * 0 + t, bumps(u, t), o["gap"] * 1.12 / scale, o["gap"] * 0.8 / scale)
        put([0], [0], [0], 1.0, 1.0)
        v, Q_, U_ = np.array(V), np.array(Q), np.array(U)
        U_[ne:] += 0.03 * np.sin(np.arange(2 * (len(U_) - ne)).reshape(-1, 2) * 2.39 + 1)
        t = net(U_, ne, Q_)
        tr = []
        for _ in range(5):  # no triangle may cut into the skin
            p = np.einsum("sc,tcx->tsx", INNER, v[t]).reshape(-1, 3) - MID
            l = np.linalg.norm(p, axis=1)
            lack = hit(p / l[:, None], SK) + 0.15 - l
            push = np.zeros(len(v))
            for k in np.nonzero(lack > 0.02)[0]:
                for q, g in zip(t[k // len(INNER)], INNER[k % len(INNER)]):
                    if g > 0.3:
                        push[q] = max(push[q], lack[k] * (1.1 if q >= ne else 0.6))
            if not push.any():
                break
            v = v + unit(v - MID) * push[:, None]
        N = normals(v, t)
        # an underside where the edge stands off the skin, and at the sides, where it may do so on taller heads
        a = A[ii]
        up = [i for i in range(ne) if ef[i] > 0.45 or abs(a[i]) > 24]
        new = {}
        low = (
            []
            if s.k is REF
            else [i for i in range(ne) if abs(a[i]) > 85 and H(v[i][1]) < 44 and v[i][2] < s.wall]
        )
        need = [
            (i in up or (i + 1) % ne in up)
            and not (
                i in low and (i + 1) % ne in low and max(H(V[i][1]), H(V[(i + 1) % ne][1])) < 32
            )
            for i in range(ne)
        ]
        way_ = 0.0
        q = -1
        st = next((i for i in range(ne) if need[i] and not need[i - 1]), 0)
        for i in [
            (st + k) % ne for k in range(ne)
        ]:  # its inner points lie under the skin: a few are enough
            if not need[i]:
                q = -1
                continue
            j = (i + 1) % ne
            if q < 0:
                q = new.setdefault(i, len(v) + len(new))
                way_ = 0.0
            way_ += np.linalg.norm(v[j] - v[i])
            q2 = q
            if way_ > o["inner"] or not need[j]:
                q2 = new.setdefault(j, len(v) + len(new))
                way_ = 0.0
            tr += ([(i, q, q2)] if q != q2 else []) + [(i, q2, j)]
            q = q2
        if new:
            K = list(new)
            D = unit(v[K] - MID)
            v = np.vstack([v, MID + D * (hit(D, SK) - 1.7)[:, None]])
            N = np.vstack(
                [
                    N,
                    np.where(
                        (v[K][:, 1:2] < Y(46)) & (abs(a[K])[:, None] > 85),
                        unit(N[K] * 0.2 + DARK),
                        unit(N[K] * 0.8 + [0, -0.5, 0]),
                    ),
                ]
            )
            tr = np.array(tr)
            if (
                s.k is REF
            ):  # behind the jaw one looks at the inside of the hair: it has points of its own, so that it is dark brown and not black
                m = np.array([i < ne and abs(a[i]) > 95 and H(v[i][1]) < 46 for i in range(len(v))])
                q = (m | (np.arange(len(v)) >= ne))[tr].all(1)
                own = sorted({i for f, k in zip(tr, q) if k for i in f if i < ne})
                at_ = {i: len(v) + k for k, i in enumerate(own)}
                tr = np.array([[at_.get(i, i) for i in f] if k else list(f) for f, k in zip(tr, q)])
                v = np.vstack([v, v[own]])
                N = np.vstack([N, np.tile(DARK, (len(own), 1))])
            t = np.vstack([t, tr])
        if low:  # hanging hair is closed in front by a dark wall that runs through the neck
            low = [i for i in low if a[i] > 0] + [i for i in low if a[i] <= 0]
            low = (
                [new[i] for i in low[:1] if i in new] + low + [new[i] for i in low[-1:] if i in new]
            )
            P = v[low]
            q = net(P[:, :2], len(P), P)
            c = (
                np.cross(P[q[:, 1]] - P[q[:, 0]], P[q[:, 2]] - P[q[:, 0]])
                * ([0, -20, 12] - P[q].mean(1))
            ).sum(1)
            q = np.where((c < 0)[:, None], q[:, [0, 2, 1]], q)
            t = np.vstack([t, q + len(v)])
            v = np.vstack([v, P])
            N = np.vstack([N, np.tile(DARK, (len(P), 1))])
        return Mesh(v, t, N)

    def mesh(s, limit=250):
        if s.done is None:
            rest = sum(len(p.v) for p in s.parts)
            k = s.o["fine"]
            s.memo = s.__dict__.get("memo") or {}
            while True:
                if (k, s.flat) not in s.memo:
                    s.memo[k, s.flat] = s.build(k)
                m = s.memo[k, s.flat]
                if len(m.v) + rest <= limit or k < 0.4:
                    break
                k = round(k - 0.05, 3)
            for q in s.parts:
                m = m + q
            s.done = m
        return s.done

    def under_hat(s, limit=250):
        h = Trim.__new__(Trim)
        h.__dict__.update(s.__dict__)
        h.flat = True
        h.extras = []
        h.core = h.done = None
        h.parts = [p for p in s.parts if p.v[:, 1].max() < Y(80)]
        return h


def hollows(peaks, most=16.0, rim=(), near=()):
    """the places in the middle between three neighbouring tufts, as (direction+1000, height)"""
    P = np.array([at(q[0] - 1000, q[1]) if q[0] > 500 else on(q[0], q[1]) for q in [*peaks, *rim]])
    D = unit((P - MID) / BIG)
    o = []
    for t in combinations(range(len(P)), 3):
        a, b, c = D[list(t)]
        n = np.cross(b - a, c - a)
        l = np.linalg.norm(n)
        if l < 1e-6:
            continue
        n /= l
        n = n if n @ a > 0 else -n
        r = n @ a
        if (D @ n > r + 1e-9).any() or max(
            np.linalg.norm(P[i] - P[j]) for i, j in combinations(t, 2)
        ) > most * 1.75:
            continue
        w = unit(a + b + c)
        p = MID + w * BIG
        o.append((1000 + math.degrees(math.atan2(w[0] * BIG[0], w[2] * BIG[2])), H(p[1]), p))
    r = []
    N = [at(d - 1000, h) if d > 500 else on(d, h) for d, h, _ in near]
    for d, h, p in o:
        if all(np.linalg.norm(p - q[2]) > 3 for q in r) and all(
            np.linalg.norm(p - q) > 5 for q in N
        ):
            r.append((d, h, p))
    return [(d, h) for d, h, _ in r]


def alike(v, i, z=-2.0):
    """lays the triangles behind z on the left as they lie on the right"""
    i = i.copy()
    M = np.array(
        [
            k if d < 0.05 else -1
            for k, d in (
                (int(np.argmin(q)), q.min()) for q in (np.abs(v - p * [-1, 1, 1]).sum(1) for p in v)
            )
        ]
    )
    for _ in range(40):
        E = {
            (t[j], t[(j + 1) % 3]): (k, t[(j + 2) % 3])
            for k, t in enumerate(i.tolist())
            for j in range(3)
        }
        done = 0
        for (a, b), (k, c) in E.items():
            if a > b or (b, a) not in E or done:
                continue
            l, d = E[b, a]
            q = [a, b, c, d]
            if v[q][:, 2].max() > z or v[q][:, 0].mean() > -0.01 or (M[q] < 0).any():
                continue
            x, y, p, r = M[q]
            if (
                (x, y) not in E
                and (y, x) not in E
                and ((p, r) in E or (r, p) in E)
                and (c, d) not in E
            ):
                i[k] = (c, d, b)
                i[l] = (d, c, a)
                done = 1
        if not done:
            break
    return i


def pins(*L):
    """single points on both sides, as (direction, height, thickness)"""
    return [(1000 + e * d, h, g) for d, h, g in L for e in ((1, -1) if 0 < d < 180 else (1,))]


class Spiky(Trim):
    """hair with tufts that show on its surface too: every tuft has a light upper and a dark lower side, and between every three of them lies a hollow.
    deep: how thick the hair is in the hollows, most: how far neighbouring tufts may be apart, rim: (direction, height) of points of the edge that count as tufts there, extra: more pins, calm: heights of the rows that have no dark side.
    brim: (x, height, (x,y,z)) of corners of the front edge whose tips are moved away from the head; what is below them gets a dark underside of its own
    """

    furrow = False
    wall = 3.0

    def __init__(
        s,
        front,
        back=NAPE,
        peaks=(),
        deep=1.6,
        most=19.0,
        low=-0.05,
        extra=(),
        dark=0.9,
        light=0.4,
        rim=(),
        calm=(),
        brim=(),
        shade=0.6,
        **k
    ):
        s.dark, s.low, s.light, s.calm, s.brim, s.shade = dark, low, light, calm, brim, shade
        super().__init__(front, back=back, peaks=peaks, **k)
        s.pins = [
            (d, h, deep)
            for d, h in (
                hollows(
                    peaks,
                    most,
                    [(1000 + e * d, h) for d, h in rim for e in ((1, -1) if 0 < d < 180 else (1,))],
                    extra,
                )
                if len(peaks) > 2
                else ()
            )
        ] + list(extra)

    def build(s, scale=1.0):
        m = super().build(scale)
        return m if s.flat else s.free(s.tuft(s.stand(m)))

    def free(s, m, gap=0.3, k=12):
        """wide triangles between tufts and hollows must not dip into the skin: their corners are pushed out until they clear it"""
        v = m.v.copy()
        o = np.linalg.norm(v - MID, axis=1) - hit(unit(v - MID), SK) > 0.2
        T = m.i[o[m.i].all(1)]
        W = np.array(
            [(a / k, b / k, 1 - (a + b) / k) for a in range(k + 1) for b in range(k + 1 - a)]
        )
        _, same = np.unique(v.round(4), axis=0, return_inverse=True)
        same = same.reshape(-1)
        for _ in range(12):
            p = np.einsum("sc,tcx->tsx", W, v[T]) - MID
            l = np.linalg.norm(p, axis=2)
            lack = np.stack([hit(q / r[:, None], SK) + gap - r for q, r in zip(p, l)])
            push = np.zeros(same.max() + 1)
            if not _:
                q = lack.max(1) < 2
                T, lack = (
                    T[q],
                    lack[q],
                )  # what runs right through the neck is the dark wall inside of long hair
            for t, d in zip(T, lack):
                j = int(d.argmax())
                if d[j] > 0.02:
                    for c in range(3):
                        if W[j, c] > 0.15:
                            push[same[t[c]]] = max(push[same[t[c]]], d[j])
            if not push.any():
                break
            v += unit(v - MID) * push[same][:, None]
        return Mesh(v, m.i, m.n)

    def under_hat(s, limit=250):
        h = Trim.under_hat(s, limit)
        h.o = {**s.o, "inner": 8.0}
        h.memo = {}
        h.wall, h.furrow = s.wall, s.furrow
        return h  # the fringe stands off more there: its underside has to follow every notch

    def stand(s, m):
        if not s.brim:
            return m
        v, i, n = m.v.copy(), m.i.copy(), m.n.copy()
        r = np.linalg.norm(v - MID, axis=1) - hit(unit(v - MID), SK)
        T = []
        skin = r < -1
        for x, h, mv in s.brim:
            k = int(np.argmin(np.linalg.norm(v - on(x, h), axis=1) + 9 * (r < 0)))
            v[k] += np.array(mv, float)
            T.append(k)
        low = skin[i].any(1) & (v[i][:, :, 2] > 1).all(1)
        up = normals(v, i[~low])
        edge = np.unique(i[low][~skin[i[low]]])
        own = np.isin(np.arange(len(v)), i[~low]) & ~skin & (v[:, 2] > 1)
        n[own] = up[own]
        n[T] = unit(n[T] + [0, s.light, 0])
        dn = normals(v, i[low])
        dn = unit(dn + [0, -s.shade, 0])
        at_ = dict(zip(edge.tolist(), range(len(v), len(v) + len(edge))))
        i[low] = [[at_.get(a, a) for a in t] for t in i[low].tolist()]
        q = np.unique(i[low])
        q = q[(q < len(v)) & (q >= 0)]
        n[q] = dn[q]
        return Mesh(np.vstack([v, v[edge]]), i, np.vstack([n, dn[edge]]))

    def tuft(s, m):
        v, i = m.v, alike(m.v, m.i)
        n = m.n.copy()
        fn = np.cross(v[i[:, 1]] - v[i[:, 0]], v[i[:, 2]] - v[i[:, 0]])
        add = []
        an = []
        out = np.linalg.norm(v - MID, axis=1)
        for x, h, mv, _ in s.peaks:
            if h in s.calm:
                continue
            p = s.spot(x, h)
            a = np.linalg.norm(v - p - unit(p - MID) * 3 - np.array(mv, float), axis=1)
            k = int(np.argmin(a - 0.2 * out))
            f = np.nonzero((i == k).any(1))[0]
            g = unit(fn[f])
            lo = g[:, 1] < s.low
            if lo.sum() < 1 or (~lo).sum() < 1:
                continue
            low, up = f[lo], f[~lo]
            dn = unit(unit(fn[low].sum(0)) + [0, -s.dark, 0])
            n[k] = unit(unit(fn[up].sum(0)) + [0, s.light, 0])
            both = (set(i[low].ravel()) & set(i[up].ravel())) - {
                k
            }  # the two hollows beside the tuft belong to both sides: there the light changes at once
            for j in [k, *both]:
                q = len(v) + len(add)
                add.append(v[j])
                an.append(dn if j == k else unit(n[j] * 0.35 + dn))
                for r in low:
                    i[r] = np.where(i[r] == j, q, i[r])
        return Mesh(np.vstack([v, add]) if add else v, i, np.vstack([n, an]) if add else n)


def block(w, up, deep, e=5, low=0.25):
    """a box with round edges around the upper head: half width, height above the middle of the head, half depth; e: how square"""
    return lambda D: (
        abs(D[:, 0] / w) ** e + abs(D[:, 1] / up) ** e + abs(D[:, 2] / deep) ** e
    ) ** (-1 / e) * np.clip((D[:, 1] - low) * 5, 0, 1)


def tufts(*rows):
    """broad tufts for peaks. rows: (height, directions, how far out, how much further up, back, size of the foot); directions from 0 to 180 are mirrored, others (-40, 420) stand for one tuft only"""
    return [
        (1000 + d, h, (out * math.sin(rad(d)), up, out * math.cos(rad(d)) - back), foot)
        for h, ds, out, up, back, foot in rows
        for a in ds
        for d in ((a, -a) if 0 < a < 180 else (a,))
    ]


def burn(tip, d, w, top):
    """slim side hair: from the temple down to a pointed sideburn (the front half of it). d: direction of its tip, w: how much further in front the hair begins at the temple, top: height there"""
    return [(X(d - w), top), (X(d - w * 0.55), (top + tip) / 2 + 1), (X(d), tip, 0)]
