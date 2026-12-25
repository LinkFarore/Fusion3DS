#!/usr/bin/env python3
# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.

"""Art of the "Stone" launcher theme: home.jpg, details.jpg and tile.png.

    python3 render.py [--draft] [--out DIR] [--work DIR] [home] [details] [tile]

Needs g++ (C++17), Python 3 with numpy and Pillow. Everything is generated: stone.cpp / scenes.h build
height fields with noise and distance functions (blocks, chips, cracks, carving, moss, lichen) and
engine.h path traces them (sun with a real penumbra, sky, two bounces, dust in the light shafts).
This script compiles that, runs it with two threads and does the grading, dithering and encoding.
The full pictures take about 10 minutes of CPU time together; --draft renders at half size in about one.
Seeds are fixed, so the same compiler gives the same pictures.
"""
import argparse, os, subprocess, sys, tempfile
import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
LUMA = np.array([.2126, .7152, .0722], 'f')


def curve(x):
    return np.clip(x * (2.51 * x + .03) / (x * (2.43 * x + .59) + .14), 0, 1)


def film(x):
    """Filmic curve per channel, mixed with the same curve on luminance so that warm light stays warm."""
    l = (x * LUMA).sum(-1, keepdims=True)
    return np.clip(.65 * curve(x) + .35 * x / np.maximum(l, 1e-5) * curve(l), 0, 1)


def srgb(x):
    return np.where(x <= .0031308, 12.92 * x, 1.055 * np.power(np.maximum(x, 1e-9), 1 / 2.4) - .055)


def contrast(c, k):
    l = (c * LUMA).sum(-1, keepdims=True)
    return np.clip(c * (l + k * (l - .5) * l * (1 - l) * 4) / np.maximum(l, 1e-4), 0, 1)


def load(path, w, h, *kinds):
    return [np.fromfile(f'{path}.{k}', np.float32).reshape(h, w, 3) for k in kinds]


def tint(r, g, b):
    return np.array([r, g, b], 'f')


def to8(c, seed):
    """8 bits with triangular dither, so that the soft gradients do not band."""
    r = np.random.default_rng(seed)
    n = r.random(c.shape[:2] + (1,), 'f') + r.random(c.shape[:2] + (1,), 'f') - 1
    return (c * 255 + .5 + .8 * n).clip(0, 255).astype('u1')


def home(p, w, h):
    d, i, a = load(p, w, h, 'dir', 'ind', 'alb')
    c = (d * tint(1.04, 1, .93) + a * i * tint(.91, .99, 1.08)) * .43
    return contrast(srgb(film(c)), .10)


def details(p, w, h):
    d, i, a, v = load(p, w, h, 'dir', 'ind', 'alb', 'vol')
    c = (d * tint(1.11, 1, .82) + a * i * tint(.74, .95, 1.28) + .46 * v * tint(1, .85, .61)) * .22
    return contrast(srgb(film(c)), .16)


def blur(m, s):
    r = int(4 * s) + 1
    k = np.exp(-.5 * (np.arange(-r, r + 1) / s) ** 2)
    k /= k.sum()
    for ax in (0, 1):
        m = np.apply_along_axis(lambda v: np.convolve(np.pad(v, r, 'edge'), k, 'valid'), ax, m)
    return m


def tile(p, w):
    d, i, a, x = load(p, w, w, 'dir', 'ind', 'alb', 'aux')
    cover = x[..., 2]
    c = contrast(srgb(film((d + a * i) * .37)), .12)
    shadow = np.zeros((w, w))
    shadow[6:, 2:] = cover[:-6, :-2]
    shadow = blur(shadow, 6.5) * .62
    yy, xx = np.mgrid[0:w, 0:w]
    shadow *= np.clip(np.minimum(np.minimum(xx, w - 1 - xx), np.minimum(yy, w - 1 - yy)) / 8, 0, 1)
    alpha = cover + (1 - cover) * shadow
    rgb = (c * cover[..., None] + ((1 - cover) * shadow)[..., None] * tint(.02, .025, .035)) / np.maximum(alpha, 1e-4)[..., None]
    out = np.dstack([to8(rgb, 3), (alpha * 255 + .5).astype('u1')])
    out[out[..., 3] == 0] = 0
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('what', nargs='*', default=[])
    ap.add_argument('--draft', action='store_true')
    ap.add_argument('--out', default=os.path.normpath(os.path.join(HERE, '../../../dist/launcher_themes/stone')))
    ap.add_argument('--work', help='folder for the program and the raw buffers (default: a temporary one)')
    ap.add_argument('--grade-only', action='store_true', help='use the buffers already in --work')
    o = ap.parse_args()
    what = o.what or ['home', 'details', 'tile']
    tmp = None if o.work else tempfile.TemporaryDirectory()
    work = o.work or tmp.name
    os.makedirs(work, exist_ok=True)
    os.makedirs(o.out, exist_ok=True)
    exe = os.path.join(work, 'stone-render')
    if not o.grade_only:
        subprocess.run(['g++', '-O3', '-march=native', '-ffast-math', '-std=c++17', os.path.join(HERE, 'stone.cpp'), '-o', exe, '-lpthread'], check=True)
    w, texel, spp = (1280, 1, 4) if o.draft else (2560, .5, 16)
    for k in what:
        p = os.path.join(work, k + ('-draft' if o.draft else ''))
        tw = 576
        if not o.grade_only:
            args = [tw, .5, 25, 2] if k == 'tile' else [w, texel, spp, 3]
            subprocess.run([exe, k, *map(str, args), p, '2'], check=True)
        if k == 'tile':
            Image.fromarray(tile(p, tw), 'RGBA').save(os.path.join(o.out, 'tile.png'), optimize=True)
        else:
            c = (home if k == 'home' else details)(p, w, w * 9 // 16)
            im = Image.fromarray(to8(c, 1 if k == 'home' else 2))
            if o.draft:
                im = im.resize((2560, 1440), Image.LANCZOS)
            f = os.path.join(o.out, k + '.jpg')
            for q in (88, 87, 86, 85, 84):  # stay near 88 and below about 900 KB
                im.save(f, quality=q, optimize=True, progressive=True)
                if os.path.getsize(f) < 940000:
                    break
            print(k, 'quality', q, os.path.getsize(f) // 1000, 'KB')


if __name__ == '__main__':
    main()
