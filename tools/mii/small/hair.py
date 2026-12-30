# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.
"""python3 hair.py all|NUMBERS OUT.pickle   every hairstyle in many sizes, and how much each differs from its drawing.
Takes about a quarter of an hour for all on four free processors. pack.py chooses among them."""

import os, pickle, sys, time
from concurrent.futures import ProcessPoolExecutor
from slim import *
import cfl, registry

ERRORS = (
    0.2,
    0.35,
    0.55,
    0.8,
    1.1,
    1.5,
    2.1,
    2.9,
)  # how far points may be off, in 1/50 of the head's width
INSIDES = (
    (1.5, 12),
    (4.0, 50),
)  # how much coarser the inside is, and how many pixels of it one has to see
LINES = (0.2, 0.5, None)  # how far the hairline may be off
MOST = 3100  # bytes
PARTS = registry.load(HERE + "/../art")
HAIR = PARTS["hair"]
BALD = 30
MIDDLE = np.array([0, place.up(26.0), 0])  # models of hair begin at the middle of the head


def drawn(h, hat, points):
    if hat:
        try:
            h = h.under_hat(points)
        except TypeError:
            h = h.under_hat()
    h.done = None
    m = h.mesh(points)
    h.done = None
    return m


def item(q):
    q = place.tall(q)
    return cfl.model(q.v - MIDDLE, q.n, None, q.i, anchors=bytes(72))


def sizes(job):
    n, hat = job
    h = HAIR[n].get()
    hide = joint([HIDE, *h.extras]) if h.extras and not hat else None
    b = base(drawn(h, hat, 700), hat, hide)
    if b is None:
        return n, hat, []
    ref = pictures(b)
    r = []
    for e in ERRORS:
        for inner, need in INSIDES:
            for line in LINES:
                q = small(b, e, inner=inner, need=need, hide=hide, line=line)
                if len(q.v) <= 250 and size(q) <= MOST:
                    r.append((size(q), difference(ref, pictures(q, q.outer)), item(q)))
    return n, hat, r


if __name__ == "__main__":
    use_head(PARTS["face"][0].get())
    begin = time.time()
    ns = sorted(HAIR) if sys.argv[1] == "all" else list(map(int, sys.argv[1].split(",")))
    with ProcessPoolExecutor(os.cpu_count()) as w:
        out = {
            (n, hat): r
            for n, hat, r in w.map(
                sizes, [(n, hat) for n in ns if n != BALD for hat in (0, 1)], chunksize=2
            )
        }
    if os.path.exists(sys.argv[2]):
        out = {**pickle.load(open(sys.argv[2], "rb")), **out}
    pickle.dump(out, open(sys.argv[2], "wb"))
    print(len(out), "models", round(time.time() - begin), "s")
