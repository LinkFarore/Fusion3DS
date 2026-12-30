# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.
"""Hair, fourth set. A Do is a surface of hair over the head whose border is drawn as a line; the points in between are spread evenly and joined by triangles.
It is built with few points from the start, each where it counts, so that hardly anything is left to be thinned out when all hairstyles are made small.
A border point is (direction, height) or (direction, height, 1) = a sharp corner. F(...) turns front view points (x, height) into directions.
"""

from registry import *
from solid import Hair, Mesh, SKULL, Y, pchip, TALL

R0 = 24.0
QR = R0 * math.pi / 2
DG = math.pi / 180


def h2r(h):
    return R0 * math.acos(max((min(h, 100) - 50) / 50, -1)) if h > 50 else QR + (50 - h) * 0.48


def r2h(r):
    return 50 + 50 * math.cos(r / R0) if r < QR else 50 - (r - QR) / 0.48


def flat2(d, h):
    """a map of the head without distortion of angles, middle = crown"""
    r = h2r(h)
    p = 48 * math.tan(r / R0 / 2) if r < QR else 48 * math.exp((r - QR) / R0)
    return np.array([p * math.sin(d * DG), p * math.cos(d * DG)])


def scale2(h):
    r = h2r(h)
    return 1 / math.cos(r / R0 / 2) ** 2 if r < QR else 2 * math.exp((r - QR) / R0)


_S = {}


def skin(d, h):
    k = d, h = (round(float(d), 3), round(float(h), 3))
    if k not in _S:
        _S[k] = (
            SKULL.point(d * DG, Y(min(h, 99.6)))
            if h >= 50
            else SKULL.point(d * DG, Y(50)) * np.array([1, 0, 1]) + np.array([0, Y(h), 0])
        )
    return _S[k]


def X(x, h):
    W = SKULL.section(Y(min(max(h, 52), 99)))[0]
    return math.copysign(math.degrees(math.asin(min(abs(x) / W, 1) ** 1.125)), x)


def F(*p):
    return [(X(q[0], q[1]),) + tuple(q[1:]) for q in p]


def mir(p):
    return [(-q[0],) + tuple(q[1:]) for q in p[::-1]]


def unit(v):
    return v / max(np.linalg.norm(v), 1e-9)


def dim(n, L=np.array([-0.32, 0.58, 0.75]) / 1.0006, low=-0.15):
    """turns the light on the inside of hair up to a dark brown where it would be black"""
    n = unit(n)
    return unit(n + L * max(low - n @ L, 0) * 1.2)


