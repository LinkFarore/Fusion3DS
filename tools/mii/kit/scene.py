# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.
"""Draws heads from our parts, without any game."""

import numpy as np, math
from PIL import Image
import flat, solid
from solid import *
import place
from place import NOSE, NOSE_Y, GLASSES

SKIN = [
    (255, 211, 173),
    (255, 182, 107),
    (222, 121, 66),
    (255, 170, 140),
    (173, 81, 41),
    (99, 44, 24),
]
HAIR = [
    (45, 40, 40),
    (64, 32, 16),
    (92, 24, 10),
    (124, 58, 20),
    (120, 120, 128),
    (78, 62, 16),
    (136, 88, 24),
    (208, 160, 74),
]
EYE = [(0, 0, 0), (108, 112, 112), (102, 60, 44), (96, 94, 48), (70, 84, 168), (56, 112, 88)]
LIPS = [
    ((216, 82, 8), (130, 40, 12)),
    ((240, 12, 8), (120, 12, 12)),
    ((245, 72, 72), (136, 40, 40)),
    ((240, 154, 116), (140, 80, 72)),
    ((140, 80, 64), (70, 30, 20)),
]
LIGHTBLUE = (100, 190, 230)


def tint(im, cols):
    a = np.asarray(im).astype(float) / 255
    c = sum(a[..., i : i + 1] * np.array(cols[i], float) for i in range(3))
    return Image.fromarray(
        np.concatenate([np.clip(c, 0, 255), a[..., 3:] * 255], -1).round().astype("uint8"), "RGBA"
    )


def paint(im, c):
    a = np.asarray(im).astype(float)
    a[..., :3] = a[..., :3] * np.array(c, float) / 255
    return Image.fromarray(a.round().astype("uint8"), "RGBA")


def eye_tint(im, col=2):
    return tint(im, [LIGHTBLUE, (255, 255, 255), EYE[col]])


def mouth_tint(im, col=1):
    return tint(im, [LIPS[col][0], LIPS[col][1], (255, 255, 255)])


def mirror(im):
    return im.transpose(Image.FLIP_LEFT_RIGHT)


