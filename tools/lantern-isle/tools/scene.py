# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.

"""Builds the models of the demo and where they stand, and writes data/isle.bin and the names in
source/isle_names.h. See README.md for the format."""
import math
import os
import struct
import sys
import numpy as np
from ground import *
from shapes import *

HERE = os.path.dirname(os.path.abspath(__file__))
random = np.random.default_rng(7)
MATERIALS = ['GROUND', 'TILES', 'PLANKS', 'BRICKS', 'PLASTER', 'ROCK', 'LEAVES', 'WHITE', 'FOX',
             'WATER', 'FALL', 'PUFF']
meshes, places = {}, []


def model(name, mesh, material, is_round=False, both_sides=False, tex=None):
    """Adds a model. `is_round` tells whether Fusion3DS should take it for a round thing, which is
    only a matter of the order of the triangles."""
    mesh.shared_order(is_round)
    meshes[name] = (mesh, material, both_sides)
    return name


def put(name, m=None):
    places.append((name, np.eye(4) if m is None else m))


def ground_at(x, z):
    a = math.atan2(x - HILL[0], z - HILL[1])
    if math.hypot(x - HILL[0], z - HILL[1]) < hill_rim(a) - 0.05:
        return HILL_HEIGHT
    return float(height(x, z))


def at(x, z, turn=0.0, size=1.0, sink=0.0):
    return chain(T(x, ground_at(x, z) - sink, z), R('y', turn), S(size))


# --- colors ---------------------------------------------------------------------------------------
RED, BLUE = rgb('#ff4a50'), rgb('#36a9f0')
CREAM, STONE = rgb('#fff0d6'), rgb('#c3bccb')
WOOD, DARK_WOOD, PALE_WOOD = rgb('#b9774a'), rgb('#8a5236'), rgb('#e3b27c')
GREEN = rgb('#7fc95c')

# --- ground ---------------------------------------------------------------------------------------
def ground_uv(p):
    return (p[0] / (2 * EXTENT) + 0.5, 0.5 - p[2] / (2 * EXTENT))


def make_top():
    n, rows = 2 * RIM_SIDES, 17
    m = Mesh()
    grid = []
    for i in range(rows + 1):
        t = (i / rows) ** 0.9
        line = []
        for k in range(n):
            a = 2 * math.pi * k / n
            r = float(rim(a)) * t
            x, z = r * math.sin(a), r * math.cos(a)
            y = float(height(x, z)) - 0.16 * max(0, (t - 0.94) / 0.06) ** 2 * rim_drop(x, z)
            line.append(V(x, y, z))
        grid.append(line)
    for i in range(rows):
        for k in range(n):
            l = (k + 1) % n
            a, b, c, d = grid[i][k], grid[i + 1][k], grid[i + 1][l], grid[i][l]
            for p in ((a, b, c), (a, c, d)):
                if np.linalg.norm(np.cross(p[1] - p[0], p[2] - p[0])) > 1e-9:
                    m.tri(p, [V(0, 1, 0)] * 3, [ground_uv(q) for q in p], [WHITE] * 3)
    return m.smooth(50)


model('TOP', make_top(), 'GROUND')
put('TOP')


def make_cliff():
    n = RIM_SIDES
    m = Mesh()
    rows = [(0.995, -0.22), (0.995, -0.60), (0.93, -1.15), (0.825, -2.0), (0.69, -3.05), (0.53, -4.2),
            (0.37, -5.45), (0.21, -6.8), (0.08, -8.1)]
    colors = ['#c9a98a', '#c39f86', '#b3917f', '#a88a86', '#9a8290', '#8c7a94', '#7f7294',
              '#766d95', '#6f6995']
    ring = []
    for i, (part, y) in enumerate(rows):
        line = []
        for k in range(n):
            a = 2 * math.pi * k / n
            rough = 0 if i < 2 else random.uniform(-0.028, 0.028)
            drop = 0 if i < 2 else random.uniform(-0.20, 0.20)
            r = float(rim(a)) * (part + rough)
            line.append(V(r * math.sin(a), y + drop, r * math.cos(a)))
        ring.append(line)
    for i in range(len(rows) - 1):
        c0, c1 = rgb(colors[i]), rgb(colors[i + 1])
        for k in range(n):
            l = (k + 1) % n
            a, b, c, d = ring[i + 1][k], ring[i + 1][l], ring[i][l], ring[i][k]
            tone = random.uniform(0.93, 1.05)
            for p, cc in (((a, b, c), (c1, c1, c0)), ((a, c, d), (c1, c0, c0))):
                nn = norm(np.cross(p[1] - p[0], p[2] - p[0]))
                m.tri(p, [nn] * 3, [(0, 0)] * 3, [q * tone for q in cc])
    tip = V(0.2, -9.2, 0)
    for k in range(n):
        p = (tip, ring[-1][(k + 1) % n], ring[-1][k])
        m.tri(p, [norm(np.cross(p[1] - p[0], p[2] - p[0]))] * 3, [(0, 0)] * 3, [rgb('#6a6694')] * 3)
    return m.boxmap(0.33)


model('CLIFF', make_cliff(), 'ROCK', both_sides=True)
put('CLIFF')


def make_fringe(outline, n, depth, seed, out=0.07, top=0.0, gap=None):
    """Grass that hangs over an edge, with a ragged end."""
    rng = np.random.default_rng(seed)
    m = Mesh()
    green, dark = rgb('#83c95e'), rgb('#4f9a4c')
    points = []
    n *= 2
    for k in range(n * 2):
        a = 2 * math.pi * k / (n * 2)
        x, z = outline(a)
        way = norm(V(x, 0, z))
        low = depth * (rng.uniform(0.75, 1.15) if k % 2 else rng.uniform(0.25, 0.5))
        up = V(x, top if top else float(height(x, z)) - 0.14 * rim_drop(x, z), z)
        points.append((up, up + way * out + V(0, -low * 0.45, 0), up + way * out * 1.1 + V(0, -low, 0)))
    for k in range(n * 2):
        a, b = points[k], points[(k + 1) % (n * 2)]
        if gap is not None and (gap(a[0]) or gap(b[0])):
            continue
        for i in range(2):
            c0, c1 = (green, mix(green, dark, 0.4)) if i == 0 else (mix(green, dark, 0.4), dark)
            m.face((a[i + 1], b[i + 1], b[i], a[i]), [c1, c1, c0, c0], uv=[(0, 0)] * 4)
    return m.smooth(70)


def rim_point(a):
    r = float(rim(a))
    return r * math.sin(a), r * math.cos(a)


model('FRINGE', make_fringe(rim_point, RIM_SIDES, 0.62, 3, gap=lambda p: float(stream_distance(p[0], p[2])) < -0.02), 'WHITE',
      both_sides=True)
put('FRINGE')


def hill_point(a, part=1.0):
    r = float(hill_rim(a)) * part
    return HILL[0] + r * math.sin(a), HILL[1] + r * math.cos(a)


def make_hill():
    n = HILL_SIDES
    side, top = Mesh(), Mesh()
    rows = [(1.07, -0.25), (1.045, 0.35), (1.03, 0.85), (1.0, HILL_HEIGHT - 0.02)]
    tone = ['#ab9088', '#b89b88', '#c4a78c', '#ceb292']
    ring = []
    for i, (part, y) in enumerate(rows):
        line = []
        for k in range(n):
            a = 2 * math.pi * k / n
            x, z = hill_point(a, part + (random.uniform(-0.035, 0.035) if 0 < i < 3 else 0))
            line.append(V(x, y + (random.uniform(-0.08, 0.08) if 0 < i < 3 else 0), z))
        ring.append(line)
    for i in range(3):
        for k in range(n):
            l = (k + 1) % n
            f = random.uniform(0.94, 1.05)
            side.face((ring[i][k], ring[i][l], ring[i + 1][l], ring[i + 1][k]),
                      [rgb(tone[i]) * f] * 2 + [rgb(tone[i + 1]) * f] * 2)
    middle = V(HILL[0], HILL_HEIGHT, HILL[1])
    inner = [middle + (V(p[0], HILL_HEIGHT, p[2]) - middle) * 0.55 for p in ring[3]]
    edge = [V(p[0], HILL_HEIGHT, p[2]) for p in ring[3]]
    for k in range(n):
        l = (k + 1) % n
        for p in ((middle, inner[k], inner[l]), (inner[k], edge[k], edge[l]),
                  (inner[k], edge[l], inner[l])):
            top.tri(p, [V(0, 1, 0)] * 3, [ground_uv(q) for q in p], [WHITE] * 3)
    return side.boxmap(0.33), top


hill_side, hill_top = make_hill()
model('HILL_SIDE', hill_side, 'ROCK')
model('HILL_TOP', hill_top, 'GROUND')
fringe = make_fringe(lambda a: (hill_point(a)[0] - HILL[0], hill_point(a)[1] - HILL[1]), HILL_SIDES, 0.42, 5,
                     top=HILL_HEIGHT)
model('HILL_FRINGE', fringe, 'WHITE', both_sides=True)
put('HILL_SIDE'), put('HILL_TOP'), put('HILL_FRINGE', T(HILL[0], 0, HILL[1]))

# Steps up the hill
steps = Mesh()
for i in range(5):
    y = 0.25 * (i + 1) - 0.035 * (i == 4)
    steps.add(box(-0.62, 0, -0.17, 0.62, y, 0.17, STONE * random.uniform(0.95, 1.05), 0.8, 0.015),
              T(random.uniform(-0.03, 0.03), 0, -0.33 * i))
model('STEPS', steps, 'BRICKS')
put('STEPS', chain(T(-2.05, 0, -0.80), R('y', 52)))

# --- house ----------------------------------------------------------------------------------------
HOUSE = T(1.75, 0, -2.35)
HW, HD, HH, RIDGE = 2.05, 1.45, 2.05, 3.75  # Half width, half depth, wall height, ridge height


def arch(w, h, n=6):
    """An outline with a round top, from the lower left corner on."""
    r = w / 2
    return [(-r, 0), (r, 0)] + [(r * math.cos(a), h - r + r * math.sin(a))
                                for a in np.linspace(0, math.pi, n)]


def slab(outline, depth, front, side=None, scale=1.0):
    """An outline in x and y that stands out to the front."""
    m = Mesh()
    points = [V(x, y, depth) for x, y in outline]
    m.face(points, front, scale=scale)
    for i in range(len(points)):
        a, b = points[i], points[(i + 1) % len(points)]
        m.face((V(a[0], a[1], 0), V(b[0], b[1], 0), b, a), front if side is None else side,
               scale=scale)
    return m


