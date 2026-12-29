# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.

"""Small helpers to build low-poly models from code. y is up, +z is towards the first camera."""
import math
import numpy as np

V = lambda *a: np.array(a, dtype=float)


def norm(v):
    v = np.asarray(v, dtype=float)
    n = np.linalg.norm(v)
    return v / n if n > 0 else v


def rgb(text):
    text = text.lstrip('#')
    return np.array([int(text[i:i + 2], 16) for i in (0, 2, 4)], dtype=float) / 255


def mix(a, b, t):
    return np.asarray(a) * (1 - t) + np.asarray(b) * t


# --- matrices -------------------------------------------------------------------------------------
def T(x=0, y=0, z=0):
    m = np.eye(4)
    m[:3, 3] = (x, y, z)
    return m


def S(x, y=None, z=None):
    y = x if y is None else y
    z = x if z is None else z
    return np.diag([x, y, z, 1.0])


def R(axis, degrees):
    a = math.radians(degrees)
    c, s = math.cos(a), math.sin(a)
    m = np.eye(4)
    i, j = {'x': (1, 2), 'y': (2, 0), 'z': (0, 1)}[axis]
    m[i, i] = c
    m[j, j] = c
    m[i, j] = -s
    m[j, i] = s
    return m


def chain(*ms):
    r = np.eye(4)
    for m in ms:
        r = r @ m
    return r


