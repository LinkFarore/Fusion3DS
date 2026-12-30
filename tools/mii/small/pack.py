# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.
"""python3 pack.py HAIR.pickle OUT.dat   puts all parts into one file, in the format of the console's CFL_Res.dat.
Hairstyles and pictures share the room so that the sum of what one sees of the difference to the drawings is smallest.
"""

import pickle, sys
from collections import defaultdict
from slim import *
import cfl, registry, scene
from flat import CLEAR
from scene import glasses_mesh, line_canvas, merge, mirror
from PIL import Image

# Games set room aside for a file of the console's size. With 2.6 MB there were no heads in Mario Kart 7.
BUDGET = 1083400
# The longest part of each kind in bytes. The sum for one head is no more than that of the console's parts.
MOST = dict(
    face=2360, beard=900, hair=3020, extra=3090, mask=1500, noseline=196, nose=640, glasses=64
)
# With less than 32 pixels across, the corners of eyes and mouths are smeared.
# The kinds of pictures: their number in the file, how many there are, the sizes to choose from, the format, and how much a difference counts.
RGBA4, LA4, A4 = 10, 4, 2
BYTES = {RGBA4: 2, LA4: 1, A4: 0.5}
KINDS = dict(
    eye=(10, 62, ((32, 64), (64, 32), (32, 32)), RGBA4, 80),
    mouth=(17, 37, ((32, 64), (64, 32), (32, 32)), RGBA4, 85),
    brow=(11, 24, ((32, 64), (64, 32), (32, 32)), A4, 30),
    noseline=(19, 18, ((64, 64), (32, 64), (64, 32), (32, 32)), A4, 45),
    glasses=(15, 9, ((64, 64), (32, 64), (64, 32)), LA4, 30),
    makeup=(14, 12, ((32, 64),), RGBA4, 1),
    wrinkle=(13, 12, ((32, 64),), A4, 1),
    stubble=(12, 3, ((32, 64),), A4, 1),
    mustache=(18, 6, ((32, 64), (32, 32), (16, 64)), A4, 6),
    mole=(16, 2, ((16, 16), (8, 8)), A4, 1),
)