def soft(p, tol, far=16.0, k=9):
    """the smooth line through the points, with as few points as its shape needs"""
    P = np.array([(q[0] * 0.42, q[1] * 0.48) for q in p])
    s = [len(q) > 2 or i in (0, len(p) - 1) for i, q in enumerate(p)]
    o = []
    w = []
    n = len(P)

    def tan(i):
        if s[i]:
            return None
        a, b = P[i] - P[i - 1], P[i + 1] - P[i]
        la, lb = np.linalg.norm(a), np.linalg.norm(b)
        return unit(a / la * lb + b / lb * la)

    for i in range(n - 1):
        a, b = P[i], P[i + 1]
        l = np.linalg.norm(b - a)
        ta, tb = tan(i), tan(i + 1)
        c = (b - a) / max(l, 1e-9)
        if ta is None and tb is None:
            ta = tb = c
        elif ta is None:
            ta = 2 * c - tb
        elif tb is None:
            tb = 2 * c - ta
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
    I = list(range(len(o)))

    def ar(j):
        if w[I[j]]:
            return 1e9
        a, b, c = o[I[j - 1]], o[I[j]], o[I[j + 1]]
        L = np.linalg.norm(c - a)
        return (
            1e8
            if L > far * (1 if abs(b[0]) < 42 else 1.5)
            else abs((b[0] - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (b[1] - a[1])) / 2 + 0.01 * L
        )

    A = [1e9] + [ar(j) for j in range(1, len(I) - 1)] + [1e9]
    while len(I) > 3:
        j = int(np.argmin(A))
        if A[j] >= tol:
            break
        del I[j], A[j]
        for q in (j - 1, j):
            if 0 < q < len(I) - 1:
                A[q] = ar(q)
    return [(o[i][0] / 0.42, o[i][1] / 0.48) for i in I]


def within(p, L):
    a, b = L, np.roll(L, -1, 0)
    p = np.atleast_2d(p)
    x, y = p[:, :1], p[:, 1:]
    dy = b[:, 1] - a[:, 1]
    dy = np.where(abs(dy) < 1e-12, 1e-12, dy)
    return (
        ((a[:, 1] > y) != (b[:, 1] > y)) & (x < (b[:, 0] - a[:, 0]) * (y - a[:, 1]) / dy + a[:, 0])
    ).sum(1) % 2 == 1


def segdist(p, A, B):
    d = B - A
    t = np.clip(((p - A) * d).sum(1) / np.maximum((d * d).sum(1), 1e-12), 0, 1)
    return np.linalg.norm(A + d * t[:, None] - p, axis=1)


def delaunay(P):
    n = len(P)
    P = P + np.random.RandomState(4).rand(n, 2) * 1e-5
    c = P.mean(0)
    m = np.abs(P - c).max() * 60
    A = np.vstack([P, c + [-m, -m], c + [m, -m], c + [0, m]])

    def cc(t):
        a, b, c_ = A[t[0]], A[t[1]], A[t[2]]
        D = 2 * (a[0] * (b[1] - c_[1]) + b[0] * (c_[1] - a[1]) + c_[0] * (a[1] - b[1]))
        D = D if abs(D) > 1e-14 else 1e-14
        u = ((a @ a) * (b[1] - c_[1]) + (b @ b) * (c_[1] - a[1]) + (c_ @ c_) * (a[1] - b[1])) / D
        v = ((a @ a) * (c_[0] - b[0]) + (b @ b) * (a[0] - c_[0]) + (c_ @ c_) * (b[0] - a[0])) / D
        return u, v, (a[0] - u) ** 2 + (a[1] - v) ** 2

    T = [(n, n + 1, n + 2)]
    C = [cc(T[0])]
    for i in range(n):
        q = np.array(C)
        bad = (q[:, 0] - A[i, 0]) ** 2 + (q[:, 1] - A[i, 1]) ** 2 < q[:, 2]
        E = {}
        for k in np.nonzero(bad)[0]:
            t = T[k]
            for e in ((t[0], t[1]), (t[1], t[2]), (t[2], t[0])):
                f = (min(e), max(e))
                E[f] = E.get(f, 0) + 1
        T = [t for t, b in zip(T, bad) if not b]
        C = [t for t, b in zip(C, bad) if not b]
        for e, k in E.items():
            if k == 1:
                t = (e[0], e[1], i)
                T.append(t)
                C.append(cc(t))
    return [t for t in T if max(t) < n]


def flips(P, T, off):
    """turns the shared side of two triangles where the other one lies closer to the drawn surface. off(a,b): how far the middle between two points is away from it"""
    T = [tuple(t) for t in T]
    cr = lambda a, b, c: (P[b][0] - P[a][0]) * (P[c][1] - P[a][1]) - (P[c][0] - P[a][0]) * (
        P[b][1] - P[a][1]
    )
    for go in range(8):
        E = {(t[q], t[(q + 1) % 3]): k for k, t in enumerate(T) for q in range(3)}
        done = set()
        n = 0
        for (a, b), k in list(E.items()):
            l = E.get((b, a))
            if a > b or l is None or k in done or l in done:
                continue
            c = [x for x in T[k] if x not in (a, b)][0]
            d = [x for x in T[l] if x not in (a, b)][0]
            if min(-cr(a, d, c), -cr(d, b, c)) < 0.12 * abs(cr(a, b, c) + cr(b, a, d)):
                continue
            if off(c, d) < off(a, b) - 0.05:
                T[k], T[l] = (a, d, c), (d, b, c)
                done |= {k, l}
                n += 1
        if not n:
            break
    return T


def prof(p, h):
    return (
        p
        if not isinstance(p, (list, tuple))
        else float(pchip([a for a, _ in sorted(p)], [b for _, b in sorted(p)], h))
    )


def tab(t, d):
    return (
        float(np.interp(d, [a for a, _ in t], [b for _, b in t]))
        if isinstance(t, (list, tuple))
        else t
    )


def sew(a, b, ka, kb):
    """triangles between two rows of points; ka, kb: where along the way each point is"""
    x = y = 0
    o = []
    while x < len(a) - 1 or y < len(b) - 1:
        if y == len(b) - 1 or (
            x < len(a) - 1
            and ka[x] + ka[x + 1] - kb[y] - kb[y + 1] < (1e-9 if 2 * x < len(a) - 1 else -1e-9)
        ):
            o.append((a[x], a[x + 1], b[y]))
            x += 1
        else:
            o.append((a[x], b[y + 1], b[y]))
            y += 1
    return o


class Do(Hair):
    """edge: the border from -180 to 180, or only its right half from 0 to 180. top, front, side (left, right), back: how far the hair stands off, a number or [(height, value), ...].
    lumps: (direction, height, size, amount). part: lines ([(direction, height), ...], depth, width) pressed into the hair. pts: points that must be there.
    lip: how thick the border is compared with the hair: at the brows, at a high hairline, behind the ears. bare: from this direction on, behind the ears, the border runs out on the skin instead of having a thickness. hug: how closely the hair below the ears follows jaw and nape (1) instead of falling straight (0), a number or [(direction, value), ...].
    loose: None, or the height below which the hair hangs free: from there on it is closed inside by a dark sheet up to the head. near: how thick its border is beside the cheek, [(height, from 0 to 1), ...].
    rows, cols: below the height low the points sit on these heights and directions, so that every wave of the outline has its points. lag: [(direction, by how much the waves are higher there), ...].
    tuck: None, or a function (direction, height) -> how far the border lies above the skin there, usually below it: the hair dives into the skin, so that it ends in a clean line on every head. None from it = the usual border.
    keep: the height of the jaw where long locks leave the cheek and fall straight down from there on.
    rise: by how much the closed underside of the border goes up towards the skin, so that it is not seen from the side.
    ridge: how thick the free tips of single locks are.
    size: the distance of the points, most: how many there are at most, together with everything added
    """

    def __init__(
        s,
        edge,
        top=4,
        front=3,
        side=4,
        back=4.5,
        left=None,
        right=None,
        lumps=(),
        part=(),
        pts=(),
        lip=(0.8, 0.25, 0.5),
        hug=1.0,
        loose=None,
        rows=(),
        cols=(),
        low=-99,
        lag=0,
        size=8.5,
        tol=2.0,
        most=140,
        curly=False,
        wide=6.0,
        bare=999,
        near=None,
        tuck=None,
        keep=None,
        rise=0,
        ridge=2.8,
    ):
        s.tuck, s.keep, s.rise, s.ridge = tuck, keep, rise, ridge
        s.parts = []
        s.names = []
        s.extras = []
        s.done = None
        s.press = False
        s.near = near
        if edge[0][0] > -1:
            e = soft(edge, tol)
            e = (
                [(-d, h) for d, h in e[:0:-1]] + e
                if e[0][0] < 0.01
                else [(-d, h) for d, h in e[::-1]] + e
            )
        else:
            e = soft(edge, tol)
        s.e = np.array(e[:-1])
        s.p = (top, front, side if left is None else left, side if right is None else right, back)
        s.lumps = [(skin(d, h), r, a) for d, h, r, a in lumps]
        s.part = []
        s.pts = list(pts)
        for l, dep, w in part:
            q = np.array([skin(*x) for x in l])
            s.part.append((q[:-1], q[1:], dep, w))
            s.pts += list(l)
        (
            s.lip,
            s.hug,
            s.loose,
            s.rows,
            s.cols,
            s.low,
            s.lag,
            s.size,
            s.most,
            s.curly,
            s.wide,
            s.bare,
        ) = (lip, hug, loose, rows, cols, low, lag, size, most, curly, wide, bare)
        s.eA = np.array([skin(*q) for q in s.e])
        s.eB = np.roll(s.eA, -1, 0)

    def thickness(s, d, h):
        top, f_, l, r, b_ = s.p
        g = h - tab(s.lag, d)
        c = math.cos(d * DG)
        f = max(c, 0) ** 1.3
        b = max(-c, 0) ** 1.3
        q = prof(f_, g) * f + prof(b_, g) * b + prof(l if d < 0 else r, g) * (1 - f - b)
        k = min(max((h - 72) / 28, 0), 1)
        k = k * k * (3 - 2 * k)
        q = q * (1 - k) + top * k
        p = skin(d, h)
        u = [
            (
                a * max(1 - ((p - c_) @ (p - c_)) / r_**2, 0) ** 0.6
                if s.curly
                else a * math.exp(-((p - c_) @ (p - c_)) / r_**2)
            )
            for c_, r_, a in s.lumps
        ]
        q += (max(u) if s.curly else sum(u)) if u else 0
        for A, B, dep, w in s.part:
            q -= dep * math.exp(-((segdist(p, A, B).min() / w) ** 2))
        if s.press and h > 62:
            q = min(q, 1.2 + max(0, (74 - h) / 12) * max(q - 1.2, 0))
        if h > 50 or tab(s.hug, abs(d)) > 0.95:
            q = max(q, 0.9)
        lip = (
            tab([(62, s.lip[0]), (82, s.lip[1])], h)
            if abs(d) < 78
            else s.lip[0] + (s.lip[2] - s.lip[0]) * min((abs(d) - 78) / 20, 1)
        )
        if s.loose is not None and h < s.loose:
            lip = 1
        if s.near and abs(d) < 64 and h < 62:
            lip = tab(s.near, h)
        z = min(segdist(p, s.eA, s.eB).min() / s.wide, 1)
        return q - max(q, 0) * (1 - lip) * (1 - z) ** 2

    def at(s, d, h, more=0.0):
        t = s.thickness(d, h) + more
        d = (d + 180) % 360 - 180
        if h >= 99.9:
            return np.array([0, 50 + t, 0])
        if h >= 50:
            return SKULL.point(d * DG, Y(h), t)
        o = SKULL.out(d * DG, Y(51))
        o[1] = 0
        p = skin(d, h)
        return (
            p
            + (
                SKULL.point(
                    d * DG,
                    Y(
                        max(h, 2)
                        if s.keep is None or abs(d) > 105
                        else s.keep + 4 * math.log(1 + math.exp((h - s.keep) / 4))
                    ),
                )
                * [1, 0, 1]
                + [0, p[1], 0]
                - p
            )
            * tab(s.hug, abs(d))
            + unit(o) * t
        )

    def normal(s, d, h, a=5.0, b=4.0):
        if h > 97:
            return np.array([0, 1.0, 0])
        a /= max(math.sin(min(h2r(h) / R0, math.pi / 2)), 0.3)
        n = unit(
            np.cross(s.at(d + a, h) - s.at(d - a, h), s.at(d, min(h + b, 99)) - s.at(d, h - b))
        )
        return n

    def field(s, z):
        """the points: the wanted ones, then rings from the crown down"""
        L = np.array([flat2(d, h) for d, h in s.e])
        o = []
        low = s.e[:, 1].min()
        kept = []

        def far(d, h, g):
            p = skin(d, h)
            return segdist(p, s.eA, s.eB).min() > g and (
                not kept or np.linalg.norm(np.array(kept) - p, axis=1).min() > g
            )

        for d, h in s.pts + [(d, h + tab(s.lag, d)) for h in s.rows for d in s.cols]:
            if within(flat2(d, h), L)[0] and far(d, h, 1.8):
                o.append((d, h))
                kept.append(skin(d, h))
        r = 0.0
        k = 0
        while r2h(r) >= max(low, s.low):
            h = r2h(r)
            n = (
                1
                if k == 0
                else max(6, 2 * round(math.pi * 26 * math.sin(min(r / R0, math.pi / 2)) / z))
            )
            for d in ([0] if k == 0 else ((np.arange(n) + (0 if k % 2 else 0.5)) / n * 360 - 180)):
                if within(flat2(d, h), L)[0] and far(d, h, z * 0.6):
                    o.append((float(d), h))
                    kept.append(skin(d, h))
            r += z * 0.95
            k += 1
        return o

    def cap(s, limit):
        B = [tuple(q) for q in s.e]
        free = lambda d, h: s.loose is not None and h < s.loose and abs(d) <= s.bare
        held = lambda d, h: s.tuck(d, h) if s.tuck else None
        bare = lambda q: abs(q[0]) > s.bare or held(*q) is not None
        nr = sum(not bare(q) for q in B) + (
            7 if s.loose is not None and any(free(*q) and abs(q[0]) > 150 for q in B) else 0
        )
        z = s.size
        while True:
            I = s.field(z)
            if len(B) + len(I) + nr <= limit or z > 16:
                break
            z *= 1.04
        for go in range(25):
            A = B + I
            P = np.array([flat2(d, h) for d, h in A])
            n = len(B)
            T = delaunay(P)
            L = P[:n]
            T = [t for t, k in zip(T, within(np.array([P[list(t)].mean(0) for t in T]), L)) if k]
            has = {
                (min(a, b), max(a, b))
                for t in T
                for a, b in ((t[0], t[1]), (t[1], t[2]), (t[2], t[0]))
            }
            miss = [k for k in range(n) if (min(k, (k + 1) % n), max(k, (k + 1) % n)) not in has]
            if not miss:
                break
            k = miss[0]
            a, b = P[k], P[(k + 1) % n]
            m = (a + b) / 2
            r = np.linalg.norm(a - b) / 2
            q = [j for j in range(n, len(A)) if np.linalg.norm(P[j] - m) < r * 1.01]
            if q:
                I = [x for j, x in enumerate(I) if j + n not in q]
            else:
                c = (np.array(B[k]) + np.array(B[(k + 1) % n])) / 2
                B.insert(k + 1, (float(c[0]), float(c[1])))
        s.miss, s.z = len(miss), z
        v = [
            s.at(
                d,
                h,
                (
                    0
                    if k >= n or not bare((d, h))
                    else -s.thickness(d, h)
                    + (
                        held(d, h)
                        if held(d, h) is not None
                        else (
                            0.7
                            if abs(d) > 172
                            else -0.1
                            - (0.4 + min(max((48 - h) / 24, 0), 1))
                            * min(max((160 - abs(d)) / 40, 0), 1)
                        )
                    )
                ),
            )
            for k, (d, h) in enumerate(A)
        ]
        nn = [s.normal(d, h) for d, h in A]
        i = []
        for a, b, c in T:
            w = (P[b][0] - P[a][0]) * (P[c][1] - P[a][1]) - (P[c][0] - P[a][0]) * (
                P[b][1] - P[a][1]
            )
            if abs(w) > 1e-9:
                i.append((a, c, b) if w > 0 else (a, b, c))
        M = {}
        mid = lambda a, b: (
            A[b]
            if A[a][1] > 99
            else (
                A[a]
                if A[b][1] > 99
                else (
                    A[a][0] + ((A[b][0] - A[a][0] + 180) % 360 - 180) / 2,
                    (A[a][1] + A[b][1]) / 2,
                )
            )
        )

        def off(a, b):
            k = (min(a, b), max(a, b))
            if k not in M:
                d, h = mid(a, b)
                h = r2h((h2r(A[a][1]) + h2r(A[b][1])) / 2)
                q = (v[a] + v[b]) / 2 - s.at(d, h)
                M[k] = np.linalg.norm(q)
            return M[k]

        i = flips(P, i, off)
        s.raise_up(v, i, A, n, mid)
        j = []
        ri = {}
        for k in range(n):  # the border closed towards the skin
            d, h = B[k]
            l, o = B[(k + 1) % n], B[k - 1]
            if (free(d, h) and free(*l) and free(*o)) or (bare(B[k]) and bare(l) and bare(o)):
                continue
            t = unit(P[(k + 1) % n] - P[k - 1])
            q = np.array([-t[1], t[0]])
            q *= 1 if not within(P[k] + q * scale2(h) * 0.4, L)[0] else -1
            ph = math.atan2(P[k][0], P[k][1])
            dn, sd = q @ [math.sin(ph), math.cos(ph)], q @ [math.cos(ph), -math.sin(ph)]
            ri[k] = len(v)
            v.append(
                SKULL.point(
                    d * DG,
                    Y(min(max(h, 3) + (s.rise if abs(d) > 66 else 0), 99)),
                    -0.6 - 4 * min(max((48 - h) / 30, 0), 1),
                )
            )
            nn.append(
                dim(
                    np.array(
                        [
                            math.cos(d * DG) * sd + math.sin(d * DG) * 0.35,
                            -dn,
                            -math.sin(d * DG) * sd + math.cos(d * DG) * 0.35,
                        ]
                    ),
                    low=-0.5,
                )
            )
        for k in range(n):
            l = (k + 1) % n
            if (
                k in ri
                and l in ri
                and not (free(*B[k]) and free(*B[l]))
                and not (bare(B[k]) and bare(B[l]))
            ):
                j += [(k, ri[k], ri[l]), (k, ri[l], l)]
        if (
            s.loose is not None
        ):  # the inside of loose hair: a sheet up to the head, or, for single locks, their back
            a = lambda k: B[k][0] % 360
            mid = min(range(n), key=lambda k: abs(B[k][0]))
            C = []
            for q in range(n):
                k = (q + mid) % n
                if free(*B[k]):
                    C.append([]) if not C or C[-1][-1] != (k - 1) % n else 0
                    C[-1].append(k)
            for c in C:
                if len(c) < 3:
                    continue
                o = len(v)
                v += [v[k] for k in c]
                far = any(abs(B[k][0]) > 150 for k in c)
                U = np.linspace(a(c[0]), a(c[-1]), 7)
                if far:
                    v += (
                        [v[ri[c[0]]]]
                        + [
                            SKULL.point(d * DG, Y(h), -2.5)
                            for d, h in zip(U[1:], (9, 13, 18, 13, 9))
                        ]
                        + [v[ri[c[-1]]]]
                    )
                    t = sew(
                        list(range(o, o + len(c))),
                        list(range(o + len(c), len(v))),
                        np.maximum.accumulate([a(k) for k in c]),
                        U,
                    )
                else:
                    m = o + min(range(len(c)), key=lambda q: B[c[q]][1])
                    x, y = list(range(o, m + 1)), list(range(o + len(c) - 1, m - 1, -1))
                    f = lambda r: np.maximum.accumulate([-v[q][1] for q in r])
                    D = lambda r, h: np.interp(
                        -h,
                        np.maximum.accumulate([-B[c[q - o]][1] for q in r]),
                        [B[c[q - o]][0] for q in r],
                    )
                    lo, hi = B[c[m - o]][1], min(B[c[0]][1], B[c[-1]][1])
                    w = []  # with a ridge along the middle, so that the lock is not flat as paper
                    for g in (1, 0.3):
                        h = lo + (hi - lo) * g
                        w.append(len(v))
                        v.append(s.at((D(x, h) + D(y, h)) / 2, h, -s.ridge))
                    w.append(m)
                    t = [
                        q
                        for a_, b_ in ((x, w), (w, y))
                        for q in sew(a_, b_, f(a_), f(b_))
                        if len(set(q)) == 3
                    ] + [
                        (x[0], w[0], ri[c[0]]),
                        (w[0], ri[c[-1]], ri[c[0]]),
                        (w[0], y[0], ri[c[-1]]),
                    ]
                q = np.array(
                    [
                        v[k] * [1, 0, 1] - [0, 0, min(max((7 - v[k][2]) * 2.2, 0), 22)]
                        for k in range(o, len(v))
                    ]
                )
                nn += [
                    dim(w)
                    for w in -q / np.linalg.norm(q, axis=1, keepdims=True) * 0.84 + [0, -0.54, 0]
                ]
                g = sum(
                    np.cross(v[y] - v[x], v[z] - v[x]) @ (np.array([0, v[x][1] - 3, 2]) - v[x])
                    for x, y, z in t
                )
                j += t if g > 0 else [(x, z, y) for x, y, z in t]
        s.stat = dict(
            border=n,
            rim=len(ri),
            inner=len(I),
            parts=sum(len(p.v) for p in s.parts),
            all=len(v),
            z=round(z, 1),
            miss=len(miss),
        )
        return Mesh(v, i + j, np.array(nn))

    def raise_up(s, v, i, A, n, mid):
        """lifts the points where the flat triangles between them would let the skin through, and a little everywhere, as flat pieces lie lower than the round surface"""
        E = {
            (min(a, b), max(a, b)) for t in i for a, b in ((t[0], t[1]), (t[1], t[2]), (t[2], t[0]))
        }
        o = [SKULL.out(d * DG, Y(min(max(h, 20), 98))) for d, h in A]
        S = []
        for a, b in E:
            d, h = mid(a, b)
            h = r2h((h2r(A[a][1]) + h2r(A[b][1])) / 2)
            u = SKULL.out(d * DG, Y(min(max(h, 8), 98)))
            S.append(
                ((a, b), SKULL.point(d * DG, Y(max(h, 4))), u, 0.45 if a < n and b < n else 0.8)
            )
        G = {tuple(sorted(t)): t for t in i}
        S += [(t, None, None, 0.8) for t in G]
        for q, (t, p, u, g) in enumerate(S):
            if p is None:
                w = np.mean([flat2(*A[k]) for k in t], 0)
                d = math.degrees(math.atan2(*w))
                r = np.linalg.norm(w)
                h = r2h(2 * R0 * math.atan(r / 48) if r < 48 else QR + R0 * math.log(r / 48))
                S[q] = (
                    t,
                    SKULL.point(d * DG, Y(max(min(h, 99), 4))),
                    SKULL.out(d * DG, Y(min(max(h, 8), 98))),
                    g,
                )
        for go in range(6):
            up = np.zeros(len(v))
            for t, p, u, g in S:
                c = (np.mean([v[k] for k in t], 0) - p) @ u
                thin = [
                    k < n
                    and (abs(A[k][0]) > s.bare or s.tuck is not None and s.tuck(*A[k]) is not None)
                    for k in t
                ]
                if all(k < n for k in t) and any(thin):
                    continue
                if c < g * (0.6 if any(thin) else 1) and max(A[k][1] for k in t) > 12:
                    for k, q in zip(t, thin):
                        up[k] = max(
                            up[k], 0 if q else (g - c) * (0.7 if k >= n or max(t) < n else 0.35)
                        )
            if up.max() < 0.05:
                break
            for k in range(len(v)):
                v[k] = v[k] + o[k] * min(up[k], 1.2)

    def mesh(s, limit=250):
        if s.done is None:
            m = s.cap(min(limit, s.most) - sum(len(p.v) for p in s.parts))
            for q in s.parts:
                m = m + q
            s.done = m
        return s.done

    def under_hat(s):
        h = Do.__new__(Do)
        h.__dict__.update(s.__dict__)
        h.done = None
        h.press = True
        h.lumps = [q for q in s.lumps if q[0][1] < Y(70)]
        h.p = (min(s.p[0], 1.2) if not isinstance(s.p[0], (list, tuple)) else 1.2,) + s.p[1:]
        h.parts = [p for p in s.parts if p.v[:, 1].max() < Y(80)]
        h.extras = []
        return h


def yy(*p):
    return [(x, Y(h), z) for x, h, z in p]


def roll(path, radii, rings=5, n=6, flat=1.0, up=None, turn=0.5):
    """a closed strand along points in space (x, height, z), round and smooth. flat: squeezed in the direction up (or, without it, away from the middle). radii: [(place from 0 to 1, radius), ...]; may be 0 at the ends"""
    P = np.array(yy(*path), float)
    l = np.r_[0, np.cumsum(np.linalg.norm(np.diff(P, axis=0), axis=1))]
    l /= l[-1]
    T = np.zeros_like(P)
    T[1:-1] = (P[2:] - P[:-2]) / (l[2:] - l[:-2])[:, None]
    two = len(P) < 3
    T[0] = P[1] - P[0] if two else 2 * (P[1] - P[0]) / (l[1] - l[0]) - T[1]
    T[-1] = P[-1] - P[-2] if two else 2 * (P[-1] - P[-2]) / (l[-1] - l[-2]) - T[-2]

    def pos(t):
        k = min(max(int(np.searchsorted(l, t, "right")) - 1, 0), len(l) - 2)
        w = l[k + 1] - l[k]
        t = (t - l[k]) / w
        return (
            P[k] * (2 * t**3 - 3 * t * t + 1)
            + w * T[k] * (t**3 - 2 * t * t + t)
            + P[k + 1] * (3 * t * t - 2 * t**3)
            + w * T[k + 1] * (t**3 - t * t)
        )

    ts = np.linspace(0, 1, rings) if isinstance(rings, int) else rings
    v = []
    idx = []
    i = []
    for t in ts:
        p = pos(t)
        r = float(pchip([a for a, _ in radii], [b for _, b in radii], t))
        g = unit(pos(min(t + 0.02, 1)) - pos(max(t - 0.02, 0)))
        o = np.array(up, float) if up is not None else np.array([p[0], 0, p[2]])
        o = unit(o - g * (o @ g))
        b = np.cross(g, o)
        if r < 0.05:
            idx.append([len(v)] * n)
            v.append(p)
            continue
        idx.append(list(range(len(v), len(v) + n)))
        for q in range(n):
            a = 2 * math.pi * (q + turn) / n
            v.append(p + r * (b * math.cos(a) + o * flat * math.sin(a)))
    for a, b in zip(idx, idx[1:]):
        for q in range(n):
            w = (q + 1) % n
            i += [t for t in ((a[q], a[w], b[w]), (a[q], b[w], b[q])) if len(set(t)) == 3]
    m = Mesh(v, i)
    return (
        m
        if sum(np.dot(m.v[a], np.cross(m.v[b], m.v[c])) for a, b, c in m.i) > 0
        else Mesh(v, [(a, c, b) for a, b, c in i])
    )


def dome(c, r, axis, n=9, rings=(38, 76, 118), sq=(1, 1, 1)):
    """a ball of hair at (x, height, z) that is open where it sits in the head; axis: the direction in which it looks"""
    c = np.array(yy(c)[0])
    a = unit(np.array(axis, float))
    b = unit(np.cross(a, [0, 1.0, 0.01]))
    e = np.cross(b, a)
    u = [a]
    i = []
    s = r * np.array(sq) * [1, 1 / TALL, 1]
    for k, w in enumerate(rings):
        u += [
            a * math.cos(w * DG) + math.sin(w * DG) * (b * math.sin(t) + e * math.cos(t))
            for t in (np.arange(n) + 0.5 * (k % 2)) * 2 * math.pi / n
        ]
    for q in range(n):
        w = (q + 1) % n
        i.append((0, 1 + w, 1 + q))
        for k in range(len(rings) - 1):
            A, B = 1 + k * n, 1 + k * n + n
            i += (
                [(A + q, A + w, B + q), (A + w, B + w, B + q)]
                if k % 2
                else [(A + q, A + w, B + w), (A + q, B + w, B + q)]
            )
    u = np.array(u)
    f = i[0]
    o = np.cross(u[f[1]] - u[f[0]], u[f[2]] - u[f[0]]) @ a
    return Mesh(
        c + u * s, i if o > 0 else [(x, z, y) for x, y, z in i], np.array([unit(q / s) for q in u])
    )


def crest(
    h,
    a=(-46, -23, 0, 23, 46),
    L=(31, 29.4, 28.4, 29.4, 31),
    deep=0.8,
    low=42,
    mid=((66, 12, 5),),
    z=-31,
    root=88,
    by=55,
    end=0.7,
):
    """hair combed up the back that leaves the head as one broad fan, with an even row of points that lean back. a: their directions, L: how far they reach from the height by, deep: how far the gaps between them, mid: rows below them: (height, half width, how far it stands off), end: where the fan ends beside the outermost points"""
    P = lambda x, q, t: SKULL.point(math.pi - X(x, q) * DG, Y(q), t)
    L = L if isinstance(L, (list, tuple)) else [L] * len(a)
    T = []
    y0 = Y(by)
    g = (a[1] - a[0]) / 2
    tip = lambda w, l, z: np.array(
        [l * math.sin(w * DG), y0 + l * math.cos(w * DG), z + abs(w) * 0.1]
    )
    T = [tip(a[0] - g * 1.1, L[0] * end, z + 9)]
    for k, (d, l) in enumerate(zip(a, L)):
        T += [
            tip(d, l, z),
            (
                tip(d + g, (l + L[k + 1]) / 2 * deep, z - 1)
                if k < len(a) - 1
                else tip(d + g * 1.1, l * end, z + 9)
            ),
        ]
    M = [
        P(x * w, q, t)
        for q, w, o in mid
        for x, t in ((-1.5, 0.2), (-0.75, o - 1), (0, o + 1), (0.75, o - 1), (1.5, 0.2))
    ]
    R = [P(x * 5, low, t) for x, t in ((-1, 0.4), (0, 1.5), (1, 0.4))]
    c = len(M)
    N = [P(x * 14, q, 0.5) for x, q in ((-1, root - 12), (-0.4, root), (0.4, root), (1, root - 12))]
    f = lambda q, o: list(range(o, o + len(q)))
    r, t, n = f(R, 0), f(T, 3 + c), f(N, 3 + c + len(T))
    ms = [list(range(3 + k, 8 + k)) for k in range(0, c, 5)]
    m = ms[-1]
    k = lambda q: list(np.linspace(0, 1, len(q)))
    i = (
        sum([sew(x, y, k(x), k(y)) for x, y in zip([r] + ms, ms + [t])], [])
        + sew(t, n, k(t), k(n))
        + [(m[0], t[0], n[0]), (t[-1], m[-1], n[-1])]
    )
    o = Mesh(R + M + T + N, i)
    if sum(np.dot(o.v[a], np.cross(o.v[b], o.v[c])) for a, b, c in o.i) < 0:
        o = Mesh(o.v, [(a, c, b) for a, b, c in i])
    for q in t:
        o.n[q] = unit(np.array([o.v[q][0] * 0.03, 0.8, -0.45]))
    for q, k in ((m[0], -1), (m[-1], 1), (t[0], -1), (t[-1], 1)):
        o.n[q] = unit(np.array([k, 0.3 if q in m else 0.7, -0.6]))
    for q in n:
        o.n[q] = unit(np.array([0, 0.8, 0.6]))
    return h.add(o)


def strung(chain, end, n=4):
    """thick knots one below the other, clearly pinched in between: a braid. chain: (x, height, z, half width) from the top; end: the tip. The first ring sits inside the head and is open, so the braid grows out of the hair without a gap"""
    R = [(*chain[0], 0)]
    for a, b in zip(chain, chain[1:]):
        if a is not chain[0]:
            R.append(
                ((a[0] + b[0]) / 2, (a[1] + b[1]) / 2, (a[2] + b[2]) / 2, min(a[3], b[3]) * 0.4, 0)
            )
        R.append((*b, 0))
    v = [
        (x + r * math.sin(q), Y(h), z + r * math.cos(q))
        for x, h, z, r, _ in R
        for q in np.arange(n) * 2 * math.pi / n
    ] + yy(end)
    e = len(v) - 1
    i = [(e, e - n + (q + 1) % n, e - n + q) for q in range(n)]
    for k in range(len(R) - 1):
        for q in range(n):
            a, b = k * n + q, k * n + (q + 1) % n
            i += [(a, a + n, b), (b, a + n, b + n)]
    return Mesh(v, i)


def tied(
    h, path, radii, rings, n=7, flat=1.0, up=(0, 0, 1), at=0.4, wide=3.0, more=0.8, thick=0.68
):
    """a tail with a hair tie around it, at the place at between its first ring (inside the head) and its second"""
    m = roll(path, radii, rings, n, flat, up)
    a, b = m.v[:n], m.v[n : 2 * n]
    p, q = a.mean(0), b.mean(0)
    r = (
        np.linalg.norm(a - p, axis=1).max() * (1 - at)
        + np.linalg.norm(b - q, axis=1).max() * at
        + more
    )
    c = p * (1 - at) + q * at
    g = unit(q - p) * wide / 2
    o = lambda v: (v[0], (v[1] - 2) / 0.48, v[2])
    h.extra(
        roll(
            [o(c - g * 1.5), o(c), o(c + g * 1.5)],
            [(0, r * thick), (0.2, r), (0.8, r), (1, r * thick)],
            [0, 0.2, 0.8, 1],
            10,
            1,
            up,
        )
    )
    return h.add(m)


def sides(h, f):
    for s in (-1, 1):
        f(h, s)
    return h


def swept(px=9, ph=85, lx=-21.5, lh=57, bow=0, right=62):
    """a fringe from the parting at (px, ph) down to the left"""
    m = lambda t, b: (lx + (px - lx) * t, lh + (ph - lh) * t - b)
    return F(
        m(0, 0),
        m(0.2, 2.2 + bow),
        m(0.45, 3 + bow),
        m(0.72, 2 + bow),
        (px, ph, 1),
        (px + (20 - px) * 0.45, ph - 7),
        (20, 67),
        (21.6, right),
    )


def parting(px, ph, deep=2.0):
    return [([(X(px, ph) + 1, min(ph + 4, 97)), (X(px, ph) * 0.8, 97)], deep, 2.6)]


def bangs(h=61, x=17, gap=7, mid=0, end=62):
    return F(
        (0, h + mid), (x * 0.55, h + mid * 0.7), (x, h, 1), (x + 0.7, h + gap, 1), (x + 2, end, 1)
    )


REAR = [(108, 40), (127, 23), (152, 12.5), (180, 8.5)]  # the border of short hair behind the ears
EVEN = [(d * s, h) for d, h in ((97, 63), (114, 53), (133, 37), (155, 27)) for s in (-1, 1)] + [
    (180, 23)
]  # points that keep it smooth there


def whole(front, side, left=None):
    return mir(left or side) + front + side if front[0][0] < -1 else front + side
