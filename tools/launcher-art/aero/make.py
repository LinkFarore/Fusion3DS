#!/usr/bin/env python3
# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.

"""Fusion3DS launcher art, theme "aero" (Frutiger Aero).

Makes home.jpg, details.jpg, tile.png and theme.json in dist/launcher_themes/aero/. Needs g++ (C++20, a CPU
with AVX2), python3, numpy and Pillow. No input pictures: land, grass, clouds, glass and light are computed.

    python3 make.py                    everything at full size (about 40 minutes with 2 free cores)
    python3 make.py home --width 1280 --passes 2 --out /tmp/x    a quick look
    python3 make.py details --post     only the lens stage again, on the passes that are in the work folder

Options: --width (2560), --passes (home 5, details 8), --spp samples per pixel and pass (16), --work folder for
passes and the sky cache (/tmp/fusion-aero), --out, --post. THREADS=n sets the number of threads (2).

Stages: aero.cpp path traces the scene in linear light, in passes that are averaged here; lens() adds what a
real lens and wet air add (bloom, star glints, sun shafts, bokeh, ghosts), then tone curve, dither, JPEG.
tile.py renders the glass frame. Text on bars, card and buttons has a contrast of at least 4.5:1.
aero.cpp, scenes.h, sky.h and base.h are one program; make.py compiles it by itself into the work folder.
"""
import argparse, json, math, os, subprocess, sys
sys.dont_write_bytecode = True
import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, '../../../dist/launcher_themes/aero')
TANX = .5543
VIEW = {'home': dict(passes=5, shift=.172, sun=(-.43, .565, 1)), 'details': dict(passes=8, shift=.105, sun=(-.150, .365, 1))}

THEME = {
    "name": "Frutiger Aero",
    "sounds": "aero",
    "panel": "#dcf5ff38",
    "panel_border": "#ffffffb3",
    "slot": "#ffffff3d",
    "bar": "#f2fbffb8",
    "bar_text": "#06385a",
    "text": "#042c4a",
    "text_shadow": "#ffffffcc",
    "cursor": "#ff9a00",
    "cursor_glow": "#fff1a8",
    "button": [
        "#d6f98a",
        "#62c41c"
    ],
    "button_text": "#0f3a00",
    "button_border": "#ffffffcc",
    "back": [
        "#ffffff",
        "#b9e3f6"
    ],
    "back_text": "#06385a",
    "card": "#f4fcffd9",
    "card_text": "#0b2f47",
    "card_muted": "#3a6078",
    "accent": "#0877b8",
}


def load(f):
    w, h = np.fromfile(f, np.int32, 2)
    return np.fromfile(f, np.float32, offset=8).reshape(h, w, 3)


