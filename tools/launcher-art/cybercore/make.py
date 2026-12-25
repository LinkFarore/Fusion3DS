#!/usr/bin/env python3
# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.

"""Pictures of the launcher theme "Cybercore": home.jpg, details.jpg, tile.png.

  python3 make.py                    all three, full size, into dist/launcher_themes/cybercore
  python3 make.py details            one of home, details, tile
  python3 make.py details --size 960 --passes 2 --out /tmp/x                    a quick look
  python3 make.py details --passes 4 --crop .1,.3,.4,.7 --out /tmp/x            a part at full size

Needs g++ (or clang++ named g++), Python 3, numpy, Pillow; nothing is loaded from elsewhere.
render.cpp with simd.h and the scene_*.h files is a small path tracer. make.py compiles it for this processor and
runs it in strips, each a minute or so. The glow, the fine line art (hud.py), the grading and the grain are done
here in numpy. Processor time with AVX-512: home about 2 minutes, tile 4, details 15 (much more without it).
THREADS=4 in the environment gives it more than two threads. The seeds are fixed, so the pictures come out the
same each time, but for the last bits of rounding on another processor.
"""
import argparse, os, subprocess, sys, tempfile, time
import numpy as np
from PIL import Image
import hud

sys.modules.setdefault('make', sys.modules[__name__])   # tile.py uses blur() and film()

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.normpath(os.path.join(HERE, '../../../dist/launcher_themes/cybercore'))
PASSES = {'home': 10, 'details': 14, 'tile': 80}   # times 16 samples for each pixel
QUALITY = {'home': 88, 'details': 82}               # of the JPEG; both end up below 900 KB


def build(work):
    exe = os.path.join(work, 'render')
    subprocess.run(['g++', '-O3', '-march=native', '-ffast-math', '-std=c++17', '-pthread', '-w', '-o', exe,
                    os.path.join(HERE, 'render.cpp')], check=True)
    return exe


THREADS = os.environ.get('THREADS', '2')
KEEP = None   # folder for the traced light, to try another grading without tracing again
CROP = None   # x0, y0, x1, y1 as shares of the picture, for a look at a detail


def trace(exe, work, scene, w, h, passes, strips=24):
    """rgb with light in the air, and the depth"""
    parts = []
    kept = KEEP and os.path.join(KEEP, f'{scene}-{w}-{passes}.npy')
    if kept and os.path.exists(kept):
        return np.load(kept)
    x0, y0, x1, y1 = [int(v) for v in np.array(CROP or (0, 0, 1, 1)) * (w, h, w, h)]
    for k in range(strips):
        a, b = y0 + (y1 - y0) * k // strips, y0 + (y1 - y0) * (k + 1) // strips
        f = os.path.join(work, f'{scene}.raw')
        subprocess.run([exe, scene, str(w), str(h), str(passes), str(a), str(b), f, THREADS, str(x0), str(x1)], check=True)
        parts.append(np.fromfile(f, np.float32).reshape(b - a, x1 - x0, 8))
        os.remove(f)
    out = np.concatenate(parts)
    if kept:
        np.save(kept, out)
    return out


def cut(a):
    h, w = a.shape[:2]
    x0, y0, x1, y1 = [int(v) for v in np.array(CROP or (0, 0, 1, 1)) * (w, h, w, h)]
    return a[y0:y1, x0:x1]


def blur(img, terms, pad=.12):
    """Sum of Gaussian blurs, done in the frequency domain. terms: (weight, sigma x, sigma y) in pixels."""
    h, w = img.shape[:2]
    p = int(max(h, w) * pad)
    out = np.empty_like(img)
    a = np.pad(img, ((p, p), (p, p), (0, 0)), 'edge')
    fy = np.fft.fftfreq(a.shape[0])[:, None].astype(np.float32)
    fx = np.fft.rfftfreq(a.shape[1])[None].astype(np.float32)
    k = sum(c * np.exp(-2 * np.pi ** 2 * ((fx * sx) ** 2 + (fy * sy) ** 2)) for c, sx, sy in terms)
    for i in range(img.shape[2]):
        out[..., i] = np.fft.irfft2(np.fft.rfft2(a[..., i]) * k, a.shape[:2])[p:p + h, p:p + w]
    return np.maximum(out, 0)


def film(c):
    """a soft shoulder that keeps the blues blue"""
    f = lambda x: x * (2.51 * x + .03) / (x * (2.43 * x + .59) + .14)
    return np.clip(f(np.maximum(c, 0)), 0, 1)


def shift(img, k):
    """zoom by 1+k around the centre, for the colour fringe of a cheap lens"""
    p = 8
    img = np.pad(img, p, 'edge')
    h, w = img.shape
    z = Image.fromarray(img.astype(np.float32), 'F')
    dx, dy = w * k / 2, h * k / 2
    return np.asarray(z.transform((w, h), Image.AFFINE, (1 - k, 0, dx, 0, 1 - k, dy), Image.BICUBIC))[p:-p, p:-p]


