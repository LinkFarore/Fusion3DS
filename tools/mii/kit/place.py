# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.
"""Puts parts together: from the way they are drawn to the finished head."""

from solid import *

NOSE = 1.35  # noses and their lines are this much bigger than drawn
NOSE_Y = 26.0  # the middle of a nose of usual height is 1.5 below this
GLASSES = 1.1


def up(y):
    return 2 + (y - 2) * TALL


def tall(m, long=1.0):
    T = TALL * long
    q = Mesh.__new__(Mesh)
    q.v = m.v * [1, T, 1] + [0, 2 - 2 * T, 0]
    q.i = m.i
    n = m.n / [1, T, 1]
    l = np.linalg.norm(n, axis=1, keepdims=True)
    l[l < 1e-9] = 1
    q.n = n / l
    for k in "td":
        if hasattr(m, k):
            setattr(q, k, getattr(m, k))
    return q


def big(m, k):
    q = Mesh.__new__(Mesh)
    q.v = m.v * k
    q.i = m.i
    q.n = m.n
    if hasattr(m, "t"):
        q.t = m.t
    return q


def head(h):
    return tall(head_mesh(h), h.long)


def painted(h):
    return tall(mask_mesh(h), h.long)


def inside(m, force=False):
    """Hair seen from the inside: the drawings mark it by triangles that exist both ways round. Here it gets points of its own that look away from the light, or games show it brighter than the outside.
    What nobody sees (above the ears in front) is left out, and as it is dark and even, it gets by with few points.
    """
    I = np.asarray(m.i)
    key = {}
    for k, t in enumerate(I):
        key.setdefault(tuple(sorted(t)), []).append(k)
    fn = np.cross(m.v[I[:, 1]] - m.v[I[:, 0]], m.v[I[:, 2]] - m.v[I[:, 0]])
    agree = (fn * m.n[I].sum(1)).sum(1)
    drop = set()
    T = []
    for ks in key.values():
        if len(ks) < 2:
            continue
        k = min(ks, key=lambda q: agree[q])
        drop.add(k)
        t = I[k]
        h = (m.v[t, 1] - 2) / 0.48
        if h.min() < 56 and not (h.min() > 46 and m.v[t, 2].mean() > 10):
            T.append(tuple(t))
    q = Mesh.__new__(Mesh)
    q.i = np.array([t for k, t in enumerate(I) if k not in drop]).reshape(-1, 3)
    q.v, q.n = m.v, m.n
    if not T:
        return q
    V = m.v
    n0 = m.n * [1, 0, 1]
    T = set(T)
    nb = {}
    for t in T:
        for a in t:
            nb.setdefault(a, set()).add(t)
    area = lambda t: np.cross(V[t[1]] - V[t[0]], V[t[2]] - V[t[0]])

    def border(a):
        c = {}
        for t in nb[a]:
            for b in t:
                if b != a:
                    c[b] = c.get(b, 0) + 1
        return [b for b, x in c.items() if x == 1], list(c)

    for a in sorted(
        nb, key=lambda a: -V[a][1]
    ):  # points inside the sheet, and those of its upper end, are merged into a neighbour
        e, near = border(a)
        if e and V[a][1] < Y(44):  # the lower end keeps its shape
            if len(e) != 2:
                continue
            p, r = V[e[0]], V[e[1]]
            g = (r - p) / max(np.linalg.norm(r - p), 1e-6)
            if np.linalg.norm((V[a] - p) - g * ((V[a] - p) @ g)) > 0.25 + force * 0.35:
                continue
        if len(e) not in (0, 2):
            continue
        best = None
        for b in e or near:
            new = [tuple(b if x == a else x for x in t) for t in nb[a] if b not in t]
            if any(set(t) in [set(x) for x in nb[b]] for t in new):
                continue
            old = [t for t in nb[a] if b not in t]
            ok = all(
                (area(x) @ area(y)) > 0.25 * np.linalg.norm(area(x)) * np.linalg.norm(area(y))
                for x, y in zip(new, old)
            )
            c = np.linalg.norm(V[a] - V[b])
            if ok and (best is None or c < best[0]):
                best = (c, b, new)
        if best:
            for t in list(nb[a]):
                for x in t:
                    nb[x].discard(t)
            for t in best[2]:
                for x in t:
                    nb[x].add(t)
            nb[a] = set()
    T = sorted({t for s_ in nb.values() for t in s_}, key=lambda t: max(V[a][1] for a in t))
    rest = []
    while force and len({a for t in T for a in t}) > 256 - len(V):
        rest.append(T.pop())  # no room left: these share the points of the outside
    if not T:
        q.i = np.vstack([q.i, rest])
        return q
    use = sorted({a for t in T for a in t})
    at = {a: len(V) + k for k, a in enumerate(use)}
    w = -n0[use]
    l = np.linalg.norm(w, axis=1, keepdims=True)
    l[l < 1e-6] = 1
    w = w / l * 0.84 + [0, -0.54, 0]
    w /= np.linalg.norm(w, axis=1, keepdims=True)
    q.i = np.vstack([q.i, [[at[a] for a in t] for t in T]] + ([rest] if rest else []))
    q.v = np.vstack([V, V[use]])
    q.n = np.vstack([m.n, w])
    return q


def fitted(make):
    """the hair with its inside, with as many points as a game takes. make: draws it with at most so many points"""
    m = None
    for l in (250, 240, 230, 220, 210, 200, 190, 180, 170):
        try:
            m = make(l)
        except ValueError:
            if m is None:
                raise
            break
        q = inside(m)
        if len(q.v) <= 256:
            return q
    try:
        return inside(make(236), True)
    except ValueError:
        return inside(make(250), True)


def hair(h):
    def make(l):
        h.done = None
        m = h.mesh(l)
        h.done = None
        return m

    if not hasattr(h, "fit"):
        h.fit = tall(fitted(make))
    return h.fit


def hat_hair(h):
    def make(l):
        try:
            u = h.under_hat(l)
        except TypeError:
            u = h.under_hat()
        return u.mesh(l)

    if not hasattr(h, "hatfit"):
        h.hatfit = tall(fitted(make))
    return h.hatfit


def extras(h):
    return [tall(q) for q in h.extras]


def nose_y(h):
    return NOSE_Y + h.up_face()


def nose_front(h):
    return h.section(2 + (nose_y(h) - 1.5 - 2) / (TALL * h.long))[1]


def anchors(h):
    """hair, nose, beard"""
    return (
        (0, up(26.0) + h.up_hair(), 0),
        (0, nose_y(h), nose_front(h)),
        (0, up(12.0), h.point(0, 12)[2]),
    )
