# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.
"""Makes the drawn models small: leaves out what nobody can see, and points that change little."""

import ctypes
import math
import os
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE + "/../kit"]

import place
from solid import *

L = ctypes.CDLL(HERE + "/libslim.so")
P = lambda a, t: a.ctypes.data_as(ctypes.POINTER(t))


def pack(m):
    return np.ascontiguousarray(np.hstack([np.round(m.v * 256) / 256 + 0.0, m.n]).astype("f4"))


def seen(m, hide=None, views=120, size=320, low=-0.6):
    """for each triangle: how many pixels of its front and its back are seen from all sides"""
    v = pack(m)
    i = np.asarray(m.i)
    k = 0
    if hide is not None:
        k = len(hide.i)
        i = np.vstack([hide.i + 0, i + len(hide.v)])
        v = np.vstack([pack(hide), v])
    v = np.ascontiguousarray(v)
    i = np.ascontiguousarray(i.astype("u4"))
    f = np.zeros(len(m.i), "i4")
    b = f.copy()
    L.seen(
        P(v, ctypes.c_float),
        P(i, ctypes.c_uint),
        len(i),
        k,
        views,
        size,
        ctypes.c_float(low),
        P(f, ctypes.c_int),
        P(b, ctypes.c_int),
    )
    return f, b


def fewer(m, error, nw=0.6, lock=None, target=0, tint=3.0):
    v = pack(m)
    i = np.ascontiguousarray(np.asarray(m.i).astype("u4"))
    o = np.zeros(i.size, "u4")
    g = ctypes.c_float()
    a = np.asarray(m.n, float)
    w = [nw] * 3
    if hasattr(m, "d"):
        a = np.c_[a, m.d]
        w.append(tint)
    a = np.ascontiguousarray(a.astype("f4"))
    w = np.array(w, "f4")
    l = None if lock is None else P(np.ascontiguousarray(lock.astype("u1")), ctypes.c_ubyte)
    n = L.slim(
        P(v, ctypes.c_float),
        len(v),
        P(a, ctypes.c_float),
        a.shape[1],
        P(w, ctypes.c_float),
        P(i, ctypes.c_uint),
        i.size,
        P(o, ctypes.c_uint),
        ctypes.c_float(error),
        l,
        target,
        ctypes.byref(g),
    )
    return only(m, o[:n].reshape(-1, 3).astype(int))


def only(m, i):
    """m with these triangles, and only the points they need"""
    u, k = np.unique(np.asarray(i).reshape(-1), return_inverse=True)
    q = Mesh.__new__(Mesh)
    q.v = m.v[u]
    q.n = m.n[u]
    q.i = k.reshape(-1, 3)
    for a in "td":
        if hasattr(m, a):
            setattr(q, a, getattr(m, a)[u])
    return q


def joined(m):
    """points that are the same become one"""
    key = np.round(
        np.hstack(
            [m.v * 64, m.n * 32]
            + ([m.t * 512] if hasattr(m, "t") else [])
            + ([m.d[:, None] * 64] if hasattr(m, "d") else [])
        ),
        0,
    )
    _, first, inv = np.unique(key, axis=0, return_index=True, return_inverse=True)
    inv = inv.reshape(-1)
    q = only(m, first[inv[np.asarray(m.i)]])
    i = q.i
    q.i = i[(i[:, 0] != i[:, 1]) & (i[:, 1] != i[:, 2]) & (i[:, 0] != i[:, 2])]
    return q


def outside(m):
    """without the triangles that were drawn a second time the other way round"""
    I = np.asarray(m.i)
    key = {}
    for k, t in enumerate(I):
        key.setdefault(tuple(sorted(t)), []).append(k)
    fn = np.cross(m.v[I[:, 1]] - m.v[I[:, 0]], m.v[I[:, 2]] - m.v[I[:, 0]])
    agree = (fn * m.n[I].sum(1)).sum(1)
    return only(m, I[sorted(max(ks, key=lambda q: agree[q]) for ks in key.values())])


def _hide():
    m = head_mesh(SKULL)
    q = Mesh.__new__(Mesh)
    q.v = m.v.copy()
    q.i = m.i
    q.n = m.n
    c = np.array([0, 30.0, 0])
    low = np.clip((24 - q.v[:, 1]) / 14, 0, 1)[:, None]
    q.v = c + (q.v - c) * 0.965
    q.v[:, [0, 2]] *= 1 - 0.15 * low
    return q


HIDE = _hide()


def size(m, t=False):
    return 8 + len(m.v) * (12 + 4 * t) + 4 + len(m.i) * 3 + 72


