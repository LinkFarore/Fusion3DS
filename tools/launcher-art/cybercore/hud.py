# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.

"""Fine technical line art of the two backgrounds: brackets, crosses, rulers, arcs, halftone. No letters, no words.
Positions are in pixels of the 2560 x 1440 picture; everything is worked out as smooth distances, then added as light."""
import numpy as np

CYAN = np.array([.06, .62, 1.0], np.float32)
ICE = np.array([.45, .90, 1.0], np.float32)
ACID = np.array([.34, 1.0, .05], np.float32)


class Hud:
    def __init__(self, w, h):
        self.s = w / 2560
        self.img = np.zeros((h, w, 3), np.float32)

    def add(self, box, color, f):
        """f(x, y) gives brightness for the pixels of the box x0, y0, x1, y1"""
        h, w = self.img.shape[:2]
        x0, y0 = max(int((box[0] - 4) * self.s), 0), max(int((box[1] - 4) * self.s), 0)
        x1, y1 = min(int((box[2] + 4) * self.s) + 1, w), min(int((box[3] + 4) * self.s) + 1, h)
        if x1 <= x0 or y1 <= y0:
            return
        y, x = np.mgrid[y0:y1, x0:x1].astype(np.float32)
        self.img[y0:y1, x0:x1] += f((x + .5) / self.s, (y + .5) / self.s)[..., None] * color

    def edge(self, d):
        """1 inside (d < 0), one pixel soft"""
        return np.clip(.5 - d * self.s, 0, 1)

    def bar(self, x0, y0, x1, y1, color=CYAN, a=1.):
        self.add((x0, y0, x1, y1), color, lambda x, y: a * self.edge(np.maximum(np.maximum(x0 - x, x - x1), np.maximum(y0 - y, y - y1))))

    def cross(self, x, y, r=11, t=2.2, color=CYAN, a=1.):
        self.bar(x - r, y - t / 2, x + r, y + t / 2, color, a)
        self.bar(x - t / 2, y - r, x + t / 2, y + r, color, a)

    def bracket(self, x0, y0, x1, y1, l=34, t=3, color=CYAN, a=1.):
        for x, sx in ((x0, 1), (x1, -1)):
            for y, sy in ((y0, 1), (y1, -1)):
                self.bar(min(x, x + sx * l), min(y, y + sy * t), max(x, x + sx * l), max(y, y + sy * t), color, a)
                self.bar(min(x, x + sx * t), min(y + sy * t, y + sy * l), max(x, x + sx * t), max(y + sy * t, y + sy * l), color, a)

    def ruler(self, x0, y0, n, step, small, big, every=5, t=2.2, vertical=False, color=CYAN, a=1., fade=True):
        for i in range(n):
            l = big if i % every == 0 else small
            k = a * (np.sin(np.pi * (i + .5) / n) ** .7 if fade else 1)
            if vertical:
                self.bar(x0, y0 + i * step - t / 2, x0 + l, y0 + i * step + t / 2, color, k)
            else:
                self.bar(x0 + i * step - t / 2, y0, x0 + i * step + t / 2, y0 + l, color, k)

    def arc(self, cx, cy, r, t, a0, a1, color=CYAN, a=1., fade=.15, ticks=0, tick_len=0, box=None):
        """angles in degrees, clockwise from the right; the ends fade out; ticks: number on a full turn"""
        def f(x, y):
            dx, dy = x - cx, y - cy
            q = np.hypot(dx, dy)
            an = np.degrees(np.arctan2(dy, dx))
            u = ((an - a0) % 360) / (a1 - a0)
            m = np.clip(np.minimum(u, 1 - u) / fade, 0, 1)
            if ticks:
                k = an * ticks / 360
                d = np.abs(k - np.round(k)) * 2 * np.pi * q / ticks - t / 2
                b = np.abs(np.round(k)) % 5 == 0
                e = np.maximum(d, np.abs(q - r - tick_len * np.where(b, .8, .5)) - tick_len * np.where(b, .8, .5))
            else:
                e = np.abs(q - r) - t / 2
            return a * self.edge(e) * m * (u <= 1)
        e = r + tick_len * 1.7 + t
        b = box or (cx - e, cy - e, cx + e, cy + e)
        self.add(b, color, f)

    def halftone(self, x0, y0, x1, y1, weight, pitch=16, color=CYAN, a=1.):
        """dots on a lattice turned by 45 degrees, their size follows weight(x, y) from 0 to 1"""
        def f(x, y):
            u, v = (x + y) / pitch / 1.41421, (x - y) / pitch / 1.41421
            cu, cv = np.round(u), np.round(v)
            px, py = (cu + cv) * pitch / 1.41421, (cu - cv) * pitch / 1.41421
            r = np.sqrt(np.clip(weight(px, py), 0, 1)) * pitch * .42
            return a * self.edge(np.hypot(x - px, y - py) - r) * (r > .6)
        self.add((x0, y0, x1, y1), color, f)

    def blocks(self, x, y, n, w, h, gap, seed, color=CYAN, a=1.):
        rng = np.random.default_rng(seed)
        for i in range(n):
            if rng.random() < .7:
                self.bar(x, y, x + w * rng.choice([.4, 1, 1, 2.2]), y + h, color, a * rng.uniform(.35, 1))
            x += w * 2.2 + gap


