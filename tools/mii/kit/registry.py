# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.
"""Collects the drawn parts. In a drawing file:   from registry import *   and then e.g.   @eye(5,'own short name')   above  def f(p): ..."""

import importlib.util, glob, os, sys, math
import numpy as np
from PIL import Image
from flat import *
from solid import *

PARTS = {
    k: {}
    for k in (
        "eye",
        "brow",
        "mouth",
        "mustache",
        "glasses",
        "mole",
        "noseline",
        "wrinkle",
        "makeup",
        "stubble",
        "nose",
        "beard",
        "face",
        "hair",
    )
}
SIZE = dict(
    eye=(64, 64),
    brow=(64, 64),
    mouth=(64, 64),
    mustache=(32, 64),
    glasses=(64, 64),
    mole=(16, 16),
    noseline=(64, 64),
    wrinkle=(128, 128),
    makeup=(128, 128),
    stubble=(128, 128),
)
FIT = dict(
    eye=(0.9, 50, 50, 2.5, 1.5), brow=(0.92, 50, 50, 0, -6), mouth=(0.95, 50, 50, 0, 4.5)
)  # for all parts of a kind: size, the place that stays where it is, and then a move to the right and down


def fitted(p, kind):
    k, x, y, dx, dy = FIT[kind]
    if (k, dx, dy) != (1, 0, 0):
        W, H = p.im.size
        p.im = p.im.transform(
            p.im.size,
            Image.AFFINE,
            (1 / k, 0, (x - (x + dx) / k) * W / 100, 0, 1 / k, (y - (y + dy) / k) * H / 100),
            Image.BILINEAR,
        )
    return p


def final(im, kind):
    """the picture as games get it: few pixels, and the outermost ones are empty"""
    w, h = {"mole": (16, 16), "glasses": (64, 64), "noseline": (64, 64)}.get(kind, (32, 64))
    w, h = min(w, im.width), min(h, im.height)
    a = np.asarray(im.convert("RGBA")).astype(float) / 255
    H, W = a.shape[:2]
    p = (
        np.dstack([a[..., :3] * a[..., 3:], a[..., 3]])
        .reshape(h, H // h, w, W // w, 4)
        .mean((1, 3))
    )
    al = p[..., 3:]
    c = np.where(al > 1e-4, p[..., :3] / np.maximum(al, 1e-4), 0)
    q = (np.dstack([c, al]) * 15).round() * 17
    if kind in ("eye", "brow", "mouth"):
        q[[0, -1], :, 3] = 0
        q[:, [0, -1], 3] = 0
    return Image.fromarray(q.astype("uint8"), "RGBA")


class Part:
    def __init__(s, kind, n, name, fn, args):
        s.kind, s.n, s.name, s.fn, s.args = kind, n, name, fn, args
        s.r = None
        s.file = fn.__code__.co_filename

    def get(s):
        """the finished picture, mesh, head or hair"""
        if s.r is None:
            if s.kind in SIZE:
                p = Pen(*SIZE[s.kind])
                s.fn(p, *s.args)
                s.r = (fitted(p, s.kind) if s.kind in FIT else p).get()
            else:
                s.r = s.fn(*s.args)
        return s.r


def _maker(kind):
    def make(n, name="", *args):
        def deco(fn):
            assert (
                n not in PARTS[kind] or PARTS[kind][n].file == fn.__code__.co_filename
            ), f"{kind} {n} is drawn twice"
            PARTS[kind][n] = Part(kind, n, name, fn, args)
            return fn

        return deco

    return make


(
    eye,
    brow,
    mouth,
    mustache,
    glasses,
    mole,
    noseline,
    wrinkle,
    makeup,
    stubble,
    nose_,
    beard_,
    face,
    hair,
) = [_maker(k) for k in PARTS]


def load(folder, only=None):
    if os.path.abspath(folder) not in sys.path:
        sys.path.insert(0, os.path.abspath(folder))
    for f in sorted(glob.glob(folder + "/*.py")):
        if only and os.path.basename(f) not in only:
            continue
        n = "art_" + os.path.basename(f)[:-3]
        sp = importlib.util.spec_from_file_location(n, f)
        m = importlib.util.module_from_spec(sp)
        sys.modules[n] = m
        sp.loader.exec_module(m)
    return PARTS