def finish(c, seed, vignette=.35, fringe=.0006, grain=.011, lift=(.004, .012, .030), punch=.2):
    h, w = c.shape[:2]
    c = c.copy()
    c[..., 0], c[..., 2] = shift(c[..., 0], fringe), shift(c[..., 2], -fringe)
    y, x = np.mgrid[0:h, 0:w].astype(np.float32)
    r = np.hypot((x / w - .5) * 1.15, y / h - .5) / .76
    c *= (1 - vignette * np.clip(r, 0, 1.2) ** 2.4)[..., None]
    c = film(c + np.array(lift, np.float32) * .35) ** (1 / 2.2)
    c = c + punch * (c * c * (3 - 2 * c) - c)
    rng = np.random.default_rng(seed)
    g = rng.normal(0, 1, (h, w)).astype(np.float32)
    lum = c.mean(-1)
    c = c + (g * grain * (.35 + 1.0 * np.sqrt(np.clip(lum * (1.1 - lum), 0, 1))))[..., None]
    c = c + (rng.random((h, w, 3), np.float32) - .5) / 255
    return Image.fromarray((np.clip(c, 0, 1) * 255 + .5).astype(np.uint8))


def air(raw, s):
    """Light in the air: the shadow share is noisy and soft by nature, so it is smoothed, but not across edges."""
    vis, dep = raw[..., 6:7], raw[..., 7:8]
    near = np.exp(-dep * .15)
    acc, wsum = 0, 0
    for lo in np.linspace(.05, .75, 8):      # layers of depth, each blurred by itself
        w = np.exp(-((near - lo) / .07) ** 2) + 1e-4
        b = blur(np.concatenate([vis * w, w], -1), [(1, 3.2 * s, 3.2 * s)], .02)
        v = b[..., :1] / np.maximum(b[..., 1:], 1e-6)
        acc, wsum = acc + v * w, wsum + w
    return raw[..., 3:6] * (acc / wsum) ** 5.5      # stronger shafts than the plain sum gives


def details(exe, work, w, h, passes):
    s = w / 2560
    raw = trace(exe, work, 'gate', w, h, passes)
    c = raw[..., :3] + air(raw, s)
    # quieter places below the big tile, where the launcher writes on the picture (16:9, 4:3 and wide windows):
    # bright lines are held down there, the dark ground stays as it is
    y, x = np.mgrid[0:h, 0:w].astype(np.float32)
    spot = lambda u, v, a, b: np.exp(-(((x / w - u) / a) ** 2 + ((y / h - v) / b) ** 2) ** 2)
    q = cut(np.maximum(np.maximum(spot(.193, .690, .075, .055), spot(.279, .594, .060, .050)), .8 * spot(.21, .64, .07, .05)))[..., None]
    c = c / (1 + 7 * q * c.max(-1, keepdims=True)) * (1 - .12 * q)
    c = c + cut(hud.details(w, h))
    glow = blur(np.minimum(c, 6), [(.06, 3.5 * s, 3.5 * s), (.06, 12 * s, 12 * s), (.05, 45 * s, 45 * s), (.035, 150 * s, 150 * s), (.02, 420 * s, 2.5 * s)])
    return finish(c * .95 + glow, 5, punch=.32, grain=.0085)


def home(exe, work, w, h, passes):
    s = w / 2560
    raw = trace(exe, work, 'home', w, h, passes)
    c = raw[..., :3] + raw[..., 3:6]
    c = c + cut(hud.home(w, h))
    glow = blur(np.minimum(c, 6), [(.06, 3.5 * s, 3.5 * s), (.06, 14 * s, 14 * s), (.05, 60 * s, 60 * s), (.03, 200 * s, 200 * s), (.012, 500 * s, 3 * s)])
    return finish(c * .95 + glow, 9, punch=.18)


def main():
    p = argparse.ArgumentParser()
    p.add_argument('what', nargs='*', default=['home', 'details', 'tile'])
    p.add_argument('--size', type=int, default=2560)
    p.add_argument('--passes', type=int, default=0)
    p.add_argument('--out', default=OUT)
    p.add_argument('--crop', help='x0,y0,x1,y1 from 0 to 1')
    p.add_argument('--keep', help='folder: keep the traced light there and use it again if it is there')
    o = p.parse_args()
    global CROP, KEEP
    KEEP = o.keep
    CROP = o.crop and [float(v) for v in o.crop.split(',')]
    os.makedirs(o.out, exist_ok=True)
    with tempfile.TemporaryDirectory() as work:
        exe = build(work)
        for n in o.what:
            t = time.time()
            if n == 'tile':
                import tile
                tile.make(exe, work, trace, o.passes or PASSES[n]).save(os.path.join(o.out, 'tile.png'), optimize=True)
            else:
                im = globals()[n](exe, work, o.size, o.size * 9 // 16, o.passes or PASSES[n])
                im.save(os.path.join(o.out, n + '.jpg'), quality=QUALITY[n], subsampling=0, optimize=True)
            print(n, f'{time.time() - t:.0f} s')


if __name__ == '__main__':
    main()