class View:
    def __init__(s, W, H, yaw=0, pitch=0, scale=None, mid=(0, 26), ss=2, cull=True):
        s.ss = ss
        s.W, s.H = W * ss, H * ss
        s.c = np.zeros((s.H, s.W, 4))
        s.z = np.full((s.H, s.W), -1e9)
        s.k = (scale or H / 72) * ss
        s.mid = mid
        s.cull = cull
        ca, sa, cp, sp = math.cos(yaw), math.sin(yaw), math.cos(pitch), math.sin(pitch)
        s.M = np.array([[1, 0, 0], [0, cp, -sp], [0, sp, cp]]) @ np.array(
            [[ca, 0, sa], [0, 1, 0], [-sa, 0, ca]]
        )

    def draw(
        s,
        m,
        col=None,
        tex=None,
        off=(0, 0, 0),
        shine=0.14,
        uv=None,
        flat_=False,
        skinlike=False,
        light=None,
    ):
        v = (m.v + np.array(off, float) - np.array([s.mid[0], s.mid[1], 0])) @ s.M.T
        n = m.n @ s.M.T
        f = 170 / (170 - v[:, 2])
        X = s.W / 2 + v[:, 0] * f * s.k
        Yy = s.H / 2 - v[:, 1] * f * s.k
        L = np.array([-0.32, 0.58, 0.75])
        L /= np.linalg.norm(L)
        H = L + np.array([0, 0, 1])
        H /= np.linalg.norm(H)
        if tex is not None:
            if tex.width <= 128:
                tex = tex.resize((tex.width * 4, tex.height * 4), Image.BICUBIC)
            T = np.asarray(tex).astype(float)
            uv = m.t if uv is None else uv
        for a, b, c in m.i:
            D = (X[b] - X[a]) * (Yy[c] - Yy[a]) - (X[c] - X[a]) * (Yy[b] - Yy[a])
            if abs(D) < 1e-9 or (s.cull and D > 0):
                continue
            x0, x1 = max(int(min(X[a], X[b], X[c])), 0), min(
                int(max(X[a], X[b], X[c])) + 1, s.W - 1
            )
            y0, y1 = max(int(min(Yy[a], Yy[b], Yy[c])), 0), min(
                int(max(Yy[a], Yy[b], Yy[c])) + 1, s.H - 1
            )
            if x0 > x1 or y0 > y1:
                continue
            yy, xx = np.mgrid[y0 : y1 + 1, x0 : x1 + 1] + 0.5
            w1 = ((xx - X[a]) * (Yy[c] - Yy[a]) - (X[c] - X[a]) * (yy - Yy[a])) / D
            w2 = ((X[b] - X[a]) * (yy - Yy[a]) - (xx - X[a]) * (Yy[b] - Yy[a])) / D
            w0 = 1 - w1 - w2
            k = (w0 >= -1e-6) & (w1 >= -1e-6) & (w2 >= -1e-6)
            z = w0 * v[a, 2] + w1 * v[b, 2] + w2 * v[c, 2]
            zb = s.z[y0 : y1 + 1, x0 : x1 + 1]
            k &= z > zb
            if not k.any():
                continue
            N = w0[..., None] * n[a] + w1[..., None] * n[b] + w2[..., None] * n[c]
            N /= np.maximum(np.linalg.norm(N, axis=-1, keepdims=True), 1e-6)
            dif = np.clip((N @ L) * 0.48 + 0.62, 0, 1.1)[..., None]
            sp = (np.clip(N @ H, 0, 1) ** 20 * shine * 255)[..., None]
            if tex is None:
                rgb = (
                    np.array(col, float)
                    * dif
                    * (
                        1
                        if light is None
                        else (w0 * light[a] + w1 * light[b] + w2 * light[c])[..., None]
                    )
                    + sp
                )
                al = np.ones(rgb.shape[:2] + (1,))
            else:
                q = w0[..., None] * uv[a] + w1[..., None] * uv[b] + w2[..., None] * uv[c]
                h, w = T.shape[:2]
                tx = T[
                    np.clip((1 - q[..., 1]) * h, 0, h - 1).astype(int),
                    np.clip(q[..., 0] * w, 0, w - 1).astype(int),
                ]
                al = tx[..., 3:] / 255
                rgb = tx[..., :3] * (
                    1 if flat_ else dif if skinlike else np.clip(dif, 0.78, 1.0)
                ) + (sp if skinlike else 0)
            C = s.c[y0 : y1 + 1, x0 : x1 + 1]
            C[..., :3] = np.where(k[..., None], C[..., :3] * (1 - al) + rgb * al, C[..., :3])
            C[..., 3:] = np.where(k[..., None], np.maximum(C[..., 3:], al * 255), C[..., 3:])
            if tex is None or skinlike:
                zb[k] = z[k]

    def get(s):
        return Image.fromarray(np.clip(s.c, 0, 255).astype("uint8"), "RGBA").resize(
            (s.W // s.ss, s.H // s.ss), Image.LANCZOS
        )


# ---------------------------------------------------------------- whole heads
import layout


def final(im, kind):
    import registry

    return registry.final(im, kind)


_K = {}


def _geo(h):
    if id(h) not in _K:
        _K[id(h)] = (h, place.head(h), place.painted(h))
    return _K[id(h)][1:]


def tilt(im, c):
    return paint(im, c)


def plain():
    """stand-ins while a part is not drawn yet"""
    from registry import Pen, BLACK, LIP, SOLID

    e = Pen()
    e.oval(50, 50, 16, 26, BLACK)
    b = Pen()
    b.stroke([(10, 55), (50, 42), (90, 55)], [8, 14, 8], SOLID)
    m = Pen()
    m.stroke([(15, 45), (50, 60), (85, 45)], 7, BLACK)
    return dict(eye=e.get(), brow=b.get(), mouth=m.get())


STAND = {}


def glasses_mesh(W=22.0 * GLASSES, cols=9):
    v = []
    i = []
    t = []
    for y in (-W / 2, W / 2):
        for x in np.linspace(-W, W, cols):
            v.append((x, y - 0.3, 1.6 - 2.2 * (x / W) ** 2))
            t.append((abs(x) / W, 0.5 + y / W))
    for c in range(cols - 1):
        i += [(c, c + 1, c + 1 + cols), (c, c + 1 + cols, c + cols)]
    m = Mesh(v, i)
    m.t = np.array(t)
    return m


def line_canvas(m, lift=0.18, size=16.0):
    """the sheet for a nose line: it lies flat on the face behind the solid nose, which hides what is under it"""
    X = np.linspace(-size / 2, size / 2, 7)
    v = [(x, y, lift * 1.6 - 0.004 * x * x) for y in (-size / 2, size / 2) for x in X]
    i = [t for k in range(6) for t in ((k, k + 1, k + 8), (k, k + 8, k + 7))]
    c = Mesh(v, i)
    c.t = np.array([(0.5 + x / size, 0.5 + y / size) for x, y, _ in v])
    return c


def mask_picture(P, skin=0, haircol=1, eyecol=0, lips=0, beardcol=None, **k):
    """the painted face. P: a part or number for each kind"""
    if not STAND:
        STAND.update(plain())
    C = layout.canvas()
    g = lambda kind: (final(P[kind].get(), kind) if hasattr(P.get(kind), "get") else None)
    beardcol = haircol if beardcol is None else beardcol
    n = lambda kind: P[kind].n if hasattr(P.get(kind), "n") else -1
    a = lambda pre: {q[len(pre) :]: v for q, v in k.items() if q.startswith(pre)}
    u = g("mustache")
    if u is not None:
        o = layout.mustache(**a("must"))
        u = paint(u, HAIR[beardcol])
        layout.put(C, u, o["w"], o["h"], 32 - o["w"] / 2, o["y"])
        layout.put(C, u, o["w"], o["h"], 32 + o["w"] / 2, o["y"], 0, True)
    o = layout.mouth(**a("mouth"))
    m = g("mouth") if P.get("mouth") is not None else STAND["mouth"]
    layout.put(C, mouth_tint(m, lips), o["w"], o["h"], o["x"], o["y"])
    e = g("eye") if P.get("eye") is not None else STAND["eye"]
    layout.pair(C, eye_tint(e, eyecol), layout.eye(n("eye"), **a("eye")))
    b = g("brow") if P.get("brow") is not None else STAND["brow"]
    layout.pair(C, paint(b, HAIR[haircol]), layout.brow(n("brow"), **a("brow")))
    if P.get("mole") is not None:
        o = layout.mole(**a("mole"))
        layout.put(C, paint(g("mole"), (30, 26, 26)), o["w"], o["w"], o["x"], o["y"])
    return C


def head_view(
    P,
    W=200,
    H=240,
    yaw=0,
    pitch=0,
    skin=0,
    haircol=1,
    shirt=(200, 40, 40),
    scale=None,
    mid=(0, 32),
    glasscol=0,
    nosescale=4,
    nosey=9,
    glassscale=4,
    glassy=10,
    bg=None,
    ss=2,
    body=True,
    hat=False,
    **k
):
    """P: dict kind -> Part. Draws a head as the games do."""
    f = P.get("face")
    h = f.get() if f is not None else SKULL
    hm, mm = _geo(h)
    v = View(W, H, yaw, pitch, scale or H / 94, mid, ss)
    if body:
        v.draw(_body(), shirt)
    skinp = Image.new("RGBA", (128, 128), tuple(SKIN[skin]) + (255,))
    for kind in ("makeup", "wrinkle", "stubble"):
        p = P.get(kind)
        if p is not None:
            q = p.get()
            if kind == "wrinkle":
                q = paint(q, (0, 0, 0))
            if kind == "stubble":
                q = paint(q, HAIR[haircol])
            r = final(q.crop((64, 0, 128, 128)), kind).resize((64, 128), Image.BILINEAR)
            q = Image.new("RGBA", (128, 128))
            q.paste(r, (64, 0))
            q.paste(mirror(r), (0, 0))
            skinp.alpha_composite(q)  # games mirror the right half
    v.draw(hm, tex=skinp, skinlike=True)
    M = mask_picture(P, skin, haircol, **{a: b for a, b in k.items()})
    v.draw(mm, tex=M, flat_=True)
    z = place.nose_front(h)
    s, dy = layout.nose(nosescale, nosey)
    n = P.get("nose")
    if n is not None:
        nm = n.get()
        s *= NOSE
        sm = Mesh(nm.v * s, nm.i, nm.n)
        v.draw(sm, SKIN[skin], off=(0, place.nose_y(h) + dy, z))
        if P.get("noseline") is not None:
            c = line_canvas(nm)
            t = c.t
            c = Mesh(c.v * s, c.i, c.n)
            c.t = t
            v.draw(
                c,
                tex=paint(P["noseline"].get(), (0, 0, 0)),
                off=(0, place.nose_y(h) + dy, z),
                flat_=True,
            )
    if P.get("beard") is not None:
        v.draw(place.tall(P["beard"].get()), HAIR[haircol])
    hr = P.get("hair")
    if hr is not None:
        x = hr.get()
        v.draw(
            place.hat_hair(x) if hat else place.hair(x),
            HAIR[haircol],
            shine=0.2,
            off=(0, h.up_hair(), 0),
        )
        for q in place.extras(x) if not hat else []:
            v.draw(q, shirt, light=getattr(q, "d", None), off=(0, h.up_hair(), 0))
    if P.get("glasses") is not None:
        s, dy = layout.glasses(glassscale, glassy)
        gm = _glass()
        c = Mesh(gm.v * s, gm.i, gm.n)
        c.t = gm.t
        im = mirror(P["glasses"].get())
        v.draw(
            c,
            tex=paint(
                im,
                [
                    (24, 24, 24),
                    (96, 56, 16),
                    (168, 16, 8),
                    (32, 48, 104),
                    (168, 96, 0),
                    (120, 112, 104),
                ][glasscol],
            ),
            off=(0, place.nose_y(h) + dy, z),
            flat_=True,
        )
    im = v.get()
    if bg is not None:
        b = Image.new("RGBA", im.size, tuple(bg) + (255,))
        b.alpha_composite(im)
        im = b
    return im


_G = []


def _glass():
    if not _G:
        _G.append(glasses_mesh())
    return _G[0]


_B = []


def _body():
    if not _B:
        u = np.linspace(-math.pi, math.pi, 17)
        rows = [(3, 3), (0, 4.5), (-3, 9), (-9, 11.5), (-20, 12.5), (-34, 14)]
        vv = []
        ii = []
        for y, r in rows:
            vv += [(r * math.sin(a), y, r * 0.75 * math.cos(a)) for a in u]
        for r in range(len(rows) - 1):
            for c in range(16):
                a = r * 17 + c
                b = a + 17
                ii += [(a, b, b + 1), (a, b + 1, a + 1)]
        _B.append(Mesh(vv, ii))
    return _B[0]