def smooth(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


class Blur:
    """Convolutions in frequency space, with a mirrored border."""

    def __init__(s, w, h):
        s.w, s.h, s.p = w, h, w // 8
        s.W, s.H = w + 2 * s.p, h + 2 * s.p
        s.fx, s.fy = np.fft.rfftfreq(s.W)[None, :].astype('f4'), np.fft.fftfreq(s.H)[:, None].astype('f4')

    def fwd(s, a):
        return np.fft.rfft2(np.pad(a, ((s.p, s.p), (s.p, s.p), (0, 0)), 'symmetric').astype('f4'), axes=(0, 1))

    def inv(s, f):
        return np.fft.irfft2(f, (s.H, s.W), axes=(0, 1))[s.p:-s.p, s.p:-s.p].astype('f4')

    def gauss(s, sx, sy=None, ang=0):
        sy = sx if sy is None else sy
        c, n = math.cos(ang), math.sin(ang)
        u, v = s.fx * c + s.fy * n, -s.fx * n + s.fy * c
        return np.exp(-2 * np.pi ** 2 * ((u * sx) ** 2 + (v * sy) ** 2))[..., None]


def tone(x, a=.60):
    """Straight up to a, then a soft shoulder; then sRGB."""
    x = np.maximum(x, 0)
    y = np.where(x < a, x, a + (1 - a) * (1 - np.exp(-(x - a) / (1 - a))))
    return np.where(y < .0031308, y * 12.92, 1.055 * np.maximum(y, 1e-9) ** (1 / 2.4) - .055)


def noise1(a, n, seed):
    """Smooth noise around the circle, n values on it."""
    r = np.random.default_rng(seed).random(n)
    x = (a / (2 * np.pi) + 1) * n
    i = np.floor(x).astype(int)
    f = x - i
    f = f * f * (3 - 2 * f)
    return r[i % n] * (1 - f) + r[(i + 1) % n] * f


def lens(img, aux, name):
    h, w = img.shape[:2]
    k = w / 2560
    B = Blur(w, h)
    v = VIEW[name]
    d = np.array(v['sun']) / np.linalg.norm(v['sun'])
    ppu = w / (2 * TANX)
    sx, sy = w / 2 + 2 * d[0] / (1 + d[2]) * ppu, h / 2 - (2 * d[1] / (1 + d[2]) - v['shift']) * ppu
    yy, xx = np.mgrid[0:h, 0:w].astype('f4')
    det = name == 'details'
    lum = img @ np.array([.25, .65, .1], 'f4')

    # wet air: shafts of light from the sun, broken by what stands in their way
    sky = aux[..., 0] * (1 - .8 * smooth(.75, 1.1, img[..., 0]))
    s4 = max(1, int(4 * k + .5))
    low = sky[:h // s4 * s4, :w // s4 * s4].reshape(h // s4, s4, w // s4, s4).mean((1, 3))
    lh, lw = low.shape
    ly, lx = np.mgrid[0:lh, 0:lw].astype('f4')
    acc = np.zeros_like(low)
    n = 60
    for i in range(n):
        t = i / n * .8
        X = np.clip(lx + (sx / s4 - lx) * t, 0, lw - 1).astype(int)
        Y = np.clip(ly + (sy / s4 - ly) * t, 0, lh - 1).astype(int)
        acc += low[Y, X]
    acc = np.asarray(Image.fromarray(acc / n).resize((w, h), Image.BICUBIC))
    dx, dy = xx - sx, yy - sy
    r = np.hypot(dx, dy) / w
    a = np.arctan2(dy, dx)
    ray = .50 * noise1(a, 31, 1) + .32 * noise1(a, 67, 2) + .18 * noise1(a, 151, 3)
    ray = smooth(.30, .95, ray) * acc * np.exp(-r * (3.0 if det else 3.4)) * smooth(0, .10, r)
    img = img + ray[..., None] * np.array([.62, .80, .74], 'f4') * (.44 if det else .22)

    # bloom and star glints
    hot = np.maximum(img - 1.0, 0)
    hot = hot * np.minimum(1, 14 / np.maximum(1e-6, hot.max(-1, keepdims=True)))
    F = B.fwd(hot)
    img += B.inv(F * (.20 * B.gauss(2.5 * k) + .10 * B.gauss(9 * k) + .07 * B.gauss(34 * k) + .06 * B.gauss(120 * k)))
    glint = np.maximum(lum - 4.5, 0)[..., None] * np.array([.95, 1, 1], 'f4')
    glint *= (r > .03)[..., None]
    glint = np.minimum(glint, 16)
    G = B.fwd(glint)
    star = 0
    for ang, ln, g in ((.35, 1, 1), (.35 + math.pi / 2, 1, 1), (.35 + math.pi / 4, .45, .6), (.35 - math.pi / 4, .45, .6)):
        star = star + g * (.5 * B.gauss(26 * k * ln, .75 * k, ang) + .5 * B.gauss(9 * k * ln, .9 * k, ang))
    img += B.inv(G * star) * (1.5 if det else 1.2)
    # the sun: a soft star
    sr = np.hypot(dx, dy) / k
    st = sum(g * np.exp(-np.abs(-dx * math.sin(q) + dy * math.cos(q)) / k / (1.2 + sr * .012)) * np.exp(-sr / l)
             for q, l, g in ((.35, 170, .8), (.35 + math.pi / 2, 170, .8), (.35 + math.pi / 4, 80, .5), (.35 - math.pi / 4, 80, .5)))
    img += ((st * .8 if det else 0) + 1.6 * np.exp(-(sr / 34) ** 2))[..., None] * np.array([1, 1, .95], 'f4')

    # bokeh: drops of light out of focus
    rng = np.random.default_rng(12 if det else 5)
    cols = np.array([[.75, 1, 1], [.45, .92, 1], [1, 1, .92], [.70, 1, .62]], 'f4')
    lay = np.zeros_like(img)

    def disc(cx, cy, R, amp, col, soft):
        x0, x1, y0, y1 = int(max(0, cx - R - 8 * soft)), int(min(w, cx + R + 8 * soft)), int(max(0, cy - R - 8 * soft)), int(min(h, cy + R + 8 * soft))
        if x0 >= x1 or y0 >= y1:
            return
        q = np.hypot(xx[y0:y1, x0:x1] - cx, yy[y0:y1, x0:x1] - cy)
        m = smooth(R + soft, R - soft, q) * (.62 + .38 * smooth(.55 * R, .98 * R, q))
        lay[y0:y1, x0:x1] += (m * amp)[..., None] * col

    if det:
        for i in range(46):  # in the air, thick towards the light
            t = rng.random()
            cx, cy = (sx + rng.normal(0, .24) * w), (sy + abs(rng.normal(0, .20)) * h - .06 * h)
            R = 10 + 62 * rng.random() ** 2.2
            disc(cx, cy, R * k, (.030 + .10 * rng.random() ** 2) * (1.1 - R / 90), cols[rng.integers(0, 3)], max(1.2, R * rng.choice([.05, .10, .3])) * k)
    else:
        for i in range(34):
            cx, cy = rng.random() * w, h * (.02 + .60 * rng.random())
            R = 14 + 74 * rng.random() ** 1.8
            disc(cx, cy, R * k, (.018 + .05 * rng.random() ** 2), cols[1] * (.8, 1, 1), max(1.2, R * rng.choice([.06, .15, .35])) * k)
    img += lay

    # ghosts of the lens on the line through the centre
    if det:
        for t, R, amp, col in ((.55, 26, .05, (.5, 1, .8)), (1.25, 60, .035, (.4, .8, 1)), (1.55, 22, .06, (.7, 1, .7)), (1.85, 110, .025, (.5, .9, 1))):
            lay[:] = 0
            disc(sx + (w / 2 - sx) * t, sy + (h * .56 - sy) * t, R * k, amp, np.array(col, 'f4'), max(1.5, R * .05) * k)
            img += lay

    # grade: a little more colour, corners a little deeper
    g = (img @ np.array([.25, .65, .1], 'f4'))[..., None]
    img = np.maximum(g + (img - g) * 1.10, 0)
    vg = ((xx / w - .5) ** 2 + ((yy / h - .5) * .8) ** 2)[..., None]
    img *= 1 - .22 * smooth(.12, .42, vg)
    return img


def save(img, f):
    rng = np.random.default_rng(1)
    x = tone(img) * 255
    n = rng.random(x.shape[:2] + (1,), 'f4') - rng.random(x.shape[:2] + (1,), 'f4')
    c = rng.random(x.shape, 'f4') - rng.random(x.shape, 'f4')
    x = np.clip(x + .75 * n + .5 * c + .5, 0, 255).astype('u1')
    Image.fromarray(x).save(f, quality=88, subsampling=1, optimize=True, progressive=True)
    print(f, x.shape, os.path.getsize(f) // 1024, 'KB')


def build(name):
    exe = os.path.join(A.work, name)
    src = os.path.join(HERE, name + '.cpp')
    deps = [src] + [os.path.join(HERE, x) for x in os.listdir(HERE) if x.endswith('.h')]
    if not os.path.exists(exe) or os.path.getmtime(exe) < max(map(os.path.getmtime, deps)):
        for x in os.listdir(A.work):  # the sky cache may be from an older program
            if x.startswith('sky-'):
                os.remove(os.path.join(A.work, x))
        subprocess.run(['g++', '-O3', '-march=native', '-ffast-math', '-std=c++20', '-pthread', src, '-o', exe], check=True)
    return exe


def picture(name):
    passes = A.passes or VIEW[name]['passes']
    f = lambda i: os.path.join(A.work, f'{name}-{A.width}-{i}.bin')
    if not A.post:
        exe = build('aero')
        for i in range(A.first, passes):
            subprocess.run([exe, 'render', name, str(A.width), str(A.spp), str(i + 1), f(i), A.work], check=True)
            print(name, 'pass', i + 1, 'of', passes, flush=True)
    ps = [i for i in range(passes) if os.path.exists(f(i))]
    img = sum(load(f(i)) for i in ps) / len(ps)
    aux = sum(load(f(i) + '.aux') for i in ps) / len(ps)
    img = lens(img, aux, name)
    save(img, os.path.join(A.out, name + '.jpg'))


if __name__ == '__main__':
    P = argparse.ArgumentParser()
    P.add_argument('what', nargs='*', default=['home', 'details', 'tile', 'json'])
    P.add_argument('--width', type=int, default=2560)
    P.add_argument('--passes', type=int, default=0, help='default: home 5, details 8')
    P.add_argument('--first', type=int, default=0, help='go on from this pass')
    P.add_argument('--spp', type=int, default=16)
    P.add_argument('--work', default='/tmp/fusion-aero')
    P.add_argument('--out', default=OUT)
    P.add_argument('--post', action='store_true')
    A = P.parse_args()
    os.makedirs(A.work, exist_ok=True)
    os.makedirs(A.out, exist_ok=True)
    for x in A.what:
        if x in VIEW:
            picture(x)
        if x == 'tile':
            import tile
            tile.render().save(os.path.join(A.out, 'tile.png'), optimize=True)
        if x == 'json':
            open(os.path.join(A.out, 'theme.json'), 'w').write(json.dumps(THEME, indent=2) + '\n')
