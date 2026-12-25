# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.

"""Metalheart: makes home.jpg, details.jpg, tile.png and theme.json of the launcher theme "metalheart".

    python3 make.py                      everything, full size, into dist/launcher_themes/metalheart
    python3 make.py details --scale .25  one picture (home, details or tile), small and noisy, for a look
    options: --work DIR (raw renders and meshes are kept there and reused), --out DIR, --threads N,
             --samples F (factor on the samples), --keep (use the raw renders that are already there)

Needs Python 3 with numpy and Pillow, and g++ on an x86-64 machine with AVX2. sculptor.cpp + scenes.h is the
path tracer with the sculptures; this file runs it and adds backdrop, smoke, light shafts, dust,
scratches, bloom, grading and grain. All seeds are fixed. The art was made with g++ 13 on an
AVX-512 machine; another compiler gives the same picture with other grain. A full run took about 20 minutes with
2 threads on an idle machine (details 9, home 8, tile 4) and needs about 4 GB of memory and 1.5 GB in the work folder.
"""
import argparse, hashlib, json, math, os, subprocess, sys, tempfile
import numpy as np
from PIL import Image, ImageDraw, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
F32 = np.float32


# ------------------------------------------------------------------ small image tools
def resize(a, w, h, how=Image.BICUBIC):
    if a.ndim == 3: return np.dstack([resize(a[..., i], w, h, how) for i in range(a.shape[2])])
    return np.asarray(Image.fromarray(a.astype(F32), 'F').resize((w, h), how), F32)