# --- meshes ---------------------------------------------------------------------------------------
class Mesh:
    """Triangles with a position, a normal, a place in the texture and a color at each corner."""

    def __init__(self):
        self.pos, self.nrm, self.uv, self.col = [], [], [], []

    def __len__(self):
        return len(self.pos) // 3

    def tri(self, p, n, uv, c):
        for i in range(3):
            self.pos.append(np.asarray(p[i], float))
            self.nrm.append(np.asarray(n[i], float))
            self.uv.append(np.asarray(uv[i], float))
            self.col.append(np.asarray(c[i], float))

    def face(self, points, color, uv=None, scale=1.0, normals=None):
        """A flat face with any number of corners, as a fan. Without `uv`, the texture is laid on
        it with `scale` repeats for each unit, upright on walls."""
        p = [np.asarray(q, float) for q in points]
        n = norm(np.cross(p[1] - p[0], p[2] - p[0]))
        if len(p) > 3 and np.linalg.norm(n) == 0:
            n = norm(np.cross(p[2] - p[0], p[3] - p[0]))
        if uv is None:
            if abs(n[1]) > 0.98:
                side, up = V(1, 0, 0), V(0, 0, 1)
            else:
                side = norm(np.cross(V(0, 1, 0), n))
                up = np.cross(n, side)
            uv = [(np.dot(q, side) * scale, np.dot(q, up) * scale) for q in p]
        col = color if isinstance(color, (list, tuple)) else [color] * len(p)
        nn = normals if normals is not None else [n] * len(p)
        for i in range(1, len(p) - 1):
            k = (0, i, i + 1)
            self.tri([p[j] for j in k], [nn[j] for j in k], [uv[j] for j in k],
                     [col[j] for j in k])
        return self

    def add(self, other, m=None, tint=None):
        m = np.eye(4) if m is None else m
        linear = m[:3, :3]
        back = np.linalg.inv(linear).T
        flip = np.linalg.det(linear) < 0
        for i in range(0, len(other.pos), 3):
            order = (0, 2, 1) if flip else (0, 1, 2)
            self.tri([linear @ other.pos[i + k] + m[:3, 3] for k in order],
                     [norm(back @ other.nrm[i + k]) for k in order],
                     [other.uv[i + k] for k in order],
                     [other.col[i + k] * (1 if tint is None else tint) for k in order])
        return self

    def smooth(self, hard=180.0):
        """Normals from all faces around a corner that meet at less than `hard` degrees."""
        flat = []
        around = {}
        for i in range(0, len(self.pos), 3):
            a, b, c = self.pos[i:i + 3]
            n = np.cross(b - a, c - a)
            flat.append(n)
            for k in range(3):
                around.setdefault(tuple(np.round(self.pos[i + k], 4)), []).append(i // 3)
        limit = math.cos(math.radians(hard))
        for i in range(len(self.pos)):
            own = norm(flat[i // 3])
            total = np.zeros(3)
            for f in around[tuple(np.round(self.pos[i], 4))]:
                if np.dot(norm(flat[f]), own) >= limit - 1e-6:
                    total += flat[f]
            self.nrm[i] = norm(total)
        return self

    def paint(self, function):
        """Colors each corner with function(position, normal, color)."""
        self.col = [np.asarray(function(p, n, c), float)
                    for p, n, c in zip(self.pos, self.nrm, self.col)]
        return self

    def boxmap(self, scale):
        """Lays the texture on each face from the side that it faces most."""
        for i in range(0, len(self.pos), 3):
            a, b, c = self.pos[i:i + 3]
            n = np.abs(np.cross(b - a, c - a))
            axis = int(np.argmax(n))
            u, v = ((2, 1), (0, 2), (0, 1))[axis]
            for k in range(3):
                p = self.pos[i + k]
                self.uv[i + k] = V(p[u] * scale + axis * 0.37, p[v] * scale)
        return self

    def move(self, m):
        fresh = Mesh().add(self, m)
        self.pos, self.nrm, self.uv, self.col = fresh.pos, fresh.nrm, fresh.uv, fresh.col
        return self

    def bend(self, function):
        self.pos = [np.asarray(function(p), float) for p in self.pos]
        return self

    # How Fusion3DS will see it, see IsRound() in occlusion.cpp and Begin() in rounder.cpp
    def shared_order(self, follow):
        """Orders the triangles so that ones that follow each other share an edge, or never do."""
        count = len(self)
        keys = [frozenset(tuple(np.round(self.pos[i * 3 + k], 4)) for k in range(3))
                for i in range(count)]
        if follow:
            left = set(range(count))
            order = [0]
            left.discard(0)
            by_corner = {}
            for i, key in enumerate(keys):
                for corner in key:
                    by_corner.setdefault(corner, []).append(i)
            while left:
                last = keys[order[-1]]
                near = [j for corner in last for j in by_corner[corner]
                        if j in left and len(keys[j] & last) == 2]
                pick = min(near) if near else min(left)
                order.append(pick)
                left.discard(pick)
        else:
            half = max(count // 7, 1)
            order = sorted(range(count), key=lambda i: (i * 7 % max(count, 1), i)) if False else \
                [i for start in range(half) for i in range(start, count, half)]
        for name in ('pos', 'nrm', 'uv', 'col'):
            old = getattr(self, name)
            setattr(self, name, [old[i * 3 + k] for i in order for k in range(3)])
        return self

    def report(self):
        """The part of edges between triangles in one plane, and of neighbours in a row at an
        angle."""
        def normal(i):
            a, b, c = self.pos[i * 3:i * 3 + 3]
            return norm(np.cross(b - a, c - a))
        edges = {}
        for i in range(len(self)):
            keys = [tuple(np.round(self.pos[i * 3 + k], 4)) for k in range(3)]
            for k in range(3):
                edges.setdefault(frozenset((keys[k], keys[(k + 1) % 3])), []).append(i)
        inner = [e for e in edges.values() if len(e) == 2]
        even = sum(np.dot(normal(a), normal(b)) > 0.9994 for a, b in inner)
        known = bent = 0
        for i in range(len(self) - 1):
            a = {tuple(np.round(self.pos[i * 3 + k], 4)) for k in range(3)}
            b = {tuple(np.round(self.pos[i * 3 + 3 + k], 4)) for k in range(3)}
            if len(a & b) == 2:
                known += 1
                cosine = abs(np.dot(normal(i), normal(i + 1)))
                bent += 0.34 < cosine < 0.9925
        total = sum((np.cross(self.pos[i * 3 + 1] - self.pos[i * 3],
                              self.pos[i * 3 + 2] - self.pos[i * 3]) for i in range(len(self))),
                    np.zeros(3))
        area = sum(np.linalg.norm(np.cross(self.pos[i * 3 + 1] - self.pos[i * 3],
                                           self.pos[i * 3 + 2] - self.pos[i * 3]))
                   for i in range(len(self)))
        return dict(tris=len(self), even=even / max(len(inner), 1),
                    round=bent / known if known >= 4 else 0.0,
                    facing=np.linalg.norm(total) / area)


WHITE = V(1, 1, 1)


def box(x0, y0, z0, x1, y1, z1, color=WHITE, scale=1.0, taper=0.0, skip=''):
    """`taper` pulls the top in. `skip` leaves out sides: l r b t n(ear) f(ar)."""
    m = Mesh()
    t = taper
    a = [V(x0, y0, z1), V(x1, y0, z1), V(x1, y0, z0), V(x0, y0, z0)]
    b = [V(x0 + t, y1, z1 - t), V(x1 - t, y1, z1 - t), V(x1 - t, y1, z0 + t), V(x0 + t, y1, z0 + t)]
    sides = dict(n=(a[0], a[1], b[1], b[0]), r=(a[1], a[2], b[2], b[1]),
                 f=(a[2], a[3], b[3], b[2]), l=(a[3], a[0], b[0], b[3]),
                 t=(b[0], b[1], b[2], b[3]), b=(a[3], a[2], a[1], a[0]))
    for name, points in sides.items():
        if name not in skip:
            m.face(points, color, scale=scale)
    return m


def bar(a, b, width, height=None, color=WHITE, scale=1.0, up=(0, 1, 0)):
    """A beam from one point to another."""
    a, b = np.asarray(a, float), np.asarray(b, float)
    height = width if height is None else height
    way = norm(b - a)
    side = np.cross(way, up)
    if np.linalg.norm(side) < 1e-3:
        side = np.cross(way, (1, 0, 0))
    side = norm(side)
    top = np.cross(side, way)
    s, t = side * width / 2, top * height / 2
    c = [a - s - t, a + s - t, a + s + t, a - s + t]
    d = [q + (b - a) for q in c]
    m = Mesh()
    m.face(c, color, scale=scale)
    m.face((d[3], d[2], d[1], d[0]), color, scale=scale)
    length = np.linalg.norm(b - a)
    for i in range(4):
        j = (i + 1) % 4
        w = width if i % 2 == 0 else height
        m.face((c[j], c[i], d[i], d[j]), color,
               uv=[(0, 0), (w * scale, 0), (w * scale, length * scale), (0, length * scale)])
    return m


def lathe(rings, n, color=WHITE, smooth=True, twist=0.0, uv=(1.0, 1.0), start=0.0, capped=True,
          hard=60.0, half_turns=False):
    """Turns a line of (radius, y) or (radius, y, color) around the y axis."""
    m = Mesh()
    points = []
    for i, ring in enumerate(rings):
        r, y = ring[:2]
        offset = start + twist * i + (180.0 / n if half_turns and i % 2 else 0.0)
        points.append([V(r * math.sin(math.radians(offset + 360.0 * k / n)), y,
                         r * math.cos(math.radians(offset + 360.0 * k / n))) for k in range(n + 1)])
    length = 0.0
    for i in range(len(rings) - 1):
        c0 = rings[i][2] if len(rings[i]) > 2 else color
        c1 = rings[i + 1][2] if len(rings[i + 1]) > 2 else color
        r0, y0 = rings[i][:2]
        r1, y1 = rings[i + 1][:2]
        step = math.hypot(r1 - r0, y1 - y0)
        # A whole number of repeats, so that there is no seam
        around = max(round(2 * math.pi * max(ring[0] for ring in rings) * uv[0]), 1)
        own, other = (0.5 * (half_turns and j % 2) for j in (i, i + 1))
        for k in range(n):
            a, b = points[i][k], points[i][k + 1]
            c, d = points[i + 1][k + 1], points[i + 1][k]
            # Where each corner of this ring and the next one is on the way around
            ua, ub = (k + own) / n * around, (k + 1 + own) / n * around
            ud, uc = (k + other) / n * around, (k + 1 + other) / n * around
            va, vb = length * uv[1], (length + step) * uv[1]
            if half_turns and i % 2:
                quads = [((a, b, c), (ua, ub, uc), (va, va, vb), (c0, c0, c1)),
                         ((a, c, d), (ua, uc, ud), (va, vb, vb), (c0, c1, c1))]
            else:
                quads = [((a, b, d), (ua, ub, ud), (va, va, vb), (c0, c0, c1)),
                         ((b, c, d), (ub, uc, ud), (va, vb, vb), (c0, c1, c1))]
            for p, u, v, cc in quads:
                if np.linalg.norm(np.cross(p[1] - p[0], p[2] - p[0])) < 1e-9:
                    continue
                nn = norm(np.cross(p[1] - p[0], p[2] - p[0]))
                m.tri(p, [nn] * 3, list(zip(u, v)), cc)
        length += step
    if smooth:
        m.smooth(hard)
    if capped:
        for i, way in ((0, -1), (-1, 1)):
            if rings[i][0] > 1e-6:
                ring = points[i][:n]
                m.face(ring if way > 0 else ring[::-1],
                       rings[i][2] if len(rings[i]) > 2 else color, scale=uv[0])
    return m


def _ico(level, coarse=False):
    """`coarse` starts with 8 triangles in place of 20."""
    t = (1 + math.sqrt(5)) / 2
    verts = [norm(v) for v in [(-1, t, 0), (1, t, 0), (-1, -t, 0), (1, -t, 0), (0, -1, t), (0, 1, t),
                               (0, -1, -t), (0, 1, -t), (t, 0, -1), (t, 0, 1), (-t, 0, -1),
                               (-t, 0, 1)]]
    faces = [(0, 11, 5), (0, 5, 1), (0, 1, 7), (0, 7, 10), (0, 10, 11), (1, 5, 9), (5, 11, 4),
             (11, 10, 2), (10, 7, 6), (7, 1, 8), (3, 9, 4), (3, 4, 2), (3, 2, 6), (3, 6, 8),
             (3, 8, 9), (4, 9, 5), (2, 4, 11), (6, 2, 10), (8, 6, 7), (9, 8, 1)]
    if coarse:
        verts = [V(*v) for v in ((1, 0, 0), (-1, 0, 0), (0, 1, 0), (0, -1, 0), (0, 0, 1), (0, 0, -1))]
        faces = [(4, 0, 2), (4, 2, 1), (4, 1, 3), (4, 3, 0), (5, 2, 0), (5, 1, 2), (5, 3, 1), (5, 0, 3)]
    for _ in range(level):
        known, fresh = {}, []

        def middle(a, b):
            key = (min(a, b), max(a, b))
            if key not in known:
                verts.append(norm(verts[a] + verts[b]))
                known[key] = len(verts) - 1
            return known[key]
        for a, b, c in faces:
            x, y, z = middle(a, b), middle(b, c), middle(c, a)
            fresh += [(a, x, z), (x, b, y), (z, y, c), (x, y, z)]
        faces = fresh
    return verts, faces


def ball(rx=1.0, ry=None, rz=None, color=WHITE, level=1, bend=None, uv=1.0, smooth=True,
         coarse=False):
    """A geodesic ball. No two of its triangles lie in one plane, unlike those of a globe."""
    ry = rx if ry is None else ry
    rz = rx if rz is None else rz
    verts, faces = _ico(level, coarse)
    points = [(bend(v) if bend else v) * V(rx, ry, rz) for v in verts]
    m = Mesh()
    for f in faces:
        p = [points[i] for i in f]
        n = norm(np.cross(p[1] - p[0], p[2] - p[0]))
        m.tri(p, [n] * 3, [(0, 0)] * 3, [color] * 3)
    if smooth:
        m.smooth()
    return m.boxmap(uv)


def tube(points, radius, n=6, color=WHITE, twist=0.0, colors=None, closed=False, taper=None, uv=1.0):
    """A tube along a line. Each ring is turned by `twist` degrees, so its sides are not flat."""
    points = [np.asarray(p, float) for p in points]
    count = len(points)
    rings = []
    side = None
    for i, p in enumerate(points):
        before = points[(i - 1) % count] if closed or i > 0 else points[i]
        after = points[(i + 1) % count] if closed or i < count - 1 else points[i]
        way = norm(after - before)
        if side is None:
            side = norm(np.cross(way, (0, 1, 0) if abs(way[1]) < 0.9 else (1, 0, 0)))
        side = norm(side - way * np.dot(side, way))
        up = np.cross(way, side)
        r = radius * (taper[i] if taper is not None else 1.0)
        rings.append([p + r * (side * math.cos(math.radians(360 * k / n + twist * i)) +
                               up * math.sin(math.radians(360 * k / n + twist * i)))
                      for k in range(n)])
    m = Mesh()
    for i in range(count if closed else count - 1):
        j = (i + 1) % count
        c0 = colors[i] if colors is not None else color
        c1 = colors[j] if colors is not None else color
        for k in range(n):
            l = (k + 1) % n
            a, b, c, d = rings[i][k], rings[i][l], rings[j][l], rings[j][k]
            for p, cc in (((a, b, d), (c0, c0, c1)), ((b, c, d), (c0, c1, c1))):
                nn = norm(np.cross(p[1] - p[0], p[2] - p[0]))
                m.tri(p, [nn] * 3, [(0, 0)] * 3, cc)
    m.smooth()
    if not closed:
        m.face(rings[0][::-1], colors[0] if colors is not None else color)
        m.face(rings[-1], colors[-1] if colors is not None else color)
    return m.boxmap(uv)
