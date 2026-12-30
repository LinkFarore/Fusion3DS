# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.
"""python3 final.py 33,34,40 FILE.py ...   hairstyles as they end up in games: made smaller by a program, because all 132 share little room.
Extras (hats, ties) have room for about 185 points; with more, pieces get lost.
Shows front, both half sides and back. Look for holes, ragged edges and loose splinters: they come from shapes that are too fine or too thin. Broad, simple shapes survive best. Writes ../out/final-....png
"""

import sys, os

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)) + "/../small")
from slim import *
import registry
from show import numbers, HERE as H, BG, F
from scene import *
from PIL import Image, ImageDraw

use_head(registry.load(H + "/../art")["face"][0].get())


def little_extras(h, most=3090):
    q = merge(h.extras)
    d = getattr(q, "d", np.ones(len(q.v)))
    q.t = np.c_[d.clip(0, 1), np.zeros(len(q.v))]
    r = within(q, most, 0.3)
    r.d = r.t[:, 0]
    n = (len(q.v), len(r.v))
    h.extras = [r]
    return n


def little(h, most=2350):
    h.done = None
    m = h.mesh(700)
    h.done = None
    hide = joint([HIDE, *h.extras]) if h.extras else None
    b = base(m, False, hide)
    ref = pictures(b)
    r = []
    for e in (0.35, 0.55, 0.8, 1.1, 1.5, 2.1, 2.9):
        for l in (0.2, 0.5):
            q = small(b, e, inner=4, need=50, hide=hide, line=l)
            s = size(q)
            if s <= most:
                r.append((difference(ref, pictures(q, q.outer)), s, q))
        if len(r) > 3:
            break
    return min(r, key=lambda x: x[0]) if r else (999, size(q), q)


if __name__ == "__main__":
    P = registry.load(H + "/../art", sys.argv[2:] or None)
    N = [n for n in numbers(sys.argv[1], "hair", P) if n != 30]
    cs = []
    for n in N:
        h = P["hair"][n].get()
        d, s, q = little(h)
        e = little_extras(h) if h.extras else None
        h.fit = place.tall(q)
        lo = min(h.fit.v[:, 1].min(), -6)
        hi = max(h.fit.v[:, 1].max(), 66)
        wide = max(np.abs(h.fit.v[:, 0]).max(), np.abs(h.fit.v[:, 2]).max()) * 2 + 6
        sc = min(260 / (hi - lo + 4), 250 / wide, 4.2)
        std = {
            k: P[k].get(v)
            for k, v in dict(eye=2, brow=6, mouth=23, nose=1, noseline=1, face=0).items()
            if v in P[k]
        }
        ims = [
            head_view(
                {**std, "hair": P["hair"][n]},
                W=250,
                H=275,
                scale=sc,
                mid=(0, (hi + lo) / 2),
                bg=BG,
                yaw=y,
            )
            for y in (0, 0.62, -0.62, math.pi)
        ]
        c = Image.new("RGB", (1012, 295), BG)
        x = 0
        for i in ims:
            c.paste(i.convert("RGB"), (x, 20))
            x += 254
        t = f'{n}: {P["hair"][n].name}   difference {d:.0f}'
        t += "   (a lot is lost: simpler shapes would help)" if d > 90 else ""
        t += f"   extras: {e[0]} points, {e[1]} left" if e else ""
        ImageDraw.Draw(c).text((4, 1), t, fill=(20, 20, 60), font=F)
        cs.append(c)
        print(t)
    W = Image.new("RGB", (1012 * min(2, len(cs)), 295 * -(-len(cs) // 2)), (150, 165, 175))
    for i, c in enumerate(cs):
        W.paste(c, (i % 2 * 1012, i // 2 * 295))
    o = os.path.abspath(f'{H}/../out/final-{sys.argv[1].replace(",","_")}.png')
    os.makedirs(H + "/../out", exist_ok=True)
    W.save(o)
    print(o, W.size)
