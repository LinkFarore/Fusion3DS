#!/usr/bin/env python3
# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.

"""Generator of the "Wood" theme of the launcher: home.jpg, details.jpg, tile.png and theme.json.

    python3 make.py                    everything, into dist/launcher_themes/wood (ten minutes of processor time)
    python3 make.py home tile          only some of it (home, details, tile, theme)
    python3 make.py --draft --out /tmp/wood details    half the width, few samples, to try things

Needs numpy, Pillow and g++ with OpenMP. The pictures are ray traced by art.cpp from solid wood that is
nothing but noise functions, there are no source images:
    timber.h   the wood (rings, pores, rays, knots, moving sheen) and its shading
    render.h   the ray caster: one area light, sky light, one bounce
    details.h  the landscape of sawn boards on the details page
    art.cpp    the planks of the grid page, the frame of a tile, main()
This file compiles and runs that, develops the raw light values (glow, vignette, tone curve, dither) and
writes the theme. The seeds are fixed, so a run gives the same pictures again (another processor may
round the last digit differently). OMP_NUM_THREADS sets the threads, 2 if unset.
"""
import json
import os
import subprocess
import sys
import tempfile

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.normpath(os.path.join(HERE, "../../../dist/launcher_themes/wood"))

THEME = {
    "name": "Wood",
    "sounds": "wood",
    "panel": "#1c0f0885",
    "panel_border": "#e8bd8455",
    "slot": "#0d050166",
    "bar": "#24140bd0",
    "bar_text": "#f4dcb8",
    "text": "#fff1da",
    "text_shadow": "#1a0c04cc",
    "cursor": "#ffb648",
    "cursor_glow": "#ffe2a6",
    "button": ["#aa5820", "#863f14"],
    "button_text": "#fff6e6",
    "button_border": "#ffd9a588",
    "back": ["#f0d3a4", "#d6ab73"],
    "back_text": "#3a1f0f",
    "card": "#f6e6cbeb",
    "card_text": "#33190b",
    "card_muted": "#74492a",
    "accent": "#a8541c",
}

# picture: size, samples a side, exposure, saturation, bloom, vignette
SHOTS = {
    "home": (2560, 1440, 4, 1.14, 0.90, 0.05, 0.05),
    "details": (2560, 1440, 4, 1.25, 0.92, 0.10, 0.22),
    "tile": (576, 576, 9, 1.0, 0.92, 0, 0),
}


def blur(m, s):
    """Gaussian blur of the first two axes."""
    r = int(3 * s) + 1
    k = np.exp(-np.arange(-r, r + 1) ** 2 / (2 * s * s)).astype(np.float32)
    k /= k.sum()
    for axis in (0, 1):
        pad = [(0, 0)] * m.ndim
        pad[axis] = (r, r)
        p = np.moveaxis(np.pad(m, pad, mode="edge"), axis, 0)
        n = m.shape[axis]
        m = np.moveaxis(sum(k[i] * p[i : i + n] for i in range(2 * r + 1)), 0, axis)
    return m


def bloom(c, amount):
    """Light that spills in the lens, worked out at an eighth of the size."""
    h, w = c.shape[0] // 8, c.shape[1] // 8
    s = c[: h * 8, : w * 8].reshape(h, 8, w, 8, 3).mean((1, 3))
    s = np.maximum(s - 0.25, 0)
    s = 0.6 * blur(s, w / 100) + 0.4 * blur(s, w / 28)
    big = [Image.fromarray(s[..., i]).resize((c.shape[1], c.shape[0]), Image.BICUBIC) for i in range(3)]
    return c + amount * np.stack([np.asarray(b) for b in big], -1)


def tone(c, exposure, saturation):
    """Linear light to display values: less colour, then a filmic curve."""
    c = np.maximum(c, 0) * exposure
    grey = (c * np.array([0.2126, 0.7152, 0.0722], np.float32)).sum(-1, keepdims=True)
    c = np.maximum(grey + (c - grey) * saturation, 0) * 0.6
    c = np.clip(c * (2.51 * c + 0.03) / (c * (2.43 * c + 0.59) + 0.14), 0, 1)
    return np.where(c <= 0.0031308, c * 12.92, 1.055 * c ** (1 / 2.4) - 0.055)