def home(w, h):
    g = Hud(w, h)
    # big quiet circles around the gate and in the upper right corner
    gx, gy = GATE_HOME
    g.arc(gx, gy, 420, 2.2, 200, 372, a=.16)
    g.arc(gx, gy, 436, 2, 215, 330, a=.13, ticks=240, tick_len=9)
    g.arc(2330, -260, 640, 2.6, 60, 175, ICE, a=.22)
    g.arc(2330, -260, 656, 2.4, 70, 165, a=.24, ticks=300, tick_len=13)
    g.arc(2330, -260, 560, 9, 96, 118, a=.20, fade=.02)
    g.arc(2330, -260, 560, 9, 121, 124, ACID, a=.40, fade=.02)
    g.arc(2330, -260, 740, 2, 80, 150, a=.12)
    # crosses on a wide lattice in the sky
    for i, x in enumerate(range(160, 2560, 320)):
        for j, y in enumerate((64, 224)):
            if np.hypot(x - gx, y - gy) > 210:
                g.cross(x, y, 9, 2.2, ICE, .30 if j == 0 else .18)
    # rulers and brackets at the borders
    g.ruler(16, 260, 81, 12, 12, 24, 10, vertical=True, a=.34)
    g.bar(16, 712, 34, 726, ACID, .55)
    g.ruler(2532, 420, 61, 12, 12, 12, 10, vertical=True, a=.26)
    g.ruler(880, 1414, 68, 12, 9, 18, 10, a=.40)
    g.bracket(20, 20, 2540, 1420, 46, 3.4, ICE, .42)
    g.blocks(1530, 26, 14, 9, 7, 5, 4, ICE, .32)
    g.halftone(0, 1130, 420, 1440, lambda x, y: .62 - np.hypot(x * .72, (1440 - y) * 1.1) / 420, 17, a=.13)
    g.halftone(2200, 1160, 2560, 1440, lambda x, y: .60 - np.hypot((2560 - x) * .8, (1440 - y) * 1.1) / 400, 17, a=.12)
    return g.img


GATE_HOME = (690, 170)


def details(w, h):
    g = Hud(w, h)
    g.bracket(24, 24, 2536, 1416, 52, 3.6, ICE, .5)
    for x in range(1600, 2560, 240):
        for y in (90, 1330):
            g.cross(x, y, 10, 2.4, ICE, .32)
    g.ruler(2522, 420, 51, 12, 14, 14, 10, vertical=True, a=.42)
    g.bar(2506, 662, 2522, 678, ACID, .7)
    g.ruler(1290, 1404, 74, 12, 9, 18, 10, a=.45)
    g.blocks(2070, 38, 12, 10, 8, 5, 8, ICE, .42)
    g.halftone(2060, 1080, 2560, 1440, lambda x, y: .72 - np.hypot((2560 - x) * .72, (1440 - y) * 1.15) / 470, 18, a=.20)
    g.halftone(0, 0, 330, 240, lambda x, y: .55 - np.hypot(x * .72, y * 1.1) / 330, 18, a=.14)
    return g.img
