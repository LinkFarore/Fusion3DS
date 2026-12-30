# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.
"""Contact sheets.  python3 show.py KIND NUMBERS [FILE.py ...]    e.g.  python3 show.py eye 0-11      python3 show.py hair 33,34,40      python3 show.py face all
KIND: eye brow mouth mustache glasses mole nose beard stubble wrinkle makeup face hair. Writes ../out/KIND-....png (its path is printed). Files to load: all of ../art, or only the ones you name (faster, and safe while others are writing theirs).
"""

import sys, os, math

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import registry, scene, layout, place
from scene import *
from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
BG = (222, 232, 238)
F = ImageFont.load_default(15)


def numbers(t, kind, P):
    if t == "all":
        return sorted(P[kind])
    o = []
    for q in t.split(","):
        a, _, b = q.partition("-")
        o += range(int(a), int(b or a) + 1)
    return o


def flat(kind, p, w=150):
    im = p.get()
    k = dict(eye=0.93, brow=0.955, mouth=0.77, mole=1.055, noseline=1).get(kind, 1)
    if kind == "eye":
        im = eye_tint(im, 2)
    elif kind == "mouth":
        im = mouth_tint(im, 1)
    elif kind in ("brow", "mustache"):
        im = paint(im, HAIR[1])
    elif kind in ("noseline", "mole"):
        im = paint(im, (20, 16, 16))
    elif kind == "glasses":
        im = paint(im, (24, 24, 24))
    if kind in ("mustache", "glasses"):
        q = Image.new("RGBA", (im.width * 2, im.height))
        q.paste(im, (0, 0))
        q.paste(mirror(im), (im.width, 0))
        im = q.resize((w, int(w * (1.066 if kind == "mustache" else 0.5))), Image.BICUBIC)
    else:
        im = im.resize((w, int(w * k)), Image.BICUBIC)
    c = Image.new("RGBA", im.size, (255, 211, 173, 255))
    c.alpha_composite(im)
    return c


def cell(kind, n, P, opt):
    p = P[kind].get(n)
    std = {
        k: P[k].get(v)
        for k, v in dict(eye=2, brow=6, mouth=23, nose=1, noseline=1, face=0, hair=33).items()
        if v in P[k] and k != "hair"
    }
    if p is None:
        im = Image.new("RGBA", (160, 40), BG + (255,))
        ImageDraw.Draw(im).text((6, 10), f"{n}: missing", fill="red", font=F)
        return im
    big = dict(W=230, H=230, scale=3.35, mid=(0, 32), bg=BG)
    turn = 0.62
    extra = {}
    if kind in ("eye", "brow", "mouth", "mole", "mustache", "glasses"):
        q = {**std, kind: p}
        ims = [flat(kind, p), head_view(q, **big)]
    elif kind == "nose":
        q = {**std, "nose": p, "noseline": P["noseline"].get(n)}
        ims = [head_view(q, **{**big, "W": 200}, yaw=y) for y in (0, turn, 1.5)]
    elif kind == "face":
        q = {**std, "face": p}
        ims = [head_view(q, **{**big, "W": 200}, yaw=y) for y in (0, turn, 1.5)]
    elif kind in ("wrinkle", "makeup", "stubble"):
        q = {**std, kind: p}
        ims = [head_view(q, **big, yaw=y) for y in (0, turn)]
    elif kind == "beard":
        q = {**std, "beard": p}
        ims = [head_view(q, **{**big, "mid": (0, 28)}, yaw=y) for y in (0, turn, 1.5)]
    else:
        q = {**std, "hair": p}
        m = place.hair(p.get())
        lo = m.v[:, 1].min()
        hi = max(m.v[:, 1].max(), 66)
        span = hi - min(lo, -6) + 4
        wide = max(np.abs(m.v[:, 0]).max(), np.abs(m.v[:, 2]).max()) * 2 + 6
        sc = min(200 / span, 190 / wide, 3.4)
        ims = [
            head_view(q, W=190, H=215, scale=sc, mid=(0, (hi + min(lo, -6)) / 2), bg=BG, yaw=y)
            for y in (0, turn, 1.5708, math.pi)
        ]
    W = sum(i.width for i in ims) + 4 * (len(ims) - 1)
    H = max(i.height for i in ims) + 20
    c = Image.new("RGBA", (W, H), BG + (255,))
    x = 0
    for i in ims:
        c.paste(i, (x, 20))
        x += i.width + 4
    t = f"{n}: {p.name}"
    if kind in ("eye", "brow", "mouth"):
        a = np.asarray(p.get())[..., 3]
        e = max(a[:, :3].max(), a[:, -3:].max(), a[:2].max(), a[-2:].max())
        t += "   TOO CLOSE TO THE EDGE" if e > 40 else ""
    if kind == "hair":
        t += f"   ({p.get().count()} points)"
    if kind == "nose":
        t += f"   ({len(p.get().v)} points)"
    ImageDraw.Draw(c).text((4, 1), t, fill=(20, 20, 60), font=F)
    return c


def main(kind, nums, files=()):
    P = registry.load(HERE + "/../art", files or None)
    N = numbers(nums, kind, P)
    cs = []
    for n in N:
        try:
            cs.append(cell(kind, n, P, None))
        except Exception as x:
            import traceback

            traceback.print_exc()
            im = Image.new("RGBA", (300, 40), BG + (255,))
            ImageDraw.Draw(im).text((6, 10), f"{n}: {x!r}"[:60], fill="red", font=F)
            cs.append(im)
    w = max(c.width for c in cs) + 8
    h = max(c.height for c in cs) + 8
    cols = max(1, min(len(cs), 1600 // w))
    W = Image.new("RGB", (cols * w, -(-len(cs) // cols) * h), (150, 165, 175))
    for i, c in enumerate(cs):
        W.paste(c, (i % cols * w + 4, i // cols * h + 4))
    os.makedirs(HERE + "/../out", exist_ok=True)
    o = os.path.abspath(f'{HERE}/../out/{kind}-{nums.replace(",","_")}.png')
    W.save(o)
    print(o, W.size)
    return o


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2], sys.argv[3:])