def to8(c, seed=1):
    n = np.random.default_rng(seed)
    noise = n.random(c.shape, np.float32) - n.random(c.shape, np.float32)  # triangular dither
    return np.clip(np.round(c * 255 + 0.5 * noise), 0, 255).astype(np.uint8)


def despeckle(c):
    """Take out single pixels in which a sample hit a glint by chance."""
    lum = c.max(-1)
    p = np.pad(lum, 1, mode="edge")
    h, w = lum.shape
    around = np.stack([p[1 + j : 1 + j + h, 1 + i : 1 + i + w] for j in (-1, 0, 1) for i in (-1, 0, 1) if i or j])
    limit = 1.35 * np.sort(around, 0)[-2] + 0.01  # the second brightest neighbour
    return c * np.minimum(1, limit / np.maximum(lum, 1e-6))[..., None]


def develop(c, name):
    _, _, _, exposure, saturation, glow, vignette = SHOTS[name]
    c = despeckle(c[..., :3])
    if glow:
        c = bloom(c, glow)
    h, w = c.shape[:2]
    y, x = np.mgrid[0:h, 0:w].astype(np.float32)
    r = ((x / w - 0.47) * 2) ** 2 + ((y / h - 0.42) * 2) ** 2 * 0.7
    c = c * (1 - vignette * np.clip(r / 1.6, 0, 1) ** 1.3)[..., None]
    return Image.fromarray(to8(tone(c, exposure, saturation)), "RGB")


def tile(raw):
    """The frame, cut out, with a soft shadow in the margin that is gone at the border of the picture."""
    n = raw.shape[0]
    f = n / 576
    a = raw[..., 3]
    c = tone(raw[..., :3] / np.maximum(a, 1e-4)[..., None], SHOTS["tile"][3], SHOTS["tile"][4])
    dx, dy = int(4 * f), int(6 * f)
    sh = np.zeros_like(a)
    sh[dy:, dx:] = a[:-dy, :-dx]
    sh = 0.62 * blur(sh, 5.5 * f)
    edge = np.clip(np.minimum(np.arange(n), np.arange(n)[::-1]) / (10 * f), 0, 1)
    edge = edge * edge * (3 - 2 * edge)
    sh = sh * edge[:, None] * edge[None] * (1 - a)
    alpha = a + sh
    rgb = (c * a[..., None] + np.array([0.07, 0.035, 0.015]) * sh[..., None]) / np.maximum(alpha, 1e-4)[..., None]
    return Image.fromarray(np.dstack([to8(rgb), np.clip(alpha * 255 + 0.5, 0, 255).astype(np.uint8)]), "RGBA")


def main():
    args = sys.argv[1:]
    out, draft = OUT, "--draft" in args
    if "--out" in args:
        i = args.index("--out")
        out = args[i + 1]
        del args[i : i + 2]
    elif draft:
        sys.exit("--draft needs --out, it would overwrite the finished pictures")
    names = [a for a in args if not a.startswith("--")] or ["home", "details", "tile", "theme"]
    os.makedirs(out, exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp:
        if set(names) & set(SHOTS):
            subprocess.run(["g++", "-std=c++17", "-O3", "-march=native", "-ffast-math", "-fopenmp", "-o",
                            tmp + "/art", HERE + "/art.cpp"], check=True)
        for name in names:
            if name == "theme":
                with open(out + "/theme.json", "w") as f:
                    f.write(json.dumps(THEME, indent=2) + "\n")
                continue
            w, h, a = SHOTS[name][:3]
            if draft:
                w, h, a = w // 2, h // 2, 2
            print(name, w, h, flush=True)
            subprocess.run([tmp + "/art", name, str(w), str(a), tmp + "/raw"], check=True)
            raw = np.fromfile(tmp + "/raw", np.float32).reshape(h, w, 4)
            if os.environ.get("KEEP_RAW"):
                raw.tofile(f"{os.environ['KEEP_RAW']}/{name}.raw")
            if name == "tile":
                tile(raw).save(out + "/tile.png", optimize=True)
            else:
                develop(raw, name).save(f"{out}/{name}.jpg", quality=88, optimize=True, progressive=True)


if __name__ == "__main__":
    main()