def base(m, hat=False, hide=None):
    """the outside of a drawn hairstyle as far as anybody can see it; hats cover the crown"""
    q = joined(outside(m))
    if hat:
        q = only(q, q.i[(q.v[q.i][:, :, 1].min(1) < Y(72))])
    f, b = seen(q, hide or HIDE)
    if not (f > 2).any():
        return None
    q = only(q, q.i[f > 2])
    d, n, _ = away(q.v)
    k = (d < -0.05) & (d > -1.4) & (q.v[:, 1] > Y(6))
    q.v = q.v.copy()
    q.v[k] -= n[k] * (1.4 + d[k])[:, None] * 0.9
    return q  # what ends in the skin ends deep enough in it: no gap, also on a slimmer head


def hairline(b, tol):
    """points of the edges of the hair that have to stay, so that the edge moves no more than tol"""
    p, w = np.unique(np.round(b.v * 256), axis=0, return_inverse=True)
    w = w.reshape(-1)
    p = p / 256.0
    T = w[b.i]
    E = {}
    for t, o in zip(T, b.i):
        for k in range(3):
            x, y = t[k], t[k - 1]
            E.setdefault((min(x, y), max(x, y)), []).append(
                (o[k], o[k - 1]) if x < y else (o[k - 1], o[k])
            )
    hard = [
        e
        for e, u in E.items()
        if len(u) == 1
        or any(
            (b.n[a[0]] @ b.n[u[0][0]] < 0.75) or (b.n[a[1]] @ b.n[u[0][1]] < 0.75) for a in u[1:]
        )
    ]
    nb = {}
    for x, y in hard:
        nb.setdefault(x, []).append(y)
        nb.setdefault(y, []).append(x)
    keep = {x for x, q in nb.items() if len(q) != 2}
    done = set()

    def thin(c):
        if len(c) < 3:
            return
        a, z = p[c[0]], p[c[-1]]
        g = z - a
        l = g @ g
        m = p[c[1:-1]] - a
        t = np.clip(m @ g / l, 0, 1) if l > 1e-9 else np.zeros(len(m))
        d = np.linalg.norm(m - t[:, None] * g, axis=1)
        k = int(d.argmax())
        if d[k] > tol:
            keep.add(c[k + 1])
            thin(c[: k + 2])
            thin(c[k + 1 :])

    def chain(x, y):
        c = [x, y]
        done.add((x, y))
        done.add((y, x))
        while len(nb[c[-1]]) == 2 and c[-1] != x:
            z = [v for v in nb[c[-1]] if v != c[-2]]
            if not z:
                break
            done.add((c[-1], z[0]))
            done.add((z[0], c[-1]))
            c.append(z[0])
        return c

    for x in list(keep):
        for y in nb[x]:
            if (x, y) not in done:
                thin(chain(x, y))
    for x in nb:  # closed lines
        for y in nb[x]:
            if (x, y) not in done:
                c = chain(x, y)
                keep.add(x)
                q = np.linalg.norm(p[c] - p[x], axis=1).argmax()
                keep.add(c[q])
                thin(c[: q + 1])
                thin(c[q:])
    l = np.zeros(len(p), bool)
    l[list(keep)] = True
    return l[w]


def groups(m):
    """triangles that hang together, by the places of their points"""
    _, w = np.unique(np.round(m.v * 64), axis=0, return_inverse=True)
    w = w.reshape(-1)
    f = np.arange(w.max() + 1)

    def root(a):
        while f[a] != a:
            f[a] = f[f[a]]
            a = f[a]
        return a

    for a, b, c in w[m.i]:
        f[root(a)] = root(b)
        f[root(b)] = root(c)
    g = np.array([root(a) for a in w[m.i[:, 0]]])
    return [np.nonzero(g == k)[0] for k in np.unique(g)]


def joint(ms):
    q = Mesh.__new__(Mesh)
    o = np.cumsum([0] + [len(m.v) for m in ms])
    q.v = np.vstack([m.v for m in ms])
    q.n = np.vstack([m.n for m in ms])
    q.i = np.vstack([m.i + k for m, k in zip(ms, o)])
    return q