def blur(a, s, sx=None):
    """gaussian; wide ones on a smaller copy"""
    if a.ndim == 3: return np.dstack([blur(a[..., i], s, sx) for i in range(a.shape[2])])
    sx = s if sx is None else sx; h, w = a.shape; k = max(1, int(min(s, sx) / 3))
    if k > 1: return resize(blur(resize(a, max(8, w // k), max(8, h // k), Image.BOX), s / k, sx / k), w, h)
    def ax(b, s):  # along the last axis, edges repeated
        if s < .2: return b
        r = int(3 * s + 1); x = np.arange(-r, r + 1); g = np.exp(-x * x / (2 * s * s)); g /= g.sum(); n = b.shape[1]
        p = np.pad(b, ((0, 0), (r, r)), 'edge'); m = 1 << int(math.ceil(math.log2(p.shape[1] + 2 * r)))
        return np.fft.irfft(np.fft.rfft(p, m, axis=1) * np.fft.rfft(g, m), m, axis=1)[:, 2 * r:2 * r + n].astype(F32)
    return ax(ax(a, sx).T, s).T

def sample(a, x, y):
    """bilinear lookup in pixels, wrapped"""
    h, w = a.shape[:2]; xf = np.floor(x); yf = np.floor(y); u = (x - xf).astype(F32); v = (y - yf).astype(F32)
    x0 = xf.astype(np.int32) % w; y0 = yf.astype(np.int32) % h; x1 = (x0 + 1) % w; y1 = (y0 + 1) % h
    return (a[y0, x0] * (1 - u) + a[y0, x1] * u) * (1 - v) + (a[y1, x0] * (1 - u) + a[y1, x1] * u) * v

def sstep(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1); return t * t * (3 - 2 * t)

def noise(rng, w, h, cells, octaves=5, gain=.5, stretch=(1, 1)):
    """sum of bicubic noise, about -1..1; cells = features over the width"""
    out = np.zeros((h, w), F32); amp = 1; tot = 0
    for o in range(octaves):
        cx = max(2, int(cells * stretch[0] * 2 ** o)); cy = max(2, int(cells * stretch[1] * h / w * 2 ** o))
        if cx > w * 1.5 and cy > h * 1.5: break
        g = rng.standard_normal((cy + 6, cx + 6)).astype(F32); s = Image.fromarray(g, 'F')
        fx = rng.random(); fy = rng.random()
        out += amp * np.asarray(s.resize((w, h), Image.BICUBIC, box=(2 + fx, 2 + fy, 2 + fx + cx, 2 + fy + cy)), F32); tot += amp * amp; amp *= gain
    return out / math.sqrt(tot) * .6

def smoke(rng, w, h, cells=2.2, steps=46, pull=1.0, drift=(0, 0)):
    """noise carried along a divergence-free flow until it hangs in veils and threads"""
    W, H = 1280, 720
    psi = noise(rng, W, H, cells * 1.3, 4, .48); vy = -np.gradient(psi, axis=1) * 90; vx = np.gradient(psi, axis=0) * 90
    vx = vx + drift[0]; vy = vy + drift[1]
    y, x = np.mgrid[0:H, 0:W].astype(F32); X = x.copy(); Y = y.copy()
    for i in range(steps):
        X -= sample(vx, X, Y) * pull; Y -= sample(vy, X, Y) * pull
    d = noise(rng, W, H, cells * 3, 5, .55); d2 = noise(rng, W, H, cells * 9, 3, .5)
    # the noise is not periodic: fold the coordinates back instead of wrapping
    fold = lambda v, n: np.abs((v + n) % (2 * n) - n).clip(0, n - 1.001)
    s = sample(d, fold(X, W), fold(Y, H)) * .8 + sample(d2, fold(X, W), fold(Y, H)) * .35
    return resize(blur(s, .8), w, h)


# ------------------------------------------------------------------ the renderer
class Job:
    def __init__(s, a): s.a = a; s.bin = None
    def render(s, scene, w, h, spp, cell, passes=1, tol=.01):
        a = s.a; acc = None
        if s.bin is None:
            s.bin = os.path.join(a.work, 'sculptor')
            subprocess.run(['g++', '-O3', '-march=native', '-ffast-math', '-fopenmp', '-std=c++17', '-w', os.path.join(HERE, 'sculptor.cpp'), '-o', s.bin], check=True)
        mark = hashlib.md5(b''.join(open(os.path.join(HERE, f), 'rb').read() for f in ('scenes.h', 'sculptor.cpp'))).hexdigest()[:8]  # an old mesh must not serve a changed sculpture
        mesh = os.path.join(a.work, f'{scene}-{cell:g}-{mark}.mesh')
        ys = []
        for p in range(passes):  # short runs that add up
            raw = os.path.join(a.work, f'{scene}-{w}-{spp}-{p}.raw')
            if not (a.keep and os.path.exists(raw)):
                subprocess.run([s.bin, scene, str(w), str(h), str(spp), str(cell), raw, str(a.threads)], check=True, env=dict(os.environ, MESH=mesh, PASS=str(p), TOL=str(tol)))
            r = np.fromfile(raw, F32).reshape(h, w, 6); ys.append(np.log1p(r[..., :3] * 4)); acc = r if acc is None else acc + r
        r = acc / passes; al = r[..., 3]; r[..., 4] = np.where(al > 1e-3, r[..., 4] / np.maximum(al, 1e-3), 99)
        if passes > 1:
            keep = sstep(.9, 1, r[..., 5])[..., None]  # brushed plate keeps its texture
            r[..., :4] = r[..., :4] * keep + denoise(r[..., :4], np.var(np.stack(ys), 0, ddof=1) / passes) * (1 - keep)
        return r


def box(a, n):
    """mean over n x n"""
    r = n // 2; c = np.cumsum(np.pad(a, ((r + 1, r), (0, 0)), 'edge'), 0, np.float64); a = (c[n:] - c[:-n]) / n
    c = np.cumsum(np.pad(a, ((0, 0), (r + 1, r)), 'edge'), 1, np.float64); return ((c[:, n:] - c[:, :-n]) / n).astype(F32)

def denoise(c, var, R=4, k=.55):
    """non-local means steered by the noise that the separate runs show: grain goes, reflections stay (after Rousselle et al. 2012)"""
    y = np.log1p(c[..., :3] * 4); v = np.dstack([box(var[..., i], 7) for i in range(3)]) + 1e-6; acc = np.zeros_like(c); tot = np.zeros(c.shape[:2], F32)
    for j in range(-R, R + 1):
        for i in range(-R, R + 1):
            sh = lambda q: np.roll(q, (j, i), (0, 1))
            if i or j:
                v2 = sh(v); d = ((y - sh(y)) ** 2 - (v + np.minimum(v, v2))) / (k * k * (v + v2) + 1e-5); w = np.exp(-np.maximum(box(d.mean(2), 3), 0)) * math.exp(-(i * i + j * j) / (2. * (R * .7) ** 2))
            else: w = np.ones_like(tot)
            tot += w; acc += sh(c) * w[..., None]
    return acc / tot[..., None]


# ------------------------------------------------------------------ film
def film(c, rng, exposure=1.0, bloom=.10, streak=.014, grain=.016, vignette=.45, ca=.0007, cool=1.0):
    h, w, _ = c.shape; k = w / 2560
    if ca:  # the lens spreads colour towards the corners
        y, x = np.mgrid[0:h, 0:w].astype(F32); cx, cy = w / 2, h / 2
        for i, f in ((0, 1 + ca), (2, 1 - ca)):
            X = np.clip((x - cx) / f + cx, 0, w - 1.01); Y = np.clip((y - cy) / f + cy, 0, h - 1.01); c[..., i] = sample(c[..., i], X, Y)
    hot = np.maximum(c - .9, 0); hot = hot / (1 + .12 * hot)
    g = sum(blur(hot, s * k) * q for s, q in ((4, .30), (14, .28), (48, .25), (150, .17)))
    st = blur(np.maximum(c - 2.5, 0) / 1, 1.6 * k, 170 * k) * np.array([.85, .95, 1.1], F32)
    c = c + g * bloom * 10 * .35 + st * streak * 10
    y, x = np.mgrid[0:h, 0:w].astype(F32); r2 = ((x / w - .5) ** 2 + ((y / h - .5) * .8) ** 2) * 4
    c = c * (1 - vignette * sstep(.25, 1.5, r2))[..., None] * exposure
    c = np.maximum(c, 0); lum = c @ np.array([.2126, .7152, .0722], F32)
    c = lum[..., None] + (c - lum[..., None]) * .94
    c = c * (2.51 * c + .03) / (c * (2.43 * c + .59) + .14)  # filmic shoulder
    c = np.clip(c, 0, 1); c = np.where(c < .0031308, c * 12.92, 1.055 * c ** (1 / 2.4) - .055)
    c = c + .16 * (c * c * (3 - 2 * c) - c)
    l = (c @ np.array([.3, .59, .11], F32))[..., None]
    c = c + (1 - l) ** 3 * np.array([-.004, .004, .013], F32) * cool + l ** 2 * np.array([.008, .002, -.008], F32)
    n = blur(rng.standard_normal((h, w)).astype(F32), .55 * max(k, .5)) * 1.7; n2 = rng.standard_normal((h, w, 3)).astype(F32)
    c = c + (n[..., None] * .85 + n2 * .22) * grain * (.35 + 1.0 * l * (1 - l) * 2.2)
    return np.clip(c + (rng.random((h, w, 3), F32) - .5) / 255, 0, 1)

def despeckle(c, lim=1.7):
    """a pixel that outshines all its neighbours is a stray path, not a highlight"""
    l = c.max(2); p = np.pad(l, 1, 'edge'); h, w = l.shape; n = np.sort(np.stack([p[1 + j:1 + j + h, 1 + i:1 + i + w] for j in (-1, 0, 1) for i in (-1, 0, 1) if i or j]), 0)
    top = n[6] * lim + .02; low = n[1] / lim - .01; f = np.where(l > top, top / np.maximum(l, 1e-6), np.where(l < low, np.minimum(low / np.maximum(l, 1e-3), 3), 1)); return c * f[..., None]

def save_jpg(c, path, q=88):
    im = Image.fromarray((c * 255 + .5).astype(np.uint8))
    while True:
        im.save(path, quality=q, subsampling=2, optimize=True)
        if os.path.getsize(path) < 900_000 or q < 80: break
        q -= 2
    print(path, im.size, 'quality', q, os.path.getsize(path) // 1024, 'KB', flush=True)


def scratches(rng, w, h, n, ang, spread, lmin, lmax, wmax):
    """hairs and scrapes: bent, broken, uneven in depth"""
    S = 2; im = Image.new('L', (w * S, h * S), 0); d = ImageDraw.Draw(im); k = w * S / 5120
    for i in range(n):
        a = ang + rng.normal() * spread; L = (lmin + (lmax - lmin) * rng.random() ** 3) * k; x = rng.random() * w * S; y = rng.random() * h * S; b = rng.normal() * .25; g = int(50 + 205 * rng.random() ** 2); wd = max(1, int(round((1 + wmax * rng.random() ** 5) * k)))
        m = 14; px, py = x, y
        for j in range(m):
            a2 = a + b * j / m; qx = px + math.cos(a2) * L / m; qy = py + math.sin(a2) * L / m
            if rng.random() < .86: d.line((px, py, qx, qy), fill=int(g * math.sin(math.pi * (j + .7) / (m + .4))), width=wd)
            px, py = qx, qy
    return np.asarray(im.resize((w, h), Image.BOX), F32) / 255

def motes(rng, w, h, n, rmin, rmax, soft):
    """dust that floats: small discs out of focus"""
    S = 2; im = np.zeros((h, w), F32); k = w / 2560
    for i in range(n):
        r = (rmin + (rmax - rmin) * rng.random() ** 4) * k; x = rng.random() * w; y = rng.random() * h; b = .25 + rng.random() ** 2; R = int(r + 3)
        x0, y0 = int(x) - R, int(y) - R; yy, xx = np.mgrid[y0:y0 + 2 * R + 1, x0:x0 + 2 * R + 1]; dd = np.hypot(xx - x, yy - y); m = np.clip((r - dd) / max(1, r * soft) + .5, 0, 1) * (.65 + .35 * (dd / max(r, .1)) ** 2) * b / (1 + r * .25)
        ys = slice(max(0, y0), min(h, y0 + 2 * R + 1)); xs = slice(max(0, x0), min(w, x0 + 2 * R + 1)); im[ys, xs] += m[ys.start - y0:ys.stop - y0, xs.start - x0:xs.stop - x0].astype(F32) if ys.stop > ys.start and xs.stop > xs.start else 0
    return im

def along(c, m, ang, s, n=17):
    """blur inside the mask along one direction: takes the grain out of brushed metal and leaves its lines"""
    h, w = m.shape; y, x = np.mgrid[0:h, 0:w].astype(F32); dx, dy = math.cos(ang), math.sin(ang); acc = np.zeros_like(c); tot = np.zeros((h, w), F32) + 1e-6
    for i in range(n):
        t = (i - (n - 1) / 2) / ((n - 1) / 2) * 2; q = math.exp(-t * t / 2); X = np.clip(x + dx * t * s, 0, w - 1.01); Y = np.clip(y + dy * t * s, 0, h - 1.01); q = q * sample(m, X, Y); tot += q
        for j in range(3): acc[..., j] += q * sample(c[..., j], X, Y)
    return c + (acc / tot[..., None] - c) * (m * (m > .98))[..., None]

def shafts(light, cx, cy, reach=.55, n=48):
    """light that streams past the sculpture: a zoom blur away from the lamp"""
    h, w = light.shape; W, H = w // 4, h // 4; a = resize(light, W, H, Image.BOX); y, x = np.mgrid[0:H, 0:W].astype(F32); acc = np.zeros_like(a); tot = 0
    for i in range(n):
        f = 1 - reach * i / n; q = math.exp(-2.2 * i / n); acc += q * sample(a, np.clip((x - cx * W) * f + cx * W, 0, W - 1.01), np.clip((y - cy * H) * f + cy * H, 0, H - 1.01)); tot += q
    return resize(blur(acc / tot, 1.2), w, h)


def linework(w, h, cx, cy, seed):
    """the draughtsman's layer: broken arcs, ticks, crosses and a dotted field around the knot"""
    rng = np.random.default_rng(seed); S = 2; k = w * S / 2560; im = Image.new('L', (w * S, h * S), 0); d = ImageDraw.Draw(im); X, Y = cx * w * S, cy * h * S
    for rad, wd, g in ((430, 3, 120), (446, 9, 60), (610, 2, 110), (842, 3, 90), (866, 2, 60), (1130, 3, 80), (1420, 14, 34), (1452, 2, 70)):
        a = rng.random() * 360
        for _ in range(int(rng.integers(3, 6))):
            e = a + rng.uniform(18, 95); R = rad * k; d.arc((X - R, Y - R, X + R, Y + R), a, e, fill=g, width=max(1, round(wd * k)))
            for t in (a, e): c, s = math.cos(math.radians(t)), math.sin(math.radians(t)); d.line((X + c * (R - 12 * k), Y + s * (R - 12 * k), X + c * (R + 12 * k), Y + s * (R + 12 * k)), fill=g, width=max(1, round(2 * k)))
            a = e + rng.uniform(10, 70)
    for t in np.arange(0, 360, 1.5):  # a scale along one ring
        if 20 < (t + 200) % 360 < 140: c, s = math.cos(math.radians(t)), math.sin(math.radians(t)); r0 = 866 * k; r1 = r0 + (26 if round(t / 1.5) % 5 == 0 else 12) * k; d.line((X + c * r0, Y + s * r0, X + c * r1, Y + s * r1), fill=95, width=max(1, round(2 * k)))
    for i in range(9):  # register crosses
        for j in range(5):
            if rng.random() < .55: x, y = (160 + i * 280) * k, (110 + j * 305) * k; q = 11 * k; d.line((x - q, y, x + q, y), fill=120, width=max(1, round(2 * k))); d.line((x, y - q, x, y + q), fill=120, width=max(1, round(2 * k)))
    for gx, gy, nx, ny in ((150, 1200, 14, 6), (2060, 90, 18, 5)):
        for i in range(nx):
            for j in range(ny): x, y = (gx + i * 18) * k, (gy + j * 18) * k; q = 2.4 * k; d.rectangle((x - q, y - q, x + q, y + q), fill=130)
    return np.asarray(im.resize((w, h), Image.BOX), F32) / 255


# ------------------------------------------------------------------ details.jpg
def details(job):
    a = job.a; w = int(2560 * a.scale) // 8 * 8; h = w * 9 // 16; full = a.scale >= .99; rng = np.random.default_rng(1999)
    r = job.render('hero', w, h, max(4, int(64 * a.samples)), .0042 if full else .012, 4 if full else 1, .011 if full else .025)
    L = despeckle(r[..., :3]); A = np.clip(r[..., 3], 0, 1); k = w / 2560
    y, x = np.mgrid[0:h, 0:w].astype(F32); u = x / w; v = y / h; asp = h / w
    sm = smoke(rng, w, h, 1.9, 46, 1.0, (.5, .35)); sm2 = smoke(rng, w, h, 3.4, 40, 1.0, (.6, .4))
    lx, ly = .60, .30; d = np.hypot(u - lx, (v - ly) * asp * 1.15); d = d * (1 + .25 * sm)
    glow = np.exp(-(d / .17) ** 1.4) * .85 + np.exp(-(d / .40) ** 1.5) * .17
    lit = glow * (.30 + 1.15 * sstep(-.6, 1.1, sm) + .5 * sstep(-.3, 1.2, sm2))
    ray = shafts(np.clip(lit * (1 - A) ** 1.5, 0, 4), lx, ly)
    warm = np.exp(-((u - .80) ** 2 + ((v - .92) * asp * 1.3) ** 2) / .055) * (.45 + .8 * sstep(-.6, 1, sm2))
    cold = np.exp(-((u - .04) ** 2 + ((v - .18) * asp) ** 2) / .06) * (.4 + .8 * sstep(-.6, 1, sm))
    col = lambda *q: np.array(q, F32)
    bg = col(.010, .0125, .016) * (1 + .5 * sm[..., None]) + (lit * .62 + ray * .55)[..., None] * col(.30, .37, .44) + warm[..., None] * col(.30, .085, .014) + cold[..., None] * col(.030, .046, .066)
    # wear on the backdrop: stains, scrapes, specks
    st = noise(rng, w, h, 5, 6, .62); gr = noise(rng, w, h, 60, 5, .7); bg *= (1 + .22 * np.clip(st, -1.5, 1.5) * .8 + .10 * gr)[..., None]
    sc = scratches(rng, w, h, 420, -.62, .22, 60, 1500, 4); bg *= (1 + 1.1 * sc * sstep(-.3, .8, st))[..., None]
    ln = linework(w, h, .50, .46, 5) * (.35 + .65 * sstep(-.5, .7, noise(rng, w, h, 14, 5, .7)))  # printed thin, worn off in places
    bg += ln[..., None] * (col(.10, .125, .15) + bg * .9) * .8
    c = L + (1 - A)[..., None] * bg
    c = c + (motes(rng, w, h, 420, .8, 4, .8)[..., None] * col(.8, .95, 1.1) * .5 + motes(rng, w, h, 34, 6, 26, .12)[..., None] * col(.55, .75, 1.0) * .16) * (.12 + glow + warm * .6)[..., None]
    # held back under the tile, where the launcher writes on the picture: in a wide window and, further in, in a 4:3 one
    for cu, cv, su, sv, q in ((.195, .695, .15, .075, .76), (.278, .597, .11, .055, .66)):
        m = np.exp(-(((u - cu) / su) ** 2 + ((v - cv) / sv) ** 2) ** 1.4)[..., None]; c = c * (1 - q * m) / (1 + 2.2 * m * c)  # highlights give way more than the rest
    c = film(c, rng, 1.15)
    save_jpg(c, os.path.join(a.out, 'details.jpg'))


# ------------------------------------------------------------------ home.jpg
def home(job):
    a = job.a; w = int(2560 * a.scale) // 8 * 8; h = w * 9 // 16; full = a.scale >= .99; rng = np.random.default_rng(2002)
    r = job.render('home', w, h, max(4, int(64 * a.samples)), .0035 if full else .010, 3 if full else 1, .010 if full else .025)
    c = despeckle(r[..., :3]); y, x = np.mgrid[0:h, 0:w].astype(F32); u = x / w; v = y / h; col = lambda *q: np.array(q, F32)
    P = r[..., 5]; k = w / 2560; upper = (x - w / 2) * .5038 + (y - h / 2) * .8638 < 0  # which of the two plates
    for side, ang in ((upper, -math.atan2(.60, .80)), (~upper, math.atan2(.36, .93))):
        c = along(c, np.where(side, P, 0).astype(F32), ang, 12 * k)
        t = blur(rng.standard_normal((2048, 512)).astype(F32), .5, .01); ca, sa = math.cos(ang), math.sin(ang); fine = sample(t, (ca * x + sa * y) / (110 * k), (ca * y - sa * x) / k) + .7 * sample(t, (ca * x + sa * y) / (37 * k) + 91, (ca * y - sa * x) / (2.6 * k))
        c *= (1 + .085 * np.clip(fine, -2.5, 2.5) * np.where(side, P, 0))[..., None]
    sm = smoke(rng, w, h, 2.0, 46, 1.0, (.5, .3)); sm2 = smoke(rng, w, h, 3.6, 40, 1.0, (.6, .4)); st = noise(rng, w, h, 5, 6, .62)
    veil = sstep(-.45, 1.0, sm) ** 1.4; wisp = sstep(-.2, 1.1, sm2)
    corner = np.exp(-((u - .02) ** 2 + ((v - 1.0) * .56) ** 2) / .085) + np.exp(-((u - 1.0) ** 2 + ((v + .0) * .56) ** 2) / .085)
    fog = corner * (.25 + 1.5 * veil + .5 * wisp) + .30 * veil * wisp + .12 * veil  # smoke that hangs in the two corners and thins out over the plates
    heat = np.exp(-((((u - .5) * 16 * .5038 + (v - .5) * 9 * .8638) / .75) ** 2)) * sstep(.15, .5, np.abs(u - .5)) * (.2 + wisp)
    c = c * (1 - .34 * np.clip(fog, 0, 1))[..., None] + fog[..., None] * col(.062, .076, .092) + (heat * .035)[..., None] * col(1, .30, .05)
    c *= (1 + .10 * np.clip(st, -1.5, 1.5))[..., None]
    c += scratches(rng, w, h, 260, -.45, .5, 40, 900, 3)[..., None] * col(.05, .055, .062) * sstep(-.4, .8, st)[..., None]
    c = film(c, rng, 1.25, vignette=.5, grain=.014)
    save_jpg(c, os.path.join(a.out, 'home.jpg'))


# ------------------------------------------------------------------ tile.png
def tile(job):
    a = job.a; w = 576; full = a.samples >= .99; rng = np.random.default_rng(3)
    r = job.render('tile', w, w, max(16, int(600 * a.samples)), .01, 3 if full else 1, .0025)
    A = np.clip(r[..., 3], 0, 1); c = r[..., :3] / np.maximum(A, 1e-3)[..., None]
    c = c * 1.15; c = np.clip(c * (2.51 * c + .03) / (c * (2.43 * c + .59) + .14), 0, 1); c = np.where(c < .0031308, c * 12.92, 1.055 * c ** (1 / 2.4) - .055)
    c = np.clip(c + rng.standard_normal((w, w, 1)) * .006 + (rng.random((w, w, 3)) - .5) / 255, 0, 1)
    # soft shadow in the margin, a little lower than the frame
    y, x = np.mgrid[0:w, 0:w].astype(F32); q = lambda cy, hf, rr: np.hypot(np.maximum(np.abs(x - 287.5) - hf + rr, 0), np.maximum(np.abs(y - cy) - hf + rr, 0)) - rr
    d = q(292, 262, 92); sh = .62 * (1 - sstep(-14, 20, d)) ** 1.3; edge = np.minimum(np.minimum(x, w - 1 - x), np.minimum(y, w - 1 - y)); sh *= sstep(0, 9, edge)
    al = A + (1 - A) * sh; out = c * (A / np.maximum(al, 1e-4))[..., None]
    im = np.dstack([out, al]); Image.fromarray((np.clip(im, 0, 1) * 255 + .5).astype(np.uint8), 'RGBA').save(os.path.join(a.out, 'tile.png'), optimize=True)
    print('tile.png', os.path.getsize(os.path.join(a.out, 'tile.png')) // 1024, 'KB', flush=True)


THEME = {
    "name": "Metalheart", "sounds": "metalheart",
    "panel": "#0a0d1159", "panel_border": "#b9c6d44d", "slot": "#00000052",
    "bar": "#11151bc4", "bar_text": "#e4ebf2", "text": "#f3f6f9", "text_shadow": "#000000b3",
    "cursor": "#ff8f2e", "cursor_glow": "#ffd9ae",
    "button": ["#ffa24a", "#dd6410"], "button_text": "#1b0b02", "button_border": "#ffdcb8b3",
    "back": ["#5a6570", "#2b323a"], "back_text": "#f5f8fa",
    "card": "#0b0f14cc", "card_text": "#eef3f7", "card_muted": "#a9b7c4", "accent": "#bd4f08"}

def theme(job):
    with open(os.path.join(job.a.out, 'theme.json'), 'w') as f: json.dump(THEME, f, indent=2); f.write('\n')


def main():
    p = argparse.ArgumentParser(); p.add_argument('what', nargs='*'); p.add_argument('--scale', type=float, default=1); p.add_argument('--samples', type=float, default=1); p.add_argument('--threads', type=int, default=2)
    p.add_argument('--work', default=os.path.join(tempfile.gettempdir(), 'metalheart')); p.add_argument('--out', default=os.path.join(HERE, '../../../dist/launcher_themes/metalheart')); p.add_argument('--keep', action='store_true')
    a = p.parse_args(); os.makedirs(a.work, exist_ok=True); os.makedirs(a.out, exist_ok=True); job = Job(a)
    todo = {'home': home, 'details': details, 'tile': tile, 'json': theme}
    for n in a.what or list(todo): todo[n](job)

if __name__ == '__main__': main()
