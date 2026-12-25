# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.

"""check.py <launcher_themes folder>: sizes, corners and the lowest contrast of every pair of colours in all ten themes.
Half-clear fills are laid over every grey value that the picture has (0.1 to 99.9 %)."""
import json
import os
import sys
import numpy as np
from PIL import Image

D = sys.argv[1]
IDS = 'red orange yellow green blue violet pink white grey black'.split()


def rgba(h):
    v = [int(h[i:i + 2], 16) for i in range(1, len(h), 2)]
    return np.array(v[:3], float), (v[3] / 255 if len(v) > 3 else 1.)


def lum(c):
    c = np.asarray(c, float) / 255
    c = np.where(c <= .04045, c / 12.92, ((c + .055) / 1.055) ** 2.4)
    return c @ [.2126, .7152, .0722]


def ratio(a, b):
    a, b = lum(a), lum(b)
    return (np.maximum(a, b) + .05) / (np.minimum(a, b) + .05)


def ramp(r, g):
    return np.stack([np.interp(g, [s for _, s in r], [rgba(c)[0][i] for c, _ in r]) for i in range(3)], -1)


G = {}
for k in ('home', 'details'):
    f = f'{D}/colours/{k}.jpg'
    im = Image.open(f)
    a = np.asarray(im.convert('L')) / 255
    G[k] = np.linspace(*np.percentile(a, [.1, 99.9]), 40)
    print(k, im.size, im.mode, '%d KB' % (os.path.getsize(f) / 1024), 'grey', G[k][[0, -1]].round(2))
t = np.asarray(Image.open(f'{D}/colours/tile.png').convert('LA'))
print('tile', t.shape, Image.open(f'{D}/colours/tile.png').mode, 'alpha: corner', t[0, 0, 1], t[0, -1, 1], t[-1, 0, 1], t[-1, -1, 1], 'edge max', max(t[0, :, 1].max(), t[-1, :, 1].max(), t[:, 0, 1].max(), t[:, -1, 1].max()), 'centre', t[288, 60, 1])


def over(fill, ground):
    c, a = rgba(fill)
    return c * a + ground * (1 - a)


keys, bad = set(), 0
print('%-7s' % 'theme', ' '.join('%7s' % n for n in 'bar card muted button back badge text cur/til cur/bg'.split()), '  key')
for i in IDS:
    j = json.load(open(f'{D}/{i}/theme.json'))
    keys.add(j['key'])
    H, E = ramp(j['home_ramp'], G['home']), ramp(j['details_ramp'], G['details'])
    c = {k: rgba(j[k])[0] for k in 'bar_text card_text card_muted button_text back_text text cursor accent'.split()}
    grad = lambda k: np.stack([rgba(j[k][0])[0] * (1 - u) + rgba(j[k][1])[0] * u for u in np.linspace(0, 1, 20)])
    v = [ratio(c['bar_text'], over(j['bar'], H)).min(), ratio(c['card_text'], over(j['card'], E)).min(), ratio(c['card_muted'], over(j['card'], E)).min(),
         ratio(c['button_text'], grad('button')).min(), ratio(c['back_text'], grad('back')).min(), ratio([255] * 3, c['accent'])]
    bad += sum(x < 4.5 for x in v)
    v += [np.median(ratio(c['text'], E)), ratio(c['cursor'], ramp(j['tile_ramp'], np.array([.88]))[0]), np.median(ratio(c['cursor'], over(j['panel'], H)))]
    for k in ('home_ramp', 'details_ramp', 'tile_ramp'):
        s = [q for _, q in j[k]]
        assert s == sorted(s) and s[0] == 0 and s[-1] == 1 and 2 <= len(s) <= 8
    print('%-7s' % i, ' '.join('%7.2f' % x for x in v), '%5d' % j['key'])
print('all keys different:', len(keys) == 10, '; pairs under 4.5:', bad)