def away(p, v=None, i=None):
    """how far these places are from the head (or another model), the direction away from it, and the nearest place on it"""
    if v is None:
        v, i = _S[0], _SI
    p = np.ascontiguousarray(np.asarray(p).astype("f4"))
    d = np.zeros(len(p), "f4")
    n = np.zeros((len(p), 3), "f4")
    c = n.copy()
    L.away(
        P(v, ctypes.c_float),
        P(i, ctypes.c_uint),
        len(i),
        P(p, ctypes.c_float),
        len(p),
        P(d, ctypes.c_float),
        P(n, ctypes.c_float),
        P(c, ctypes.c_float),
    )
    return d.astype(float), n.astype(float), c


SPOTS = np.array(
    [
        (a / 8, b / 8, 1 - (a + b) / 8)
        for a in range(9)
        for b in range(9 - a)
        if max(a, b, 8 - a - b) < 8
    ]
)


def clear(q, b, gap=0.25):
    """pushes points outwards where the middle of a triangle has sunk into the head, although the drawing (b) does not at this place"""
    q.v = q.v.copy()
    _, same = np.unique(np.round(q.v * 64), axis=0, return_inverse=True)
    same = same.reshape(-1)
    d0 = away(q.v)[0]
    free = d0 > -0.1
    if not free.any():
        return q
    near = np.nonzero(d0[q.i].max(1) < 9)[0]
    if not len(near):
        return q
    B = pack(b), np.ascontiguousarray(np.asarray(b.i).astype("u4"))
    S = len(SPOTS)
    for _ in range(4):
        p = np.einsum("sc,tcx->tsx", SPOTS, q.v[q.i[near]]).reshape(-1, 3)
        d, n, _c = away(p)
        if _ == 0:
            want = np.minimum(gap, away(away(p, *B)[2])[0])
        low = want - d
        bad = (low > 0.03) & (want > -0.05)
        if not bad.any():
            break
        push = np.zeros(len(q.v))
        way = np.zeros((len(q.v), 3))
        for j in np.nonzero(bad)[0]:
            for a in q.i[near[j // S]]:
                if free[a] and low[j] > push[a]:
                    push[a] = low[j]
                    way[a] = n[j]
        for g in np.unique(same[push > 0]):
            m = np.nonzero(same == g)[0]
            k = m[push[m].argmax()]
            push[m] = push[k]
            way[m] = way[k]
        q.v += way * np.minimum(push, 1.2)[:, None]
    return q


def small(b, error, nw=0.3, need=10, parts=None, inner=1.6, hide=None, line=None):
    """b with fewer points, and with an inside of its own where one can look into the hair"""
    g = []
    for k in groups(b):
        m = only(b, b.i[k])
        e = np.ptp(m.v, axis=0).max()
        m = fewer(
            m, error * np.clip(e / 40, 0.3, 1), nw, hairline(m, line) if line and e > 20 else None
        )
        if len(m.i):
            g.append(m)
    q = clear(joint(g), b)
    hide = hide or HIDE
    f, k = seen(q, hide)
    q = only(q, q.i[f > 0])
    f, k = seen(q, hide)
    back = q.i[k > need]
    o = len(q.v)
    if len(back):
        w = only(q, back[:, ::-1])
        w = fewer(w, error * inner, 0.0)
        if len(w.i):
            n = -w.n * [1, 0, 1]
            l = np.linalg.norm(n, axis=1, keepdims=True)
            l[l < 1e-6] = 1
            n = n / l * 0.84 + [0, -0.54, 0]
            w.n = n / np.linalg.norm(n, axis=1, keepdims=True)
            q = joint([q, w])
    if parts is not None:
        parts += [o, len(q.v) - o]
    q.outer = int(o)
    return q


def _dirs():
    d = []
    for a, up in [
        (0, 5),
        (0, 30),
        (25, 0),
        (-25, 0),
        (50, 10),
        (-50, 10),
        (90, 5),
        (-90, 5),
        (135, 10),
        (-135, 10),
        (180, 5),
        (180, 35),
        (0, -20),
        (70, 40),
        (-70, 40),
    ]:
        a, up = rad(a), rad(up)
        d.append((math.sin(a) * math.cos(up), math.sin(up), math.cos(a) * math.cos(up)))
    return np.ascontiguousarray(np.array(d, "f4")), np.array(
        [2, 1.5, 2, 2, 1.5, 1.5, 1, 1, 0.7, 0.7, 0.8, 0.6, 0.7, 0.7, 0.7]
    )


DIRS, WEIGHT = _dirs()
PX = 240
_H = head_mesh(SKULL)
_S = [np.vstack([pack(_H)]), np.asarray(_H.i)]
_SI = np.ascontiguousarray(_S[1].astype("u4"))
_T = []  # _T: the head as it is in the file


def pictures(m, outer=None):
    H = _S if outer is None or not _T else _T
    v = np.ascontiguousarray(np.vstack([H[0], pack(m)]))
    i = np.vstack([H[1], np.asarray(m.i) + len(H[0])])
    k = np.ones(len(i), "u1")
    k[: len(H[1])] = 4
    if outer is not None:
        k[len(H[1]) :][np.asarray(m.i).max(1) >= outer] = 2
    i = np.ascontiguousarray(i.astype("u4"))
    w = np.zeros((len(DIRS), PX, PX), "u1")
    n = np.zeros((len(DIRS), PX, PX, 3), "f4")
    L.look(
        P(v, ctypes.c_float),
        P(i, ctypes.c_uint),
        len(i),
        P(k, ctypes.c_ubyte),
        P(DIRS, ctypes.c_float),
        len(DIRS),
        PX,
        P(w, ctypes.c_ubyte),
        P(n, ctypes.c_float),
    )
    w[w == 3] = 2
    return w, n


def difference(a, b, hat=False):
    """how different two looks are, in square units of wrong picture, on average over the sides"""
    (w, n), (x, o) = a, b
    d = (w != x) * np.where(
        (w == 2) & (x == 1) | (x == 2) & (w == 1), 0.6, np.where((w == 2) | (x == 2), 2.5, 1.0)
    ) + ((w == x) & (w == 1)) * np.minimum(np.linalg.norm(n - o, axis=3), 1) * 0.35
    deep = w > 0
    for _ in range(3):
        deep[:, 1:-1, 1:-1] = (
            deep[:, 1:-1, 1:-1]
            & deep[:, :-2, 1:-1]
            & deep[:, 2:, 1:-1]
            & deep[:, 1:-1, :-2]
            & deep[:, 1:-1, 2:]
        )
    d += deep * (x == 0) * 8.0  # a hole where the background shines through
    skin = (w == 4) & (x == 1) | (w == 1) & (x == 4)
    d[0] += skin[0] * 1.0
    d[2] += skin[2] * 1.0
    d[3] += skin[3] * 1.0  # the hairline around the face
    return float((d.sum((1, 2)) * WEIGHT).sum() / WEIGHT.sum() * (120 / PX) ** 2)


def both_sides(m, most, nw, lift=0.0):
    """a head that is the same on both sides, with as many points as go into so many bytes"""
    i = np.asarray(m.i)
    h = only(m, i[m.v[i][:, :, 0].min(1) > -1e-3])
    h.v = h.v.copy()
    h.v[np.abs(h.v[:, 0]) < 1e-3, 0] = 0
    h = joined(h)
    lo, hi, b = 0.01, 20.0, None
    for _ in range(18):
        e = (lo * hi) ** 0.5
        q = fewer(h, e, nw)
        r = Mesh.__new__(Mesh)
        r.v = q.v * [-1, 1, 1]
        r.n = q.n * [-1, 1, 1]
        r.i = q.i[:, ::-1]
        r.t = (
            (q.t * [-1, 1] if q.t[:, 0].min() <= 1e-6 else q.t * [-1, 1] + [1, 0])
            if hasattr(q, "t")
            else None
        )
        w = joint([q, r])
        w.t = np.vstack([q.t, r.t]) if hasattr(q, "t") else None
        if w.t is None:
            del w.t
        mid = np.abs(w.n[:, 0]) * (np.abs(w.v[:, 0]) < 1e-6) > 0
        w.n = w.n.copy()
        w.n[mid, 0] = 0
        w.n /= np.linalg.norm(w.n, axis=1, keepdims=True)
        w = joined(w)
        if 8 + len(w.v) * (16 if hasattr(w, "t") else 12) + 4 + 3 * len(w.i) <= most:
            b = w
            hi = e
        else:
            lo = e
    return b


def use_head(plan):
    """compare with a head as it will be in the file: with only the points that `plan` has"""
    k = Head()
    k.rows, k.cols = plan.rows, plan.cols
    h = head_mesh(k)
    _T[:] = [np.vstack([pack(h)]), np.asarray(h.i)]


def within(m, most, nw=0.2):
    """m with the smallest error that gives at most so many bytes"""
    m = joined(m)
    lo, hi, best = 0.02, 20.0, None
    for _ in range(16):
        e = (lo * hi) ** 0.5
        q = fewer(m, e, nw)
        s = 12 + len(q.v) * (16 if hasattr(q, "t") else 12) + 3 * len(q.i)
        if s <= most:
            best = q
            hi = e
        else:
            lo = e
    return best if best is not None else fewer(m, hi, nw)