# ---------------------------------------------------------------- pictures
def less(im, w, h):
    """fewer pixels"""
    a = np.asarray(im.convert("RGBA")).astype(float) / 255
    H, W = a.shape[:2]
    p = (
        np.dstack([a[..., :3] * a[..., 3:], a[..., 3]])
        .reshape(h, H // h, w, W // w, 4)
        .mean((1, 3))
    )
    al = p[..., 3:]
    c = np.where(al > 1e-4, p[..., :3] / np.maximum(al, 1e-4), 0)
    return Image.fromarray((np.dstack([c, al]) * 255).round().astype("uint8"), "RGBA")


def clean_edge(im):
    """the outermost pixels are empty, or games draw them out into streaks"""
    a = np.asarray(im).copy()
    a[[0, -1], :, 3] = 0
    a[:, [0, -1], 3] = 0
    return Image.fromarray(a, "RGBA")


def shown(im, bits, w=128, h=128):
    """as a game shows it: larger, with soft steps between the pixels"""
    a = np.asarray(im.convert("RGBA")).astype(float) / 255
    q = 2**bits - 1
    a = np.floor(a * q + 0.5) / q
    H, W = a.shape[:2]
    x = (np.arange(w) + 0.5) * W / w - 0.5
    y = (np.arange(h) + 0.5) * H / h - 0.5
    x0 = np.floor(x).astype(int)
    y0 = np.floor(y).astype(int)
    fx = (x - x0)[None, :, None]
    fy = (y - y0)[:, None, None]
    g = lambda yy, xx: a[np.clip(yy, 0, H - 1)][:, np.clip(xx, 0, W - 1)]
    r = (g(y0, x0) * (1 - fx) + g(y0, x0 + 1) * fx) * (1 - fy) + (
        g(y0 + 1, x0) * (1 - fx) + g(y0 + 1, x0 + 1) * fx
    ) * fy
    return np.dstack([r[..., :3] * r[..., 3:], r[..., 3]])


def steps(n, size):
    """what each of `size` places takes from a row of n pixels when a game draws it larger"""
    x = (np.arange(size) + 0.5) * n / size - 0.5
    k = np.floor(x).astype(int)
    m = np.zeros((size, n))
    for j, part in ((k, 1 - (x - k)), (k + 1, x - k)):
        np.add.at(m, (np.arange(size), j.clip(0, n - 1)), part)
    return m


def fit(im, ref, empty_edge, rounds=250):
    """the same picture with better pixels: what a game shows of them comes as close to ref as it can. Lines and their ends stay sharp"""
    a = np.asarray(im).astype(float) / 255
    H, W = a.shape[:2]
    across, down = steps(W, ref.shape[1]), steps(H, ref.shape[0])
    # no dark seam from pixels that are empty
    full = a[..., 3:] > 0.02
    if not full.any():
        return im
    y, x = np.nonzero(full[..., 0])
    yy, xx = np.mgrid[0:H, 0:W]
    near = ((yy[..., None] - y) ** 2 + (xx[..., None] - x) ** 2).argmin(-1)
    a[..., :3] = a[y[near], x[near], :3]
    free = np.ones((H, W, 1))
    if empty_edge:
        free[[0, -1]] = 0
        free[:, [0, -1]] = 0
        a[..., 3:] *= free
    speed = np.zeros_like(a)
    size = np.zeros_like(a)
    best, least = a, 1e9
    for k in range(rounds):
        big = np.einsum("ij,jkc,lk->ilc", down, a, across, optimize=True)
        c, al = big[..., :3], big[..., 3:]
        off = np.dstack([c * al, al]) - ref
        error = np.abs(off).mean()
        if error < least:
            best, least = a.copy(), error
        g = np.dstack([off[..., :3] * al, (off[..., :3] * c).sum(2, keepdims=True) + off[..., 3:]])
        g = np.einsum("ij,ilc,lk->jkc", down, g, across, optimize=True)
        g[..., 3:] *= free
        speed = 0.9 * speed + 0.1 * g
        size = 0.99 * size + 0.01 * g * g
        step = speed / (1 - 0.9 ** (k + 1)) / (np.sqrt(size / (1 - 0.99 ** (k + 1))) + 1e-6)
        a = (a - 0.06 * 0.985**k * step).clip(0, 1)
    return Image.fromarray((best * 255).round().astype("uint8"), "RGBA")


def options(kind, im, wrap=(0, 0)):
    """the picture in all sizes: bytes, difference, contents"""
    _, _, sizes, form, weight = KINDS[kind]
    ref = shown(im, 8)
    r = []
    for w, h in sizes:
        if w <= im.width and h <= im.height:
            q = less(im, w, h)
            face = kind in ("eye", "mouth", "brow")
            q = clean_edge(q) if face else q
            if face or kind in ("mustache", "noseline"):
                q = fit(q, ref, face)
            d = np.abs(ref - shown(q, 4)).max(2).mean() * 100
            r.append((int(w * h * BYTES[form]) + 8, float(d) * weight, cfl.texture(q, form, wrap)))
    return r


def half(im):
    return im.crop((im.width // 2, 0, im.width, im.height))  # games mirror what lies on the skin


# ---------------------------------------------------------------- models
def model(m, off=(0, 0, 0), coords=False, anchors=b"", **more):
    return cfl.model(
        m.v - np.array(off, float),
        m.n[:1] if np.ptp(m.n, axis=0).max() < 0.01 else m.n,
        m.t if coords else None,
        m.i,
        anchors=anchors,
        **more,
    )


def sheet(m, cols):
    """a sheet of two rows, with only the columns it needs"""
    k = [0, cols - 1] if cols == 9 else [0, 2, 3, 4, 6]
    n = len(k)
    q = Mesh.__new__(Mesh)
    a = k + [cols + x for x in k]
    q.v = m.v[a].copy()
    q.n = m.n[a]
    q.t = m.t[a].copy()
    q.i = np.array(
        [t for c in range(n - 1) for t in ((c, c + 1, c + 1 + n), (c, c + 1 + n, c + n))]
    )
    if cols == 9:
        q.t[:, 0] *= np.sign(q.v[:, 0])
        q.v[:, 2] = m.v[:, 2].max() - 0.5
        q.n = np.tile([0, 0, 1.0], (len(a), 1))  # glasses: flat, and mirrored by the game
    return q


def head_of(h):
    m = place.head(h)
    m.t = m.t * [2, 1] - [1, 0]
    return both_sides(m, MOST["face"] - 37, 0.12)


def mask_of(h, m, lift=0.4):
    """the sheet for the painted face lies exactly on the front of the head"""
    fn = np.cross(m.v[m.i[:, 1]] - m.v[m.i[:, 0]], m.v[m.i[:, 2]] - m.v[m.i[:, 0]])
    fn /= np.maximum(np.linalg.norm(fn, axis=1, keepdims=True), 1e-9)
    q = only(m, m.i[(fn[:, 2] > 0.12) & (m.v[m.i][:, :, 2].min(1) > -1)])
    q.v = q.v + q.n * lift
    q.t = np.c_[0.5 + q.v[:, 0] / PAINT[0], 0.5 + (q.v[:, 1] - PAINT[2] - h.up_face()) / PAINT[1]]
    return joined(q)


def extra_of(h):
    """hats and hair ties. Their shades are places in a small picture that goes from black to white"""
    q = merge([place.tall(x) for x in h.extras])
    d = getattr(q, "d", np.ones(len(q.v)))
    q.t = np.c_[(d.clip(0, 1) * 63 + 0.5) / 64, np.full(len(q.v), 0.5)]
    return within(q, MOST["extra"], 0.3)


# ---------------------------------------------------------------- the choice
def choose(choices, room):
    """one of the sizes for each part, the smallest sum of differences that fits"""

    def hull(k, r):
        w = 0.5 if k[0] == "hair" and k[2] else 1
        r = sorted(
            (s, w * d, j) for j, (s, d, *_) in enumerate(r) if k[0] != "hair" or s <= MOST["hair"]
        )
        h = []
        for p in r:
            if h and p[1] >= h[-1][1]:
                continue
            while len(h) > 1 and (h[-1][1] - h[-2][1]) * (p[0] - h[-1][0]) >= (p[1] - h[-1][1]) * (
                h[-1][0] - h[-2][0]
            ):
                h.pop()
            h.append(p)
        return h

    H = {k: hull(k, r) for k, r in choices.items() if r}
    at = {k: 0 for k in H}
    total = sum(h[0][0] for h in H.values())
    for _, k, j in sorted(
        ((h[j][1] - h[j + 1][1]) / (h[j + 1][0] - h[j][0]), k, j)
        for k, h in H.items()
        for j in range(len(h) - 1)
    )[::-1]:
        more = H[k][j + 1][0] - H[k][j][0]
        if total + more <= room and at[k] == j:
            at[k] = j + 1
            total += more
    return {k: choices[k][H[k][j][2]] for k, j in at.items()}


def report(got):
    g = defaultdict(list)
    for k, (s, d, _) in got.items():
        g[k[0] + (" under a hat" if k[0] == "hair" and k[2] else "")].append((d, s, k[1]))
    for k, v in g.items():
        print(
            f"{k:17}{len(v):4}{sum(x[1] for x in v):8} bytes, difference{np.mean([x[0] for x in v]):7.1f}, most",
            ", ".join(f"{n} ({d:.0f})" for d, _, n in sorted(v, reverse=True)[:6]),
        )


def main(hair, out):
    P = registry.load(HERE + "/../art")
    middle = np.array([0, place.up(26.0), 0])
    f4 = lambda v: np.array(v, "<f4").tobytes()
    pic = {}
    empty = cfl.texture(Image.new("RGBA", (8, 8), CLEAR), A4)
    nothing = cfl.model([[0, 0, 0]] * 3, [[0, 0, 1]], [[0, 0], [1, 0], [0, 1]], [0, 1, 2])
    s = {k: {} for k in range(20)}
    for i in range(12):
        h = P["face"][i].get() or SKULL
        m = head_of(h)
        s[2][i] = model(m, coords=True, anchors=f4([x for p in place.anchors(h) for x in p]))
        s[6][i] = model(mask_of(h, m), coords=True, cover="all")
    s[0] = {
        0: nothing,
        **{
            i: model(
                within(place.tall(P["beard"][i].get()), MOST["beard"]), place.anchors(SKULL)[2]
            )
            for i in (1, 2, 3)
        },
    }
    for i in range(18):
        m = P["nose"][i].get()
        s[8][i] = model(within(place.big(m, place.NOSE), MOST["nose"]))
        line = P["noseline"].get(i)
        s[7][i] = (
            model(place.big(sheet(line_canvas(m), 7), place.NOSE), coords=True) if line else nothing
        )
        if line:
            pic["noseline", i] = options("noseline", line.get())
    s[4] = {0: model(sheet(glasses_mesh(), 9), coords=True)}
    ramp = np.repeat(np.linspace(0, 255, 64)[None], 8, 0).round().astype("uint8")
    s[9] = {
        0: cfl.texture(
            Image.fromarray(np.dstack([ramp] * 3 + [np.full_like(ramp, 255)]), "RGBA"), RGBA4
        ),
        **{i: 0 for i in range(1, 132)},
    }
    s[1] = {i: 0 for i in range(1, 264)}
    s[1][0] = nothing
    for i in range(132):
        h = P["hair"][i].get()
        if h.extras:
            s[1][2 * i] = model(extra_of(h), middle, coords=True)
    for kind in ("eye", "mouth", "brow"):
        for i in range(KINDS[kind][1]):
            if P[kind][i].get() is not None:
                pic[kind, i] = options(kind, P[kind][i].get())
    for kind in ("mustache", "mole", "glasses", "wrinkle", "makeup", "stubble"):
        for i in range(1, KINDS[kind][1]):
            im = P[kind][i].get()
            im = (
                mirror(im)
                if kind == "glasses"
                else im if kind in ("mustache", "mole") else half(im)
            )
            pic[kind, i] = options(kind, im, (0, 0) if kind == "mole" else (2, 0))
    room = (
        BUDGET - len(cfl.build(s)) - 2500
    )  # 2500: what stands for "none", and the filling between the parts
    got = choose(
        {**{("hair", *k): r for k, r in pickle.load(open(hair, "rb")).items()}, **pic}, room
    )
    bald = cfl.model([[0, 0, 0]] * 3, [[0, 0, 1]], None, [0, 1, 2], anchors=bytes(72))
    for i in range(132):
        for hat in (0, 1):
            s[5][2 * i + hat] = got["hair", i, hat][2] if ("hair", i, hat) in got else bald
    for kind, (at, n, *_) in KINDS.items():
        s[at] = {i: got[kind, i][2] if (kind, i) in got else empty for i in range(n)}
    d = cfl.build(s)
    assert len(d) <= BUDGET, len(d)
    open(out, "wb").write(d)
    report(got)
    longest = {
        cfl.NAMES[k]: max((len(x) for x in v.values() if isinstance(x, bytes)), default=0)
        for k, v in s.items()
    }
    print("longest:", longest)
    print(len(d), "bytes of", BUDGET)


if __name__ == "__main__":
    main(*sys.argv[1:])