def window(w, h, shutters=None, flowers=False, back=0.0):
    """Its parts for each material, around (0, 0) at its lower edge, facing +z. It reaches `back`
    into the wall, which may be round."""
    wood, plain = Mesh(), Mesh()
    f = 0.07
    plain.add(box(-w / 2, 0, 0, w / 2, h, 0.03, rgb('#8fd6f5'), skip='lrbtf'))
    plain.paint(lambda p, n, c: mix(rgb('#5fb6e6'), rgb('#d9f4ff'), p[1] / h))
    frame = rgb('#fff6e6')
    for a in (box(-w / 2 - f, -f, -back, w / 2 + f, 0, 0.11, frame), box(-w / 2 - f, h, -back, w / 2 + f, h + f, 0.11, frame),
              box(-w / 2 - f, 0, -back, -w / 2, h, 0.09, frame), box(w / 2, 0, -back, w / 2 + f, h, 0.09, frame),
              box(-0.022, 0, 0, 0.022, h, 0.065, frame), box(-w / 2, h / 2 - 0.022, 0, w / 2, h / 2 + 0.022, 0.065, frame)):
        plain.add(a)
    if shutters is not None:
        for side in (-1, 1):
            x = side * (w / 2 + f + w * 0.27)
            wood.add(box(x - w * 0.25, -0.03, 0, x + w * 0.25, h + 0.03, 0.07, shutters, 1.6))
    if flowers:
        wood.add(box(-w / 2 - 0.12, -0.30, 0.02 - 2 * back, w / 2 + 0.12, -0.10, 0.27, WOOD * 1.05, 1.0))
        for i in range(7):
            x = -w / 2 - 0.05 + (w + 0.1) * i / 6
            leaf = ball(0.085, 0.075, 0.085, rgb('#5fb552'), 0)
            plain.add(leaf, T(x, -0.06, 0.15 + 0.03 * (i % 2)))
            if i % 2 == 0:
                plain.add(ball(0.065, color=[RED, rgb('#ffd257'), rgb('#ff8fb0')][i // 2 % 3], level=0),
                          T(x, 0.03, 0.2))
    return dict(PLANKS=wood, WHITE=plain)


class Parts:
    """One mesh for each material."""

    def __init__(self):
        self.parts = {}

    def of(self, material):
        return self.parts.setdefault(material, Mesh())

    def add(self, others, m):
        for material, mesh in others.items():
            self.of(material).add(mesh, m)

    def models(self, name, m=None, round_ones=()):
        for material, mesh in self.parts.items():
            if len(mesh):
                put(model(f'{name}_{material}', mesh, material, is_round=material in round_ones), m)


house = Parts()
walls = house.of('PLASTER')
b = 0.28
walls.add(box(-HW, b, -HD, HW, HH, HD, CREAM, 0.5, skip='tb'))
for z, turn in ((HD, 1), (-HD, -1)):
    pass
for x in (-HW, HW):  # The gables, at the left and right
    points = [V(x, HH, HD), V(x, HH, -HD), V(x, RIDGE - 0.12, 0)]
    walls.face(points if x > 0 else points[::-1], CREAM, scale=0.5)
house.of('BRICKS').add(box(-HW - 0.09, -0.15, -HD - 0.09, HW + 0.09, b + 0.05, HD + 0.09, STONE, 0.8, 0.03))
beams = house.of('PLANKS')
t = 0.085
for x in (-HW, HW):
    for z in (-HD, HD):
        beams.add(box(x - 0.11, b, z - 0.11, x + 0.11, HH, z + 0.11, WOOD, 0.8))
for z in (-HD, HD):
    beams.add(box(-HW, HH - 0.17, z - t, HW, HH + 0.03, z + t, WOOD, 0.8))
    beams.add(box(-HW, 1.02, z - t * 0.8, HW, 1.14, z + t * 0.8, WOOD, 0.8))
for x in (-HW, HW):
    beams.add(box(x - t, HH - 0.17, -HD, x + t, HH + 0.03, HD, WOOD, 0.8))
    beams.add(bar((x, HH, 0), (x, RIDGE - 0.3, 0), 0.14, 0.14, WOOD, 0.8))
    for side in (-1, 1):
        beams.add(bar((x, HH + 0.05, side * 0.95), (x, HH + 0.75, 0), 0.10, 0.12, WOOD, 0.8))
for x in (-1.02, 0.42):
    beams.add(box(x - 0.07, b, HD - t, x + 0.07, HH, HD + t, WOOD, 0.8))
beams.add(bar((0.46, 1.12, HD + 0.02), (1.02, HH - 0.12, HD + 0.02), 0.09, 0.1, WOOD, 0.8))

# The roof, with thick tiles that reach over the walls
roof = house.of('TILES')
out, eave = 0.42, HH - 0.32
OUT_RIGHT = 0.13  # The tower stands there
slope = (RIDGE - HH) / HD
for side in (-1, 1):
    zo = HD + 0.42
    yo = RIDGE - slope * zo
    a, b0 = V(-HW - out, yo, side * zo), V(HW + OUT_RIGHT, yo, side * zo)
    c, d = V(HW + OUT_RIGHT, RIDGE, 0), V(-HW - out, RIDGE, 0)
    n = norm(V(0, zo, side * (RIDGE - yo)))
    up = n * 0.13
    top = [a + up, b0 + up, c + V(0, 0.16, 0), d + V(0, 0.16, 0)]
    long, w = np.linalg.norm(c - b0) * 0.62, (2 * HW + out + OUT_RIGHT) * 0.62
    points = top if side > 0 else [top[1], top[0], top[3], top[2]]
    shades = [RED * 0.98, RED * 0.98, RED * 1.0, RED * 1.0]
    # Two rows of faces, so that the light changes a little on the way down
    roof.face(points, shades, uv=[(0, 0), (w, 0), (w, long), (0, long)])
    white = house.of('WHITE')
    under = [a, b0, c, d] if side < 0 else [b0, a, d, c]
    white.face(under, rgb('#c98a62'))
    low = [a, b0, b0 + up, a + up] if side > 0 else [b0, a, a + up, b0 + up]
    white.face(low, rgb('#c23540'))
    for p, q, turned in ((b0, c, side < 0), (a, d, side > 0)):
        way = norm(q - p) * 0.05  # A white board along the end of the roof
        aside = V(0.052 if p[0] > 0 else -0.052, 0, 0)
        white.add(bar(p + up * 0.45 - way + aside, q + V(0, 0.07, 0) + way * 0.4 + aside, 0.10, 0.23, rgb('#fff3e0')))
house.of('WHITE').add(bar((-HW - out - 0.06, RIDGE + 0.17, 0), (HW + OUT_RIGHT + 0.06, RIDGE + 0.17, 0), 0.2, 0.13,
                          rgb('#d23a45')))
# The door in a small porch
door = slab(arch(0.92, 1.62), 0.06, rgb('#a9623e'), rgb('#7a4630'), 1.1)
house.of('PLANKS').add(door, T(-0.30, 0.10, HD + 0.02))
frame = arch(1.14, 1.75)
inner = arch(0.92, 1.62)
for i in range(1, len(frame)):
    a, b1 = frame[i], frame[(i + 1) % len(frame)]
    if i == 0 or (a[1] == 0 and b1[1] == 0):
        continue
    p, q = inner[i], inner[(i + 1) % len(inner)]
    m = Mesh()
    m.face((V(*p, 0.13), V(*a, 0.13), V(*b1, 0.13), V(*q, 0.13)), STONE * 1.08, scale=0.9)
    m.face((V(*a, 0), V(*b1, 0), V(*b1, 0.13), V(*a, 0.13)), STONE, scale=0.9)
    m.face((V(*q, 0), V(*p, 0), V(*p, 0.13), V(*q, 0.13)), STONE * 0.9, scale=0.9)
    house.of('BRICKS').add(m, T(-0.30, 0.10, HD))
house.of('WHITE').add(ball(0.045, color=rgb('#ffd257'), level=0), T(0.02, 0.86, HD + 0.12))
house.of('WHITE').add(box(-0.13, 0, 0, 0.13, 0.2, 0.03, rgb('#ffe9a8')), T(-0.30, 1.13, HD + 0.06))
house.of('BRICKS').add(box(-0.62, -0.1, 0, 0.62, 0.10, 0.52, STONE * 1.04, 0.8, 0.02), T(-0.30, 0, HD))
house.of('BRICKS').add(box(-0.78, -0.1, 0, 0.78, 0.0, 0.80, STONE * 0.98, 0.8, 0.02), T(-0.30, 0.04, HD))
for x in (-0.98, 0.38):  # Its posts and roof
    house.of('PLANKS').add(bar((x, 0.0, HD + 0.92), (x, 1.86, HD + 0.92), 0.12, 0.12, WOOD, 0.8, up=(0, 0, 1)))
    house.of('PLANKS').add(bar((x, 1.52, HD + 0.90), (x, 1.86, HD + 0.50), 0.08, 0.08, WOOD, 0.8))
porch = [V(-1.24, 1.82, HD + 1.14), V(0.64, 1.82, HD + 1.14), V(0.64, 2.26, HD - 0.02), V(-1.24, 2.26, HD - 0.02)]
house.of('TILES').face(porch, BLUE, uv=[(0, 0), (1.2, 0), (1.2, 0.78), (0, 0.78)])
low = [p - V(0, 0.09, 0) for p in porch]
house.of('WHITE').face(low[::-1], rgb('#b9774a'))
house.of('WHITE').face((low[0], low[1], porch[1], porch[0]), rgb('#2475b8'))
house.of('WHITE').face((low[1], low[2], porch[2], porch[1]), rgb('#fff3e0'))
house.of('WHITE').face((low[3], low[0], porch[0], porch[3]), rgb('#fff3e0'))
house.add(window(0.62, 0.72, BLUE * 0.95, True), T(1.22, 0.98 + 0.10, HD + 0.01))
house.add(window(0.42, 0.55, None, False), T(-1.52, 1.18, HD + 0.01))
house.add(window(0.60, 0.70, BLUE * 0.95, True), chain(T(-HW - 0.01, 1.05, 0.10), R('y', -90)))
house.add(window(0.40, 0.46), chain(T(-HW - 0.01, 2.42, -0.36), R('y', -90)))
# The chimney
house.of('BRICKS').add(box(-0.24, 0, -0.22, 0.24, 1.35, 0.22, rgb('#d8a48e'), 1.1, 0.02), T(-1.05, RIDGE - 0.75, -0.62))
house.of('BRICKS').add(box(-0.31, 0, -0.29, 0.31, 0.14, 0.29, STONE, 1.1), T(-1.05, RIDGE + 0.56, -0.62))
house.models('HOUSE', HOUSE)
CHIMNEY = (HOUSE @ np.array([-1.05, RIDGE + 0.75, -0.62, 1]))[:3]

# A dormer in the roof
dormer = Parts()
dormer.of('PLASTER').add(box(-0.36, 0, -0.9, 0.36, 0.62, 0, CREAM, 0.5, skip='tbf'))
dormer.of('PLASTER').face((V(-0.36, 0.62, 0), V(0.36, 0.62, 0), V(0, 0.95, 0)), CREAM, scale=0.5)
dormer.add(window(0.40, 0.42), T(0, 0.12, 0.0))
for side in (-1, 1):
    p = [V(side * 0.50, 0.50, 0.16), V(side * 0.50, 0.50, -1.1), V(0, 1.02, -1.1), V(0, 1.02, 0.16)]
    p = p if side > 0 else p[::-1]
    uv = [(0, 0), (0.8, 0), (0.8, 0.45), (0, 0.45)] if side > 0 else [(0, 0.45), (0.8, 0.45), (0.8, 0), (0, 0)]
    dormer.of('TILES').face([q + V(0, 0.07, 0) for q in p], RED, uv=uv)
    dormer.of('WHITE').face(p[::-1], rgb('#c98a62'))
    f = [V(side * 0.50, 0.50, 0.16), V(side * 0.50, 0.57, 0.16), V(0, 1.09, 0.16), V(0, 0.98, 0.16)]
    dormer.of('WHITE').face(f if side < 0 else f[::-1], rgb('#fff3e0'))
    dormer.of('WHITE').face([V(side * 0.50, 0.50, 0.16), V(side * 0.50, 0.57, 0.16), V(side * 0.50, 0.57, -1.1), V(side * 0.50, 0.50, -1.1)][::-side],
                            rgb('#c23540'))
dormer.models('DORMER', HOUSE @ T(0.98, 2.42, 0.98))

# --- tower ----------------------------------------------------------------------------------------
TOWER_X, TOWER_Z = 4.98, -1.72
TOWER = T(TOWER_X, 0, TOWER_Z)
tower = Parts()
# Its wall and roof are round models, without two triangles in one plane: Sun Shadows gives round
# things a soft border between light and dark, and Smooth Models takes away their corners.
N = 20
tower.of('BRICKS').add(lathe([(1.20, -0.2), (1.18, 0.5), (1.08, 0.62)], N, STONE, uv=(0.8, 0.8), capped=False, hard=40))
tower.of('PLASTER').add(lathe([(1.06, 0.55), (1.0, 2.0), (0.98, 3.1), (1.0, 3.35), (1.16, 3.62), (1.18, 4.32)], N,
                              CREAM, uv=(0.5, 0.5), capped=False, hard=50, half_turns=True))
tower.of('PLANKS').add(lathe([(1.02, 3.22), (1.11, 3.24), (1.11, 3.36), (1.02, 3.38)], N, WOOD, uv=(0.8, 0.8), capped=False, hard=30))
tower.of('PLANKS').add(lathe([(1.14, 4.20), (1.25, 4.22), (1.25, 4.36), (1.1, 4.38)], N, WOOD, uv=(0.8, 0.8), capped=False, hard=30))
BRACKET = -42
for k in range(6):
    a = 60 * k + BRACKET
    tower.of('PLANKS').add(bar((0, 3.20, 1.03), (0, 3.66, 1.27), 0.11, 0.14, WOOD, 0.8), R('y', a))
rings = [(1.62, 4.18), (1.18, 4.86), (0.78, 5.62), (0.40, 6.48), (0.0, 7.35)]
tower.of('TILES').add(lathe(rings, N, BLUE, uv=(0.62, 0.62), capped=False, hard=50, half_turns=True))
tower.of('WHITE').add(lathe([(1.62, 4.18), (1.10, 4.40)][::-1], N, rgb('#c98a62'), capped=False))
tower.of('WHITE').add(lathe([(1.60, 4.10), (1.66, 4.12), (1.64, 4.22)], N, rgb('#2475b8'), capped=False))
tower.of('WHITE').add(ball(0.11, color=rgb('#ffd257'), level=1), T(0, 7.36, 0))
tower.of('WHITE').add(bar((0, 7.3, 0), (0, 8.05, 0), 0.045, 0.045, rgb('#ffe9b0'), up=(0, 0, 1)))
# The windows stand between the brackets. The upper ones are where the wall is widest.
for turn, y, r in ((-12, 2.12, 0.995), (-12, 3.70, 1.165), (48, 3.70, 1.165), (108, 3.70, 1.165), (-72, 3.70, 1.165), (56, 1.30, 1.03)):
    tower.add(window(0.36, 0.46, None, y == 2.12, back=0.06), chain(R('y', turn), T(0, y, r)))
tower.models('TOWER', TOWER, round_ones=('PLASTER', 'TILES'))
FLAG = (TOWER @ np.array([0, 7.92, 0, 1]))[:3]
flag = Mesh()
flag.face((V(0, 0, 0), V(0.62, -0.13, 0), V(0, -0.30, 0)), RED)
model('FLAG', flag, 'WHITE', both_sides=True)

# --- windmill -------------------------------------------------------------------------------------
MILL = chain(T(HILL[0] - 0.05, HILL_HEIGHT, HILL[1] - 0.25), R('y', 24))
mill = Parts()
mill.of('BRICKS').add(lathe([(1.28, -0.1), (1.18, 0.75), (1.10, 0.80)], 8, STONE, smooth=False, uv=(0.8, 0.8), capped=False, start=22.5))
mill.of('PLASTER').add(lathe([(1.10, 0.75), (0.74, 3.35)], 8, rgb('#fff4de'), smooth=False, uv=(0.5, 0.5), capped=False, start=22.5))
mill.of('PLANKS').add(lathe([(0.72, 3.22), (0.90, 3.27), (0.90, 3.40), (0.70, 3.42)], 8, WOOD, smooth=False, uv=(0.8, 0.8), capped=False, start=22.5))
mill.of('PLANKS').add(lathe([(0.96, 1.92), (1.05, 1.95), (1.04, 2.05), (0.90, 2.08)], 8, WOOD, smooth=False, uv=(0.8, 0.8), capped=False, start=22.5))
mill.of('PLANKS').add(slab(arch(0.62, 1.22), 0.05, rgb('#a9623e'), rgb('#7a4630'), 1.1), chain(T(0, 0.0, 1.06), R('x', -6)))
mill.add(window(0.34, 0.40), chain(T(0, 2.25, 0.80), R('x', -8)))
mill.of('WHITE').add(lathe([(0.13, 0), (0.13, 0.7)], 7, rgb('#8a5236')), chain(T(0, 3.78, 0.42), R('x', 90)))
mill.models('MILL', MILL)
# Its cap is a dome of few triangles without flat pairs, which Smooth Models makes round.
cap = lathe([(0.98, 0.0), (0.93, 0.34), (0.68, 0.72), (0.30, 0.95), (0.0, 1.02)], 9, RED, capped=True, half_turns=True,
            uv=(0.62, 0.62), hard=75)
model('MILL_CAP', cap, 'TILES', is_round=True)
put('MILL_CAP', MILL @ T(0, 3.38, 0))
HUB = MILL @ T(0, 3.78, 1.16)
sails_wood, sails_cloth = Mesh(), Mesh()
for k in range(4):
    turn = R('z', 90 * k)
    m = Mesh()
    m.add(bar((0, 0.1, 0), (0, 2.45, 0), 0.10, 0.08, WOOD, 0.8, up=(0, 0, 1)))
    m.add(bar((0.60, 0.62, 0.0), (0.60, 2.38, 0.0), 0.05, 0.05, WOOD, 0.8, up=(0, 0, 1)))
    for i in range(6):
        y = 0.65 + i * 0.342
        m.add(bar((-0.06, y, 0.0), (0.64, y, 0.0), 0.05, 0.045, PALE_WOOD, 0.8, up=(0, 0, 1)))
    sails_wood.add(m, turn)
    cloth = Mesh()
    for i in range(5):
        y0, y1 = 0.67 + i * 0.342, 0.67 + (i + 1) * 0.342
        color = [rgb('#fffaf0'), RED][1 if i == 4 else 0] if k % 2 == 0 else [rgb('#fffaf0'), BLUE][1 if i == 4 else 0]
        cloth.face((V(0.05, y0, -0.03), V(0.58, y0, -0.03), V(0.58, y1, -0.03), V(0.05, y1, -0.03)), color)
    sails_cloth.add(cloth, turn)
sails_wood.add(lathe([(0.20, -0.16), (0.24, 0.05), (0.12, 0.16), (0.0, 0.2)], 8, DARK_WOOD, uv=(1, 1)), R('x', 90))
model('SAILS_WOOD', sails_wood, 'PLANKS')
model('SAILS_CLOTH', sails_cloth, 'WHITE', both_sides=True)

# --- plants ---------------------------------------------------------------------------------------
def leafy(blobs, low, high, seed, uv=0.55):
    """A crown of balls: dark below, light above."""
    rng = np.random.default_rng(seed)
    m = Mesh()
    bottom = min(y - r for x, y, z, r in blobs)
    top = max(y + r for x, y, z, r in blobs)
    for x, y, z, r in blobs:
        waves = rng.uniform(0, 6.28, 6)

        def bend(v, w=waves):
            return v * (1 + 0.045 * math.sin(3 * v[0] + w[0]) + 0.045 * math.sin(3 * v[1] + w[1]) +
                        0.045 * math.sin(3 * v[2] + w[2]))
        m.add(ball(r, r * 0.92, r, bend=bend, uv=uv), chain(T(x, y, z), R('y', rng.uniform(0, 360))))
    m.boxmap(uv)
    m.paint(lambda p, n, c: mix(rgb(low), rgb(high), np.clip((p[1] - bottom) / (top - bottom) * 0.7 +
                                                              n[1] * 0.25 + 0.1, 0, 1)))
    return m


def trunk(h, r, lean=0.0):
    m = tube([(0, -0.15, 0), (0.02, h * 0.3, 0), (lean * 0.5, h * 0.65, 0.02), (lean, h, 0)], r, 7, DARK_WOOD * 1.1,
             taper=[1.5, 1.0, 0.85, 0.75], twist=9, uv=1.0)
    return m


model('TREE_CROWN', leafy([(0, 2.35, 0, 1.12), (-0.78, 1.98, 0.22, 0.78), (0.76, 2.02, 0.12, 0.82), (0.10, 3.10, -0.05, 0.80)],
                          '#3f9a4c', '#b2e56a', 1), 'LEAVES', is_round=True)
model('TREE_TRUNK', trunk(1.7, 0.17), 'PLANKS')
model('BLOSSOM_CROWN', leafy([(0, 2.15, 0, 0.98), (-0.72, 1.85, 0.12, 0.70), (0.68, 1.92, 0.25, 0.74), (0.18, 2.75, -0.1, 0.68)],
                             '#f07fae', '#ffe2ea', 2), 'LEAVES', is_round=True)
model('BLOSSOM_TRUNK', trunk(1.6, 0.14, 0.06), 'PLANKS')
model('BUSH', leafy([(0, 0.28, 0, 0.46), (0.40, 0.22, 0.10, 0.34), (-0.36, 0.20, 0.06, 0.32)], '#3c9550', '#97d763', 3, 0.7),
      'LEAVES', is_round=True)
fir = Mesh()
for i, (r, y0, y1) in enumerate(((1.02, 0.75, 1.95), (0.84, 1.50, 2.62), (0.62, 2.22, 3.25), (0.38, 2.88, 3.85))):
    fir.add(lathe([(r * 0.55, y0 + 0.16), (r, y0), (r * 0.52, y0 + (y1 - y0) * 0.5), (0, y1)], 8, half_turns=True,
                  uv=(0.6, 0.6), capped=False, hard=75, start=i * 17))
fir.paint(lambda p, n, c: mix(rgb('#1f7a5a'), rgb('#6cc98a'), np.clip(p[1] / 3.9 * 0.45 + n[1] * 0.35 + 0.18, 0, 1)))
model('FIR_CROWN', fir, 'LEAVES', is_round=True)
model('FIR_TRUNK', trunk(1.0, 0.15), 'PLANKS')
tuft = Mesh()
for k in range(5):
    a = k * 72 + 10
    tip = V(0, 0.27 - 0.02 * (k % 3), 0.17)
    tuft.add(Mesh().face((V(-0.045, 0, 0), V(0.045, 0, 0), tip), [rgb('#56a64c'), rgb('#56a64c'), rgb('#a5e070')]), R('y', a))
    tuft.nrm[-3:] = [V(0, 1, 0)] * 3
model('TUFT', tuft, 'WHITE', both_sides=True)


def flower(color):
    m = Mesh()
    m.add(bar((0, -0.05, 0), (0, 0.26, 0), 0.025, 0.025, rgb('#5cab4b'), up=(0, 0, 1)))
    for k in range(5):
        m.add(Mesh().face((V(0, 0, 0.01), V(-0.055, 0.02, 0.075), V(0, 0.03, 0.13), V(0.055, 0.02, 0.075)), color),
              chain(T(0, 0.26, 0), R('x', 22), R('y', 72 * k)))
    m.add(ball(0.035, color=rgb('#ffd257'), level=0), chain(T(0, 0.27, 0), R('x', 22), T(0, 0.01, 0)))
    m.nrm = [V(0, 1, 0) if i > 100 else n for i, n in enumerate(m.nrm)]
    return m


for name, color in (('RED', RED), ('BLUE', rgb('#5cc4ff')), ('WHITE', rgb('#fffdf5')), ('YELLOW', rgb('#ffd84f'))):
    model('FLOWER_' + name, flower(color), 'WHITE', both_sides=True)
shroom = Mesh()
shroom.add(lathe([(0.055, -0.03), (0.045, 0.16)], 6, rgb('#fff3df')))
shroom.add(lathe([(0.15, 0.13), (0.135, 0.20), (0.075, 0.26), (0, 0.28)], 7, RED, half_turns=True, hard=80))
for a, b1 in ((0, 45), (120, 55), (240, 40), (60, 15)):
    shroom.add(ball(0.024, color=WHITE, level=0), chain(T(0, 0.14, 0), R('y', a), R('x', b1), T(0, 0.138, 0)))
model('SHROOM', shroom, 'WHITE')
reed = Mesh()
for k in range(5):
    x, z = 0.13 * math.sin(k * 2.4), 0.13 * math.cos(k * 2.4)
    h = 0.62 + 0.13 * (k % 3)
    reed.add(bar((x, -0.3, z), (x * 1.6, h, z * 1.6), 0.028, 0.028, rgb('#69ad4e'), up=(0, 0, 1)))
    reed.add(lathe([(0.0, 0), (0.045, 0.02), (0.045, 0.17), (0.0, 0.20)], 6, rgb('#8a5236')), T(x * 1.6, h - 0.05, z * 1.6))
model('REED', reed, 'WHITE')
lily = Mesh()
points = [V(0.22 * math.sin(a), 0, 0.22 * math.cos(a)) for a in np.linspace(0.35, 6.0, 9)]
lily.face([V(0, 0, 0)] + points, rgb('#58b557'))
model('LILY', lily, 'WHITE', both_sides=True)
lotus = Mesh()
for ring_, (count, tilt, color) in enumerate(((6, 60, rgb('#ffb3cb')), (5, 30, rgb('#ffd9e4')))):
    for k in range(count):
        lotus.add(Mesh().face((V(0, 0, 0), V(0.045, 0.08, 0.0), V(0, 0.17, 0), V(-0.045, 0.08, 0.0)), color),
                  chain(R('y', 360 / count * k + ring_ * 30), R('x', tilt)))
model('LOTUS', lotus, 'WHITE', both_sides=True)

# --- stones ---------------------------------------------------------------------------------------
def boulder(seed, flat=0.72):
    rng = np.random.default_rng(seed)
    push = {}

    def bend(v):
        key = tuple(np.round(v, 3))
        push.setdefault(key, rng.uniform(0.80, 1.16))
        return v * push[key]
    m = ball(1, flat, 0.9, level=1, bend=bend, uv=0.4, smooth=False)
    m.paint(lambda p, n, c: mix(rgb('#9d95ae'), rgb('#e0d9e2'), np.clip(n[1] * 0.45 + 0.5, 0, 1)))
    return m


model('ROCK_A', boulder(1), 'ROCK')
model('ROCK_B', boulder(4, 0.6), 'ROCK')

# --- wooden things --------------------------------------------------------------------------------
fence = Mesh()
for x in (0,):
    fence.add(box(-0.075, -0.2, -0.075, 0.075, 0.72, 0.075, rgb('#fff1da'), 1.0, 0.0), T(x, 0, 0))
    top = lathe([(0.105, 0.72), (0.0, 0.84)], 4, rgb('#fff1da'), smooth=False, start=45)
    fence.add(top)
for y in (0.28, 0.54):
    fence.add(box(0.0, y - 0.045, -0.028, 1.0, y + 0.045, 0.028, rgb('#f7e2c0'), 1.0))
model('FENCE', fence, 'PLANKS')
post = Mesh()
post.add(box(-0.075, -0.2, -0.075, 0.075, 0.72, 0.075, rgb('#fff1da'), 1.0))
post.add(lathe([(0.105, 0.72), (0.0, 0.84)], 4, rgb('#fff1da'), smooth=False, start=45))
model('FENCE_END', post, 'PLANKS')
barrel, hoops = Mesh(), Mesh()
barrel.add(lathe([(0.25, 0), (0.315, 0.22), (0.32, 0.42), (0.25, 0.68)], 10, WOOD * 1.12, uv=(1.0, 1.0), hard=50, half_turns=False))
barrel.add(lathe([(0.21, 0.685), (0.21, 0.69)], 10, PALE_WOOD))
model('BARREL', barrel, 'PLANKS')
for y, r in ((0.10, 0.285), (0.56, 0.292)):
    hoops.add(lathe([(r, y - 0.03), (r + 0.012, y - 0.03), (r + 0.012, y + 0.03), (r, y + 0.03)], 10, rgb('#7f8298'), capped=False, hard=30))
model('HOOPS', hoops, 'WHITE')
crate = Mesh()
crate.add(box(-0.27, 0.02, -0.27, 0.27, 0.54, 0.27, PALE_WOOD, 1.2))
for x in (-0.28, 0.28):
    for z in (-0.28, 0.28):
        crate.add(box(x - 0.04, 0, z - 0.04, x + 0.04, 0.58, z + 0.04, WOOD, 1.0))
for y in (0.04, 0.52):
    for s in (-0.285, 0.285):
        crate.add(box(-0.28, y - 0.04, s - 0.025, 0.28, y + 0.04, s + 0.025, WOOD, 1.0))
        crate.add(box(s - 0.025, y - 0.04, -0.28, s + 0.025, y + 0.04, 0.28, WOOD, 1.0))
model('CRATE', crate, 'PLANKS')
log = Mesh()
log.add(lathe([(0.105, -0.25), (0.105, 0.25)], 8, WOOD * 0.95, uv=(1.0, 1.0), capped=False), R('x', 90))
for side in (-1, 1):
    end_ = lathe([(0.106, 0.0, rgb('#dcae78')), (0.075, 0.004, rgb('#f3d5a4')), (0.045, 0.006, rgb('#d9a970')), (0.0, 0.008, rgb('#f3d5a4'))], 8, capped=False)
    end_.uv = [np.array((0.06, 0.02))] * len(end_.uv)
    log.add(end_, chain(R('x', 90 * side), T(0, 0.25, 0)))
model('LOG', log, 'PLANKS')
sack = lathe([(0.0, -0.03), (0.215, 0.0), (0.285, 0.13), (0.240, 0.29), (0.095, 0.40), (0.135, 0.49), (0.0, 0.465)], 7, uv=(0.9, 0.9), half_turns=True, hard=80,
             capped=False)
sack.paint(lambda p, n, c: mix(rgb('#d9b88c'), rgb('#fbeacb'), np.clip(p[1] * 1.7 + 0.2, 0, 1)))
sack.add(lathe([(0.09, 0.375), (0.135, 0.40), (0.09, 0.43)], 7, rgb('#b8534a'), uv=(1, 1), half_turns=True, hard=80, capped=False))
model('SACK', sack, 'PLASTER', is_round=True)
DARK_CLAY = rgb('#5b3a34')
for name, CLAY in (('JAR', rgb('#e58a5c')), ('JAR_BLUE', rgb('#58b4ee'))):
    jar = lathe([(0.0, -0.02, CLAY), (0.11, 0.0, CLAY), (0.19, 0.14, CLAY), (0.17, 0.30, CLAY), (0.095, 0.385, CLAY), (0.135, 0.445, CLAY), (0.095, 0.435, DARK_CLAY),
                 (0.0, 0.38, DARK_CLAY)], 8, half_turns=True, uv=(0.6, 0.6), hard=80, capped=False)
    model(name, jar, 'PLASTER', is_round=True)
# A stand with fruit: four boxes on two steps. Round things that touch, in plain colors, are what shows
# Ambient Occlusion best.
FRUIT = 0.054


def fruit(name, color, flat, stem):
    """One for the view of the stand, and one of few triangles for the others, right after it"""
    for end_, level in (('', 3), ('_FAR', 1)):
        m = ball(FRUIT, FRUIT * flat, FRUIT, level=level)
        m.paint(lambda p, n, c: color * (0.90 + 0.10 * p[1] / FRUIT))
        m.add(bar((0, FRUIT * flat * 0.9, 0), (0.007, FRUIT * flat + 0.022, 0), 0.010, 0.010, stem, up=(0, 0, 1)))
        model(name + end_, m, 'WHITE', is_round=True)


fruit('PEACH', rgb('#ffc2b0'), 0.94, rgb('#6b4030'))
fruit('PLUM', rgb('#b4e0ff'), 1.03, rgb('#6b4030'))
fruit('MELON', rgb('#fbf0d8'), 0.93, rgb('#8fae62'))
fruit('LEMON', rgb('#ffe48c'), 0.96, rgb('#6f9a4c'))
BOX_W, BOX_D, BOX_H = 0.480, 0.370, 0.085
tray, light = Mesh(), rgb('#f2d3a2')
x, z, e = BOX_W / 2, BOX_D / 2, 0.02
tray.add(box(-x, 0, -z, x, 0.02, z, light * 0.93, 0.6))
for part in ((-x, 0, z - e, x, BOX_H, z), (-x, 0, -z, x, BOX_H, -z + e), (-x, 0, -z + e, -x + e, BOX_H, z - e), (x - e, 0, -z + e, x, BOX_H, z - e)):
    tray.add(box(*part, light, 0.6))
model('TRAY', tray, 'PLASTER')
stand = Mesh()
for y, z in ((0.20, 0.10), (0.50, -0.24)):  # Two boards, each on four legs
    stand.add(box(-0.50, y - 0.03, z - 0.185, 0.50, y, z + 0.185, PALE_WOOD, 0.8))
    for x in (-0.46, 0.46):
        for s in (-0.13, 0.13):
            stand.add(box(x - 0.03, -0.1, z + s - 0.03, x + 0.03, y - 0.03, z + s + 0.03, WOOD, 0.8))
model('STAND', stand, 'PLANKS')
hay = lathe([(0.52, -0.36), (0.55, -0.30), (0.55, 0.30), (0.52, 0.36)], 12, rgb('#ffd97a'), uv=(1, 1), hard=50)
model('HAY', hay, 'PLANKS')


def make_pumpkin(ribs=8, sides=3):
    """One closed skin with ribs, so that no part of it is inside another one and shades it."""
    n = ribs * sides
    m = Mesh()
    profile = [(0.10, 0.305), (0.235, 0.330), (0.325, 0.235), (0.335, 0.130), (0.25, 0.025), (0.0, 0.0)]
    rings = []
    for i, (r, y) in enumerate(profile):
        line = []
        for k in range(n):
            a = 2 * math.pi * k / n
            groove = 1.0 if k % sides == 0 else 0.0
            depth = (0.30, 0.17, 0.13, 0.12, 0.15, 0.0)[i]
            line.append((V(r * (1 - depth * groove) * math.sin(a), y - 0.03 * groove * (i < 2), r * (1 - depth * groove) * math.cos(a)),
                         mix(rgb('#ffa045'), rgb('#dd6a26'), 0.85 * groove)))
        rings.append(line)

    def tri(*corners):
        p = [c[0] for c in corners]
        if np.linalg.norm(np.cross(p[1] - p[0], p[2] - p[0])) > 1e-9:
            m.tri(p, [V(0, 1, 0)] * 3, [(0, 0)] * 3, [c[1] for c in corners])
    middle = (V(0, 0.265, 0), rgb('#dd6a26'))
    for k in range(n):
        l = (k + 1) % n
        tri(middle, rings[0][k], rings[0][l])
        for i in range(len(rings) - 1):
            a, b, c, d = rings[i + 1][k], rings[i + 1][l], rings[i][l], rings[i][k]
            tri(a, b, d), tri(b, c, d)
    return m.smooth(75)


model('PUMPKIN', make_pumpkin(), 'WHITE', is_round=True)
model('PUMPKIN_STEM', tube([(0, 0.25, 0), (0.0, 0.34, 0.0), (0.03, 0.41, 0.02), (0.09, 0.45, 0.04)], 0.036, 5, rgb('#7da552'),
                           taper=[1.5, 1.0, 0.85, 0.95], twist=12), 'WHITE')
sign = Mesh()
sign.add(box(-0.05, -0.2, -0.05, 0.05, 1.05, 0.05, WOOD, 0.8))
for y, d, c in ((0.82, 1, PALE_WOOD), (0.56, -1, PALE_WOOD * 0.94)):
    outline = [(-0.30, -0.10), (0.26, -0.10), (0.40, 0.0), (0.26, 0.10), (-0.30, 0.10)]
    outline = outline if d > 0 else [(-x, y1) for x, y1 in outline][::-1]
    sign.add(slab(outline, 0.05, c, WOOD, 0.9), T(0.02 * d, y, 0.05))
    sign.add(slab([(-x, y1) for x, y1 in outline][::-1], 0.01, c * 0.9, WOOD, 0.9), chain(T(0.02 * d, y, 0.05), R('y', 180)))
model('SIGN', sign, 'PLANKS')
lamp, lamp_wood = Mesh(), Mesh()
lamp_wood.add(box(-0.06, -0.2, -0.06, 0.06, 1.92, 0.06, DARK_WOOD * 1.1, 0.8))
lamp_wood.add(bar((-0.05, 1.80, 0), (0.46, 1.80, 0), 0.07, 0.07, DARK_WOOD * 1.1, 0.8))
lamp_wood.add(bar((0.0, 1.50, 0), (0.30, 1.79, 0), 0.05, 0.05, DARK_WOOD * 1.1, 0.8))
model('LAMP_POST', lamp_wood, 'PLANKS')


def lantern(color):
    """A paper lantern, round and made of few triangles."""
    m = lathe([(0.10, -0.23), (0.20, -0.13), (0.23, 0.0), (0.20, 0.13), (0.10, 0.23)], 8, color, half_turns=True, capped=False, hard=80)
    return m.paint(lambda p, n, c: c * (1.0 - 0.10 * abs(p[1]) / 0.23))


model('LANTERN_RED', lantern(rgb('#ff6a5e')), 'WHITE', is_round=True)
model('LANTERN_BLUE', lantern(rgb('#58c4ff')), 'WHITE', is_round=True)
caps = Mesh()
caps.add(lathe([(0.115, 0.215), (0.115, 0.28)], 8, rgb('#5b4038'), smooth=False))
caps.add(lathe([(0.115, -0.28), (0.115, -0.215)], 8, rgb('#5b4038'), smooth=False))
caps.add(bar((0, 0.26, 0), (0, 0.40, 0), 0.02, 0.02, rgb('#5b4038'), up=(0, 0, 1)))
model('LANTERN_CAPS', caps, 'WHITE')
well_stone, well_wood, well_roof = Mesh(), Mesh(), Mesh()
well_stone.add(lathe([(0.62, -0.2), (0.60, 0.56), (0.66, 0.58), (0.66, 0.70), (0.46, 0.70), (0.44, 0.1)], 10, STONE, uv=(0.9, 0.9), capped=False, hard=40))
for s in (-1, 1):
    well_wood.add(box(s * 0.55 - 0.05, 0.6, -0.05, s * 0.55 + 0.05, 1.62, 0.05, WOOD, 0.8))
well_wood.add(lathe([(0.055, -0.6), (0.055, 0.6)], 6, WOOD), chain(T(0, 1.22, 0), R('z', 90)))
well_wood.add(bar((0.0, 1.22, 0), (0, 0.86, 0), 0.03, 0.03, rgb('#e9d5b0'), up=(0, 0, 1)))
well_wood.add(lathe([(0.11, 0.66), (0.14, 0.90)], 8, WOOD * 1.1, uv=(1, 1)))
for s in (-1, 1):
    p = [V(-0.86, 1.42, s * 0.66), V(0.86, 1.42, s * 0.66), V(0.86, 1.98, 0), V(-0.86, 1.98, 0)]
    p = p if s > 0 else [p[1], p[0], p[3], p[2]]
    well_roof.face([q + V(0, 0.07, 0) for q in p], BLUE, uv=[(0, 0), (1.1, 0), (1.1, 0.55), (0, 0.55)])
    well_wood.face([q for q in p][::-1], WOOD)
    f = [V(0, 1.98, 0), V(0, 2.05, 0), V(0, 1.49, s * 0.66), V(0, 1.42, s * 0.66)]
    for x in (-0.86, 0.86):
        g = [q + V(x, 0, 0) for q in f]
        well_wood.face(g if (s > 0) == (x > 0) else g[::-1], PALE_WOOD)
    e = [V(-0.86, 1.42, s * 0.66), V(0.86, 1.42, s * 0.66), V(0.86, 1.49, s * 0.66), V(-0.86, 1.49, s * 0.66)]
    well_wood.face(e if s > 0 else e[::-1], rgb('#7fb8dd'))
model('WELL_STONE', well_stone, 'BRICKS')
model('WELL_WOOD', well_wood, 'PLANKS')
model('WELL_ROOF', well_roof, 'TILES')

# --- a line with small flags ----------------------------------------------------------------------
def bunting(a, b, sag, count, seed):
    a, b = V(*a), V(*b)
    line, flags = Mesh(), Mesh()
    points = [a + (b - a) * t - V(0, sag * 4 * t * (1 - t), 0) for t in np.linspace(0, 1, 15)]
    for p, q in zip(points, points[1:]):
        line.add(bar(p, q, 0.03, 0.03, rgb('#fff3e0')))
    way = norm(V(b[0] - a[0], 0, b[2] - a[2]))
    for i in range(count):
        t = (i + 0.5) / count
        p = a + (b - a) * t - V(0, sag * 4 * t * (1 - t), 0)
        color = [RED, rgb('#fffaf0'), BLUE, rgb('#ffd84f')][i % 4]
        out_ = np.cross(way, V(0, 1, 0)) * 0.05 * math.sin(i * 2.2)
        flags.face((p - way * 0.14, p + way * 0.14, p - V(0, 0.32, 0) + out_), color)
    line.add(flags)
    for p in (a, b):  # The knots
        line.add(ball(0.05, color=rgb('#fff3e0'), level=0), T(*p))
    return line


# --- the sky's things -----------------------------------------------------------------------------
def cloud(blobs):
    m = Mesh()
    for i, (x, y, z, r) in enumerate(blobs):
        m.add(ball(r, r * 0.74, r * 0.9), chain(T(x, y, z), R('y', i * 47)))
    top = max(y + r * 0.74 for x, y, z, r in blobs)
    low = min(y - r * 0.74 for x, y, z, r in blobs)
    m.paint(lambda p, n, c: mix(rgb('#cfe6fa'), rgb('#ffffff'), np.clip((p[1] - low) / (top - low) * 0.8 + n[1] * 0.35 + 0.15, 0, 1)))
    return m


model('CLOUD_A', cloud([(0, 0, 0, 1.5), (1.55, -0.18, 0.2, 1.1), (-1.6, -0.2, 0.1, 1.15), (0.7, 0.62, -0.2, 1.05), (-0.75, 0.45, -0.3, 0.95),
                        (2.6, -0.42, 0, 0.7), (-2.7, -0.42, 0.1, 0.68)]), 'WHITE', is_round=True)
model('CLOUD_B', cloud([(0, 0, 0, 1.2), (1.2, 0.1, 0.1, 0.95), (-1.15, -0.12, 0, 0.85), (2.05, -0.2, 0, 0.6)]), 'WHITE', is_round=True)
envelope = Mesh()
profile = [(0.30, -1.62), (0.72, -1.10), (1.18, -0.42), (1.36, 0.30), (1.12, 0.98), (0.60, 1.40), (0.0, 1.55)]
envelope.add(lathe(profile, 12, WHITE, capped=False, twist=7.0, hard=80))
middles = []
for i in range(0, len(envelope.pos), 3):
    c = sum(envelope.pos[i:i + 3]) / 3
    y = c[1]
    ring_ = sum(y > p[1] for p in profile) - 1
    a = math.degrees(math.atan2(c[0], c[2])) - 7.0 * (np.interp(y, [p[1] for p in profile], range(len(profile))))
    k = int(math.floor((a % 360) / 30 + 1e-6)) % 12
    color = [RED, rgb('#fffaf0'), BLUE, rgb('#fffaf0')][k % 4]
    envelope.col[i:i + 3] = [color] * 3
model('BALLOON', envelope, 'WHITE', is_round=True)
basket = Mesh()
basket.add(lathe([(0.26, -2.62), (0.31, -2.24)], 8, WOOD * 1.1, uv=(1.2, 1.2)))
for k in range(4):
    a = math.radians(90 * k + 45)
    basket.add(bar((0.27 * math.sin(a), -2.26, 0.27 * math.cos(a)), (0.29 * math.sin(a), -1.60, 0.29 * math.cos(a)), 0.025, 0.025, DARK_WOOD))
model('BASKET', basket, 'PLANKS')


def islet(seed, r, deep):
    rng = np.random.default_rng(seed)
    n = 14
    rock_, green = Mesh(), Mesh()
    rows = [(1.0, 0.0), (1.0, -0.12), (0.86, -0.34), (0.55, -0.68), (0.22, -0.95)]
    tone = ['#c9a98a', '#bd9a86', '#a68a88', '#8f7c92', '#7a6f95']
    ring = [[V(r * (p + (rng.uniform(-0.07, 0.07) if i > 1 else 0)) * (1 + 0.10 * math.sin(3 * a + seed)) * math.sin(a), y * deep,
               r * p * (1 + 0.10 * math.sin(3 * a + seed)) * math.cos(a)) for a in np.linspace(0, 2 * math.pi, n, endpoint=False)]
            for i, (p, y) in enumerate(rows)]
    for i in range(len(rows) - 1):
        for k in range(n):
            l = (k + 1) % n
            c0, c1 = rgb(tone[i]), rgb(tone[i + 1])
            rock_.face((ring[i + 1][k], ring[i + 1][l], ring[i][l], ring[i][k]), [c1, c1, c0, c0])
    for k in range(n):
        l = (k + 1) % n
        rock_.face((V(0, -deep, 0), ring[-1][l], ring[-1][k]), rgb('#746b94'))
        green.face((V(0, 0.16, 0), ring[0][k] * 1.03 + V(0, 0.02, 0), ring[0][l] * 1.03 + V(0, 0.02, 0)), [rgb('#9adb70'), GREEN, GREEN])
        low = 0.30 + 0.2 * (k % 2)
        green.face((ring[0][k] * 1.03 + V(0, 0.02, 0), ring[0][k] * 1.05 - V(0, low, 0), ring[0][l] * 1.05 - V(0, 0.80 - low, 0),
                    ring[0][l] * 1.03 + V(0, 0.02, 0)), [GREEN, rgb('#4f9a4c'), rgb('#4f9a4c'), GREEN])
    return rock_.boxmap(0.3), green


for name, seed, r, deep in (('ISLET_A', 2, 2.3, 3.0), ('ISLET_B', 5, 1.7, 2.6)):
    a, b1 = islet(seed, r, deep)
    model(name + '_ROCK', a, 'ROCK')
    model(name + '_GREEN', b1, 'WHITE', both_sides=True)
ruin = Mesh()
for s in (-1, 1):
    ruin.add(box(-0.2, -0.1, -0.2, 0.2, 1.7, 0.2, STONE, 0.8, 0.02), T(s * 0.75, 0, 0))
    ruin.add(box(-0.27, 0, -0.27, 0.27, 0.16, 0.27, STONE * 0.95, 0.8), T(s * 0.75, 1.7, 0))
for k in range(7):
    deep = 0.18 - 0.012 * (k % 2)  # The stones overlap a little, so their faces are not in one plane.
    ruin.add(box(-0.215, -0.15, -deep, 0.215, 0.19 - 0.008 * (k % 2), deep, STONE * (0.95 + 0.03 * (k % 2)), 0.8, 0.0),
             chain(T(0, 1.86, 0), R('z', 90 - 30 * k), T(0, 0.75, 0)))
model('RUIN', ruin, 'BRICKS')
bird = Mesh()
bird.add(lathe([(0, -0.16), (0.05, -0.04), (0.055, 0.05), (0, 0.17)], 5, WHITE), R('x', 90))
model('BIRD', bird, 'WHITE')
wing = Mesh()
wing.face((V(0, 0, 0.07), V(0.22, 0.02, 0.03), V(0.20, 0.02, -0.05), V(0, 0, -0.07)), WHITE)
wing.face((V(0.22, 0.02, 0.03), V(0.42, 0.0, -0.08), V(0.20, 0.02, -0.05)), [WHITE, rgb('#8fa3c4'), WHITE])
model('WING', wing, 'WHITE', both_sides=True)

# --- water ----------------------------------------------------------------------------------------
def clip(corners, inside):
    """What is left of a face where `inside`, a number for each corner, is above 0."""
    result = []
    for i in range(len(corners)):
        j = (i + 1) % len(corners)
        if inside[i] >= 0:
            result.append(corners[i])
        if (inside[i] >= 0) != (inside[j] >= 0):
            result.append(mix(corners[i], corners[j], inside[i] / (inside[i] - inside[j])))
    return result


LEVEL = -0.115
CELL = 0.25


def in_pond(p):
    """The water reaches a little under the banks, but not where the stream goes over the rim."""
    to_rim = float(rim(math.atan2(p[0], p[2]))) - math.hypot(p[0], p[2])
    return 0.14 * float(np.clip((to_rim - 0.5) / 0.8, 0, 1)) + 0.02 - float(pond_distance(p[0], p[2]))


def in_isle(p):
    return float(rim(math.atan2(p[0], p[2]))) - math.hypot(p[0], p[2]) + 0.03


pond = Mesh()
for gx in np.arange(-2.5, 4.0, CELL):
    for gz in np.arange(-2.5, 4.0, CELL):
        p = [V(POND[0] + gx + dx, LEVEL, POND[1] + gz + dz) for dx, dz in ((0, CELL), (CELL, CELL), (CELL, 0), (0, 0))]
        for test in (in_pond, in_isle):
            p = clip(p, [test(q) for q in p]) if len(p) > 2 else p
        p = [q for i, q in enumerate(p) if np.linalg.norm(q - p[i - 1]) > 1e-4]
        if len(p) > 2:
            pond.face(p, WHITE, uv=[(q[0] * 0.42, -q[2] * 0.42) for q in p], normals=[V(0, 1, 0)] * len(p))
model('POND', pond, 'WATER')
way = norm(V(STREAM_END[0] - 5.0, 0, STREAM_END[1] - 3.4))
a = math.atan2(*[0.5 * (5.0 + STREAM_END[0]) + 0.9 * way[0], 0.5 * (3.4 + STREAM_END[1]) + 0.9 * way[2]])
edge = V(*[float(rim(a)) * f for f in (math.sin(a), 0, math.cos(a))])
side = V(way[2], 0, -way[0])
fall = Mesh()
line = [(-0.95, LEVEL + 0.006, 0.0), (-0.25, LEVEL + 0.006, 0.85), (0.0, LEVEL - 0.01, 1.0), (0.26, LEVEL - 0.12, 1.0), (0.42, -0.60, 1.0), (0.52, -1.5, 0.95), (0.60, -3.2, 0.85),
        (0.66, -5.4, 0.6), (0.70, -7.6, 0.0)]
length = 0.0
for (d0, y0, a0), (d1, y1, a1) in zip(line, line[1:]):
    step = math.hypot(d1 - d0, y1 - y0)
    for k in range(4):
        s0, s1 = -0.60 + 0.30 * k, -0.30 + 0.30 * k
        bow = lambda s: 0.05 * (1 - (s / 0.6) ** 2)
        p = [edge + side * -s0 + way * (d1 + bow(s0)) + V(0, y1, 0), edge + side * -s1 + way * (d1 + bow(s1)) + V(0, y1, 0),
             edge + side * -s1 + way * (d0 + bow(s1)) + V(0, y0, 0), edge + side * -s0 + way * (d0 + bow(s0)) + V(0, y0, 0)]
        m = Mesh()
        m.face(p, [V(a1, a1, a1), V(a1, a1, a1), V(a0, a0, a0), V(a0, a0, a0)],
               uv=[(s0 * 0.8, -(length + step) * 0.45), (s1 * 0.8, -(length + step) * 0.45), (s1 * 0.8, -length * 0.45), (s0 * 0.8, -length * 0.45)])
        fall.add(m)
    length += step
fall.nrm = [V(0, 1, 0)] * len(fall.nrm)
model('FALL', fall, 'FALL', both_sides=True)
puff = Mesh().face((V(-0.5, -0.5, 0), V(0.5, -0.5, 0), V(0.5, 0.5, 0), V(-0.5, 0.5, 0)), WHITE, uv=[(0, 0), (1, 0), (1, 1), (0, 1)])
puff.nrm = [V(0, 1, 0)] * 6
model('PUFF', puff, 'PUFF', both_sides=True)

# --- the fox --------------------------------------------------------------------------------------
FUR, FUR_DARK, SOFT = rgb('#ffffff'), rgb('#7a4634'), rgb('#ffffff')
FUR_AT, CREAM_AT = (0.25, 0.25), (0.75, 0.25)  # Plain places in its texture


def plain(mesh, place):
    mesh.uv = [np.array(place)] * len(mesh.uv)
    return mesh


def pick(mesh, function):
    """Each triangle takes its color from one of the plain places."""
    for i in range(0, len(mesh.pos), 3):
        c = sum(mesh.pos[i:i + 3]) / 3
        mesh.uv[i:i + 3] = [np.array(function(c))] * 3
    return mesh


def head_shape(v):
    x, y, z = v
    wide = 1 + 0.16 * math.exp(-((y + 0.25) / 0.45) ** 2)  # Cheeks
    front = 0.10 * max(z, 0) ** 2 * math.exp(-((y + 0.28) / 0.35) ** 2)
    return V(x * wide, y * (1.0 if y > 0 else 0.94), z + front)


# It is made of few and long triangles. Its corners show, and Smooth Models takes them away.
def eight_sided(rx, ry, rz, bend, sides=8, steps=(0, 34, 62, 90, 133, 180)):
    """A ball around the way to the front. It has few sides, but more rings in front, where the face is:
    a picture on long triangles is bent when Smooth Models moves them."""
    rings = [(math.sin(math.radians(a)), math.cos(math.radians(a))) for a in steps][::-1]
    m = lathe(rings, sides, half_turns=True, capped=False, start=180.0 / sides * (len(steps) % 2))
    m.move(R('x', 90))
    return m.bend(lambda v: bend(v) * V(rx, ry, rz)).smooth()


head = eight_sided(0.485, 0.425, 0.435, head_shape)
for i in range(0, len(head.pos), 3):
    c = sum(head.pos[i:i + 3]) / 3
    for k in range(3):
        p = head.pos[i + k]
        head.uv[i + k] = V(0.25 + p[0] / 0.57 * 0.25 * 0.98, 0.75 + (p[1] / 0.43) * 0.25 * 0.97) if c[2] > 0.0 else V(*FUR_AT)
model('FOX_HEAD', head, 'FOX', is_round=True)


def height_on(mesh, x, y):
    """How far forward the front of a mesh is at a place"""
    best = -9.0
    for i in range(0, len(mesh.pos), 3):
        a, b, c = mesh.pos[i:i + 3]
        area = (b[0] - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (b[1] - a[1])
        if abs(area) < 1e-9:
            continue
        u = ((x - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (y - a[1])) / area
        v = ((b[0] - a[0]) * (y - a[1]) - (x - a[0]) * (b[1] - a[1])) / area
        if u >= -1e-6 and v >= -1e-6 and u + v <= 1 + 1e-6:
            best = max(best, a[2] + u * (b[2] - a[2]) + v * (c[2] - a[2]))
    return best


def button(x, y, rx, ry, bulge, color, lift=0.0, sides=24):
    """What sits on the face is too small for Smooth Models, so it is round from the start. It lies on
    the head's own triangles."""
    m = Mesh()
    rings = []
    for part, up in ((1.0, -0.03), (1.0, 0.008), (0.90, 0.008 + 0.45 * bulge), (0.55, 0.008 + 0.85 * bulge), (0.0, 0.008 + bulge)):
        rings.append([V(x + part * rx * math.cos(a), y + part * ry * math.sin(a),
                        height_on(head, x + part * rx * math.cos(a), y + part * ry * math.sin(a)) + up + lift)
                      for a in np.linspace(0, 2 * math.pi, sides, endpoint=False)])
    for low, high in zip(rings, rings[1:]):
        for k in range(sides):
            l = (k + 1) % sides
            for p in ((low[k], low[l], high[k]), (low[l], high[l], high[k])):
                if np.linalg.norm(np.cross(p[1] - p[0], p[2] - p[0])) > 1e-10:
                    m.tri(p, [V(0, 0, 1)] * 3, [(0, 0)] * 3, [color] * 3)
    return m.smooth(85)


def sticker(outline, color, lift, rings=3):
    """A flat shape on the face, without a corner that points inwards"""
    m = Mesh()
    outline = [np.array(p) for p in outline]
    middle = sum(outline) / len(outline)
    place = lambda p: V(p[0], p[1], height_on(head, p[0], p[1]) + lift)
    count = len(outline)
    for i in range(rings):
        a, b = i / rings, (i + 1) / rings
        for k in range(count):
            p, q = outline[k] - middle, outline[(k + 1) % count] - middle
            for corners in ((p * a, p * b, q * b), (p * a, q * b, q * a)):
                c = [place(middle + v) for v in corners]
                if np.linalg.norm(np.cross(c[1] - c[0], c[2] - c[0])) > 1e-10:
                    m.tri(c, [norm(v / V(0.485, 0.425, 0.435) ** 2) for v in c], [(0, 0)] * 3, [color] * 3)
    return m


def oval(x, y, rx, ry, turn=0.0, sides=24):
    c, s = math.cos(math.radians(turn)), math.sin(math.radians(turn))
    return [(x + rx * math.cos(a) * c - ry * math.sin(a) * s, y + rx * math.cos(a) * s + ry * math.sin(a) * c)
            for a in np.linspace(0, 2 * math.pi, sides, endpoint=False)]


def smile(wide, high, y, dip):
    """Open to the top, from the left corner on"""
    return [(-wide * math.cos(a), y - high * math.sin(a)) for a in np.linspace(0, math.pi, 15)] + \
        [(wide - 2 * wide * t, y - dip * math.sin(math.pi * t)) for t in (0.25, 0.5, 0.75)]


face_ = Mesh()
for side in (-1, 1):
    face_.add(sticker(oval(side * 0.325, -0.112, 0.066, 0.040), rgb('#ffb49a'), 0.005))
    face_.add(sticker(oval(side * 0.190, 0.186, 0.044, 0.020, -10 * side), rgb('#fff0d8'), 0.005))
face_.add(sticker(smile(0.092, 0.078, -0.166, 0.006), rgb('#4a2c28'), 0.004))
face_.add(sticker(smile(0.081, 0.066, -0.171, 0.006), rgb('#a03642'), 0.007))
face_.add(sticker(oval(0.0, -0.217, 0.044, 0.018), rgb('#ff8484'), 0.010))
for side in (-1, 1):
    face_.add(button(side * 0.172, 0.050, 0.060, 0.090, 0.020, rgb('#2c1f2e')))
    face_.add(button(side * 0.172 + 0.020, 0.088, 0.021, 0.021, 0.004, WHITE, 0.024, 16))
face_.add(button(0.0, -0.085, 0.062, 0.046, 0.045, rgb('#33222c')))
model('FOX_FACE', face_, 'WHITE')
# An ear is one closed body. Its light inside and dark tip are in the texture.
ear = lathe([(0.0, -0.07), (0.175, 0.03), (0.140, 0.18), (0.075, 0.33), (0.0, 0.44)], 6, half_turns=True, hard=80, capped=False).move(S(1, 1, 0.74))
for i in range(0, len(ear.pos), 3):
    front = sum(ear.pos[i:i + 3])[2] > 0
    for k in range(3):
        p = ear.pos[i + k]
        ear.uv[i + k] = V((0.004 if front else 0.304) + 0.192 * (p[0] / 0.36 + 0.5), 0.304 + 0.192 * np.clip(p[1] / 0.45, 0.0, 1.0))
model('FOX_EAR', ear, 'FOX', is_round=True)
body = eight_sided(0.37, 0.43, 0.34, lambda v: V(v[0] * (1 - 0.20 * v[1]), v[1], v[2] * (1 - 0.16 * v[1])))
for i in range(0, len(body.pos), 3):
    c = sum(body.pos[i:i + 3]) / 3
    for k in range(3):
        p = body.pos[i + k]
        body.uv[i + k] = V(0.75 + p[0] / 0.42 * 0.25, max(0.715 + p[1] / 0.42 * 0.24, 0.506)) if c[2] > 0.0 else V(*FUR_AT)
model('FOX_BODY', body, 'FOX', is_round=True)


def limb(rings, paw_from, start=0.0):
    """An arm or a leg of six sides that hangs down, with a dark paw."""
    m = lathe(rings[::-1], 6, half_turns=True, hard=85, capped=False, start=start)
    for i in range(0, len(m.pos), 3):
        is_paw = sum(m.pos[i:i + 3])[1] / 3 < paw_from
        m.uv[i:i + 3] = [np.array(CREAM_AT if is_paw else FUR_AT)] * 3
        m.col[i:i + 3] = [FUR_DARK * 1.05 if is_paw else FUR] * 3
    return m


model('FOX_ARM', limb([(0.0, 0.05), (0.082, 0.0), (0.100, -0.15), (0.104, -0.285), (0.112, -0.37), (0.0, -0.44)], -0.295), 'FOX', is_round=True)
leg = limb([(0.0, 0.09), (0.125, 0.02), (0.135, -0.12), (0.115, -0.24), (0.0, -0.29)], -9)
leg.add(plain(ball(0.130, 0.090, 0.190, FUR_DARK, coarse=True), CREAM_AT), T(0, -0.255, 0.055))
model('FOX_LEG', leg, 'FOX', is_round=True)


def tail_shape(v):
    t = (v[2] + 1) / 2  # From the root, at 0, to the tip
    fat = 0.50 + 1.05 * math.sin(math.pi * min(t * 0.92 + 0.06, 1)) ** 0.9
    return V(v[0] * fat, v[1] * fat + 0.55 * t * t, v[2])


tail = ball(0.17, 0.17, 0.52, bend=tail_shape)
pick(tail, lambda c: CREAM_AT if c[2] > 0.20 else FUR_AT)
tail.move(T(0, 0, 0.50))
model('FOX_TAIL', tail, 'FOX', is_round=True)
# The scarf: a red and a blue strand that wind around each other
scarf = Mesh()
count = 24
for strand, color in ((0, RED), (1, rgb('#2fb4f5'))):
    line = []
    for i in range(count):
        a = 2 * math.pi * i / count
        w = 4 * a + strand * math.pi
        r = 0.275 + 0.040 * math.cos(w)
        line.append((r * math.sin(a), 0.048 * math.sin(w) + 0.02 * math.cos(a), r * 0.93 * math.cos(a)))
    scarf.add(tube(line, 0.070, 6, color, closed=True, twist=30))
model('FOX_SCARF', scarf, 'WHITE', is_round=True)
for name, color in (('RED', RED), ('BLUE', rgb('#2fb4f5'))):
    end = Mesh()  # Colored, with a light stripe before the tip
    for z0, z1, w, c in ((0.0, 0.17, 0.062, color), (0.17, 0.31, 0.074, color), (0.31, 0.37, 0.081, rgb('#fff3dc')), (0.37, 0.48, 0.088, color)):
        bow = lambda z: -0.10 * (z / 0.48) ** 2
        for x0, x1 in ((-w, w),):
            a, b, c1, d = V(x0, bow(z0), z0), V(x1, bow(z0), z0), V(x1, bow(z1), z1), V(x0, bow(z1), z1)
            up = V(0, 0.02, 0)
            end.face((d + up, c1 + up, b + up, a + up), c)
            end.face((a - up, b - up, c1 - up, d - up), c * 0.9)
            end.face((b - up, b + up, c1 + up, c1 - up), c)
            end.face((d - up, d + up, a + up, a - up), c)
            end.face((d - up, c1 - up, c1 + up, d + up), c)
    model('FOX_END_' + name, end, 'WHITE')

# --- where things stand ---------------------------------------------------------------------------
for x, z, turn, size, kind in (
        (-5.75, 2.55, 20, 0.98, 'TREE'), (-0.75, -4.55, 80, 1.12, 'TREE'), (6.75, -0.15, 200, 1.0, 'BLOSSOM'),
        (3.6, -4.75, 10, 1.0, 'TREE'),
        (-2.15, -5.0, 0, 1.05, 'FIR'), (-1.75, -4.05, 30, 0.88, 'FIR'), (-6.35, -3.75, 40, 1.0, 'FIR'), (-5.2, -4.55, 100, 0.82, 'FIR'), (0.95, -5.35, 60, 0.95, 'FIR'),
        (5.55, -3.95, 60, 0.95, 'FIR'),
        (-7.25, -0.75, 150, 0.95, 'BLOSSOM')):
    put(kind + '_TRUNK', at(x, z, turn, size))
    put(kind + '_CROWN', at(x, z, turn, size))
for x, z, turn, size in ((-0.62, -2.3, 90, 1.05), (3.42, -0.55, 40, 0.8), (6.35, -2.6, 0, 1.1), (-6.6, 3.3, 30, 0.75),
                         (-1.65, -2.9, 200, 1.1), (-3.0, 4.6, 80, 0.85), (6.9, 1.55, 100, 0.9), (0.55, 4.95, 10, 0.7)):
    put('BUSH', at(x, z, turn, size))
for x, z, turn, size, kind in (
        (2.78, 3.75, 20, 0.34, 'A'), (3.45, 4.35, 80, 0.44, 'B'), (4.15, 4.62, 140, 0.30, 'A'), (6.62, 3.42, 10, 0.46, 'B'), (6.28, 3.98, 60, 0.32, 'A'), (4.93, 5.06, 100, 0.33, 'A'),
        (6.95, 2.75, 200, 0.26, 'A'), (3.05, 1.95, 200, 0.20, 'B'), (4.35, 5.30, 30, 0.40, 'B'), (-5.05, 4.3, 90, 0.42, 'A'), (-5.6, 3.95, 200, 0.26, 'B'),
        (-1.55, -0.55, 0, 0.30, 'B'), (-7.45, 0.85, 100, 0.32, 'A'), (0.1, 5.75, 50, 0.36, 'A'), (-1.7, 5.8, 20, 0.28, 'B'), (7.35, 0.75, 20, 0.3, 'B'),
        (-3.35, 0.55, 250, 0.40, 'A')):
    put('ROCK_' + kind, at(x, z, turn, size, 0.05))
# The fence along the front, where the rim is
fence_line = []
for degrees in np.arange(-66, 16, 8.6):
    a = math.radians(degrees)
    r = float(rim(a)) - 0.62
    fence_line.append((r * math.sin(a), r * math.cos(a)))
for (x0, z0), (x1, z1) in zip(fence_line, fence_line[1:]):
    long = math.hypot(x1 - x0, z1 - z0)
    put('FENCE', chain(T(x0, ground_at(x0, z0), z0), R('y', math.degrees(math.atan2(-(z1 - z0), x1 - x0))), S(long, 1, 1)))
put('FENCE_END', at(*fence_line[-1]))
for x, z, turn in ((-0.95, -1.75, 10), (-0.90, -3.0, 60), (3.02, -0.25, 30)):
    for name in ('BARREL', 'HOOPS'):
        put(name, at(x, z, turn))
for x, z, turn, y in ((-1.00, -0.80, 12, 0), (3.30, 0.42, -25, 0), (-1.05, -2.35, 70, 0)):
    put('CRATE', chain(T(0, y, 0), at(x, z, turn)))
for row, (count, y) in enumerate(((3, 0.10), (2, 0.285), (1, 0.47))):  # Firewood at the wall
    for i in range(count):
        put('LOG', chain(T(2.12 + 0.212 * (i + row * 0.5), y, -0.60 + 0.03 * ((i * 7 + row) % 3 - 1)), R('z', 40 * i + 25 * row)))
STAND = T(0.19, 0.0, -0.36)  # At the front of the house, left of the door
put('STAND', STAND)
for x, y, z, thing in ((-0.25, 0.555, -0.23, 'MELON'), (0.25, 0.555, -0.23, 'PEACH'), (-0.25, 0.255, 0.11, 'PLUM'), (0.25, 0.255, 0.11, 'LEMON')):
    m = STAND @ T(x, y, z) @ R('x', 19)
    put('TRAY', m)
    for k in range(3):  # They lie as cannonballs do.
        for i in range(4 - k):
            for j in range(3 - k):
                put(thing, chain(m, T((i - (3 - k) / 2) * 2 * FRUIT, 0.02 + FRUIT * (0.96 + 1.36 * k), (j - (2 - k) / 2) * 2 * FRUIT),
                                 R('y', random.uniform(0, 360)), R('x', random.uniform(-14, 14)), S(random.uniform(0.96, 1.02))))
put('SACK', at(-0.62, -0.30, 20, 0.95)), put('SACK', at(-1.38, -0.28, 80, 0.85))
put('JAR', at(-0.86, -1.18, 0, 1.0)), put('JAR', at(2.98, 0.55, 0, 0.9)), put('JAR', chain(T(-1.03, ground_at(-1.00, -0.80) + 0.57, -0.83), S(0.72)))
put('HAY', chain(T(-2.75, HILL_HEIGHT + 0.55, -3.35), R('y', 70), R('x', 90)))
for x, z, turn, size in ((-2.42, -2.02, 0, 1.0), (4.42, 0.22, 40, 0.95), (4.22, 0.82, 100, 0.72)):
    put('PUMPKIN', at(x, z, turn, size)), put('PUMPKIN_STEM', at(x, z, turn, size))
put('SIGN', at(-4.05, 3.45, 12)), put('SIGN', at(-2.98, -0.05, -20, 0.9))
put('WELL_STONE', at(-3.55, 1.05, 35)), put('WELL_WOOD', at(-3.55, 1.05, 35)), put('WELL_ROOF', at(-3.55, 1.05, 35))
LAMPS = [(-2.45, 1.45, 200, 'BLUE'), (-2.45, 3.75, 25, 'RED'), (2.62, 0.95, 200, 'RED'), (-5.95, 0.45, 20, 'BLUE')]
for x, z, turn, color in LAMPS:
    put('LAMP_POST', at(x, z, turn))
    put('LANTERN_' + color, at(x, z, turn) @ T(0.40, 1.42, 0))
    put('LANTERN_CAPS', at(x, z, turn) @ T(0.40, 1.42, 0))
# The line with the flags goes from one of the tower's brackets to a pole beside the hill.
start = (TOWER @ R('y', BRACKET) @ np.array([0, 3.60, 1.33, 1]))[:3]
POLE = (-1.42, -1.02)
end = V(POLE[0] + 0.06, 3.42, POLE[1])
pole = Mesh()
bands = [-0.2, 0.55, 1.05, 1.55, 2.05, 2.55, 3.05, 3.50]
for i, (y0, y1) in enumerate(zip(bands, bands[1:])):
    pole.add(lathe([(0.055 - 0.0035 * i, y0), (0.055 - 0.0035 * (i + 1), y1)], 8, RED if i % 2 else rgb('#fff6e6'), capped=False))
pole.add(lathe([(0.0, 3.47), (0.075, 3.52), (0.095, 3.59), (0.075, 3.66), (0.0, 3.71)], 8, rgb('#ffd257'), half_turns=True, hard=80))
pole.add(lathe([(0.14, -0.1), (0.13, 0.10), (0.0, 0.13)], 8, STONE, hard=40))
model('POLE', pole, 'WHITE', is_round=True)
put('POLE', at(*POLE))
rng = np.random.default_rng(9)
used = [(x, z, r) for x, z, r in ((1.55, -2.35, 2.6), (TOWER_X, TOWER_Z, 1.6), (-3.55, 1.05, 0.95), (*POLE, 0.3))]
greens = 0
kinds = ['RED', 'WHITE', 'BLUE', 'YELLOW']
while greens < 110:
    a, t = rng.uniform(0, 2 * math.pi), math.sqrt(rng.uniform(0, 0.88))
    r = float(rim(a)) * t
    x, z = r * math.sin(a), r * math.cos(a)
    if (float(path_distance(x, z)) < 0.10 or float(pond_distance(x, z)) < 0.12 or any(math.hypot(x - u, z - v) < w for u, v, w in used) or
            abs(math.hypot(x - HILL[0], z - HILL[1]) - 2.65) < 0.25 or math.hypot(x + 2.4, z + 1.2) < 0.9 or
            math.hypot(x + 4.35, z + 2.95) < 1.35):
        continue
    greens += 1
    put('TUFT', at(x, z, rng.uniform(0, 360), rng.uniform(0.8, 1.35)))
for cx, cz, count, spread in ((-1.55, 1.35, 7, 0.45), (0.9, 3.2, 8, 0.5), (-6.7, 1.5, 7, 0.5), (2.35, 0.25, 4, 0.25), (-6.2, -0.35, 6, 0.4), (5.55, 0.25, 7, 0.5),
                              (-1.55, 3.95, 6, 0.35), (1.75, 5.35, 5, 0.35), (-5.6, -1.2, 5, 0.4), (-0.9, 4.75, 6, 0.4)):
    for i in range(count):
        a, d = rng.uniform(0, 6.28), spread * math.sqrt(rng.uniform(0.02, 1))
        x, z = cx + d * math.sin(a), cz + d * math.cos(a)
        if float(path_distance(x, z)) > 0.05 and float(pond_distance(x, z)) > 0.1:
            put('FLOWER_' + kinds[int(rng.integers(0, 4))], at(x, z, rng.uniform(0, 360), rng.uniform(0.85, 1.25)))
for x, z, size in ((-5.05, 3.35, 1.1), (-5.25, 3.6, 0.75), (-1.15, -4.0, 1.2), (-7.0, 0.1, 0.9), (2.0, 4.35, 0.9), (1.85, 4.55, 0.65)):
    put('SHROOM', at(x, z, x * 90, size))
for x, z, turn in ((2.95, 3.35, 0), (6.05, 2.70, 50), (5.25, 1.58, 90), (4.75, 4.62, 10)):
    put('REED', at(x, z, turn))
for x, z, turn, size in ((3.6, 2.45, 0, 1.0), (3.95, 2.85, 100, 0.8), (4.9, 2.25, 200, 1.05), (3.45, 2.95, 60, 0.7)):
    put('LILY', chain(T(x, LEVEL + 0.012, z), R('y', turn), S(size)))
put('LOTUS', T(3.62, LEVEL + 0.02, 2.42)), put('LOTUS', chain(T(4.92, LEVEL + 0.02, 2.22), S(0.85)))

# Around the isle: more than the 3DS's own picture shows, for Widescreen
for x, y, z, turn, name in ((-19.3, -2.3, -12.0, 0, 'ISLET_A'), (19.0, -4.4, -6.0, 40, 'ISLET_B'), (26.7, -3.5, -22.0, 90, 'ISLET_A'), (-15.5, -3.0, -26.0, 10, 'ISLET_A')):
    m = chain(T(x, y, z), R('y', turn))
    put(name + '_ROCK', m), put(name + '_GREEN', m)
    if name == 'ISLET_A':
        for dx, dz, size in ((-0.95, -0.55, 0.95), (0.80, -0.85, 0.80), (-0.10, -1.35, 1.05), (1.45, 0.05, 0.62), (-1.60, 0.25, 0.66)):
            put('FIR_TRUNK', m @ T(dx, 0.08, dz) @ S(size)), put('FIR_CROWN', m @ T(dx, 0.08, dz) @ S(size))
        put('RUIN', m @ T(0.35, 0.08, 0.65) @ R('y', 25) @ S(0.85))
        put('BUSH', m @ T(-0.6, 0.1, 1.0))
    else:
        put('TREE_TRUNK', m @ T(0.1, 0.08, -0.1) @ S(0.82)), put('TREE_CROWN', m @ T(0.1, 0.08, -0.1) @ S(0.82))
        put('ROCK_A', m @ T(-0.9, 0.05, 0.5) @ S(0.3))


# --- checks and files -----------------------------------------------------------------------------
def write():
    head_, vertices, indices, table = [], b'', b'', b''
    names = list(meshes)
    total = 0
    first_vertex = 0
    for name in names:
        mesh, material, both = meshes[name]
        known, order, data = {}, [], []
        for p, n, uv, c in zip(mesh.pos, mesh.nrm, mesh.uv, mesh.col):
            c = np.clip(np.round(np.asarray(c) * 255), 0, 255).astype(int)
            n = np.clip(np.round(np.asarray(n) * 127), -127, 127).astype(int)
            alpha = 255
            if material == 'FALL':
                alpha, c = c[0], np.array((255, 255, 255))
            packed = struct.pack('<3f2f4b4B', *[float(np.float32(q)) for q in p], *map(float, uv), *map(int, n), 0, *map(int, c), int(alpha))
            if packed not in known:
                known[packed] = len(data)
                data.append(packed)
            order.append(known[packed])
        report = mesh.report()
        total += report['tris']
        print(f"{name:18s} {material:8s} {report['tris']:5d} triangles {len(data):5d} corners  even {report['even']:.2f}  round {report['round']:.2f}  "
              f"facing {report['facing']:.2f}")
        table += struct.pack('<6I', len(vertices) // 28, len(data), len(indices) // 2, len(order), MATERIALS.index(material), int(both))
        vertices += b''.join(data)
        indices += struct.pack(f'<{len(order)}H', *order)
    if len(indices) % 4:
        indices += b'\0\0'
    order = sorted(range(len(places)), key=lambda i: (MATERIALS.index(meshes[places[i][0]][1]), i))
    placed = b''.join(struct.pack('<I12f', names.index(places[i][0]), *[float(v) for v in places[i][1][:3].reshape(-1)]) for i in order)
    header = struct.pack('<4s5I', b'ISLE', len(names), len(vertices) // 28, len(indices) // 2, len(places), 0)
    os.makedirs(os.path.join(HERE, '..', 'data'), exist_ok=True)
    with open(os.path.join(HERE, '..', 'data', 'isle.bin'), 'wb') as file:
        file.write(header + table + placed + vertices + indices)
    with open(os.path.join(HERE, '..', 'source', 'isle_names.h'), 'w') as file:
        file.write('// Written by tools/scene.py\n#pragma once\n\nenum Material {\n')
        file.write(''.join(f'    MATERIAL_{name},\n' for name in MATERIALS) + '    MATERIAL_COUNT\n};\n\nenum Model {\n')
        file.write(''.join(f'    MODEL_{name},\n' for name in names) + '    MODEL_COUNT\n};\n\n')
        for name, m in (('HUB', HUB),):
            file.write(f'static const float {name}[12] = {{' + ', '.join(f'{v:.6f}f' for v in m[:3].reshape(-1)) + '};\n')
        for name, p in (('CHIMNEY', CHIMNEY), ('FLAG', FLAG), ('FALL_EDGE', edge + way * 0.45)):
            file.write(f'static const float {name}[3] = {{' + ', '.join(f'{v:.4f}f' for v in p) + '};\n')
        walk = [tuple(p) for p in (curve(PATH[1:7], 6))]
        file.write(f'\n// Where the fox walks\n#define WALK_COUNT {len(walk)}\nstatic const float WALK[WALK_COUNT][2] = {{\n')
        file.write(''.join(f'    {{{x:.4f}f, {z:.4f}f}},\n' for x, z in walk) + '};\n')
    drawn = sum(len(meshes[name][0]) for name, _ in places)
    print(f'{len(names)} models with {total} triangles, {len(places)} places with {drawn} triangles')


if __name__ == '__main__':
    line = bunting(tuple(start), tuple(end), 0.42, 20, 1)
    put(model('BUNTING', line, 'WHITE', both_sides=True))
    write()
