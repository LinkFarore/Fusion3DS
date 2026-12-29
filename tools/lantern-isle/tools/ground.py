# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.

"""The plan of the isle: where its rim, pond, path and hill are. All in the isle's own units."""
import math
import numpy as np

EXTENT = 9.5  # Half the width of what the ground's texture covers
POND = (4.35, 2.75)
STREAM_END = (6.6, 5.6)
HILL = (-4.35, -2.75)
HILL_HEIGHT = 1.25
PATH = [(1.55, -0.35), (1.35, 0.7), (0.6, 1.75), (-0.7, 2.45), (-2.2, 2.7), (-3.6, 2.35),
        (-4.6, 1.45), (-5.2, 0.4)]
BRANCH = [(0.6, 1.75), (-0.5, 0.95), (-1.5, 0.1), (-2.1, -0.75)]
TO_POND = [(1.35, 0.7), (2.1, 1.2), (2.85, 1.55)]


RIM_SIDES = 31


def rim_corner(angle):
    a = np.asarray(angle)
    s, c = np.sin(a), np.cos(a)
    r = 1 / np.sqrt((s / 8.1) ** 2 + (c / 6.35) ** 2)
    return r * (1 + 0.035 * np.sin(3 * a + 0.6) + 0.025 * np.sin(5 * a + 2.0) +
                0.014 * np.sin(9 * a + 1.0))


def on_corners(corner, sides, angle):
    """The way to the straight line between two corners at an angle, so that all models that meet
    there have the same edge."""
    step = 2 * np.pi / sides
    k = np.floor(np.asarray(angle) / step)
    a, b = k * step, (k + 1) * step
    ra, rb = corner(a), corner(b)
    t = np.asarray(angle)
    return ra * rb * np.sin(b - a) / (ra * np.sin(t - a) + rb * np.sin(b - t))


def rim(angle):
    """How far the isle reaches at an angle, where 0 is the front and 90 degrees is the right."""
    return on_corners(rim_corner, RIM_SIDES, angle)


def segment_distance(x, z, a, b):
    ax, az = a
    dx, dz = b[0] - ax, b[1] - az
    t = np.clip(((x - ax) * dx + (z - az) * dz) / (dx * dx + dz * dz), 0, 1)
    return np.hypot(x - ax - t * dx, z - az - t * dz)


def curve(points, steps=8):
    """More points along a smooth line through the given ones."""
    points = [np.asarray(p, float) for p in points]
    result = []
    for i in range(len(points) - 1):
        a = points[max(i - 1, 0)]
        b, c = points[i], points[i + 1]
        d = points[min(i + 2, len(points) - 1)]
        for k in range(steps):
            t = k / steps
            result.append(0.5 * (2 * b + (c - a) * t + (2 * a - 5 * b + 4 * c - d) * t * t +
                                 (3 * b - a - 3 * c + d) * t ** 3))
    result.append(points[-1])
    return result


def path_distance(x, z):
    """How far a place is from the border of the path; less than 0 on it."""
    best = np.full(np.shape(x), 1e9)
    for line, half in ((PATH, 0.52), (BRANCH, 0.42), (TO_POND, 0.38)):
        points = curve(line)
        for a, b in zip(points, points[1:]):
            best = np.minimum(best, segment_distance(x, z, a, b) - half)
    yard = np.hypot((x - 1.55) / 1.25, (z + 0.25) / 0.75) - 1  # In front of the door
    return np.minimum(best, yard * 0.8)


def stream_distance(x, z):
    """Less than 0 in the water's way over the rim"""
    return segment_distance(x, z, (5.0, 3.4), STREAM_END) - 0.62


def rim_drop(x, z):
    """How much the ground goes down at the rim. It does not beside the stream, or the water would
    stand above its banks there."""
    return float(np.clip((stream_distance(x, z) + 0.1) / 0.7, 0, 1))


def pond_distance(x, z):
    a = np.arctan2(z - POND[1], x - POND[0])
    r = 1.0 + 0.07 * np.sin(3 * a + 1) + 0.05 * np.sin(5 * a)
    pond = (np.hypot((x - POND[0]) / 1.65, (z - POND[1]) / 1.2) - r) * 1.3
    stream = stream_distance(x, z)
    # The two run into each other softly
    h = np.clip(0.5 + 0.5 * (stream - pond) / 0.4, 0, 1)
    return stream * (1 - h) + pond * h - 0.4 * h * (1 - h)


def height(x, z):
    """The ground's height, without the hill."""
    x, z = np.asarray(x, float), np.asarray(z, float)
    waves = 0.05 * np.sin(x * 0.9 + 1) * np.sin(z * 1.1 + 2)
    d = pond_distance(x, z)
    path = path_distance(x, z)
    quiet = np.clip((path + 0.1) / 0.8, 0, 1)
    bed = -0.55 * np.clip(-d / 0.55 + 0.12, 0, 1) ** 1.0
    return waves * quiet + bed


HILL_SIDES = 20


def hill_rim(angle):
    corner = lambda a: 2.55 * (1 + 0.05 * np.sin(3 * a + 1) + 0.03 * np.sin(5 * a))
    return on_corners(corner, HILL_SIDES, angle)


def spots():
    """Places that things keep from the light, as (x, z, size, how much). The game's own ground is
    painted a little darker below trees, as old games did."""
    return []
