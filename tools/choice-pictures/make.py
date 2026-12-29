#!/usr/bin/env python3
# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.

"""Makes the pictures that stand for "Original" and "Enhanced" when a player chooses between them.

    make.py <the program tests>          draws them and writes dist/choice/*.jpg
    make.py --check <the program tests>  draws them and compares them with the files

The program draws Lantern Isle (tools/lantern-isle), a scene of our own, with exactly the settings that
the two choices set. Smooth Models is on, but in this view it needs far more time than players give it, so
the pictures do not show it. Needs Vulkan, NumPy and Pillow. With a driver that draws on the processor it
takes some minutes.
"""

import os
import subprocess
import sys
import tempfile

import numpy as np
from PIL import Image

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "dist", "choice")
PICTURES = ("original", "enhanced", "enhanced_android")

# A piece of the upper screen on a monitor with 1080 rows, at its real size. It fills a card that is
# 400 points wide on a screen with two pixels for each point, and is made half as large where there is
# one. A larger piece would become so small there that nobody could see the difference in resolution.
PIECE = (620, 540, 1420, 1020)

# How far a file may be from what is drawn: the mean in steps of 255, and the percentage of pixels that
# are more than 24 steps off. JPEG alone is far below that, and Ambient Occlusion, Rim Light, Sun Shadows or
# another resolution far above.
MOST_MEAN = 2.0
MOST_FAR = 0.4


def draw(tests):
    """Gives back the pieces that the program draws, by their names."""
    with tempfile.TemporaryDirectory() as folder:
        subprocess.run([os.path.abspath(tests), "[.choice]"], check=True,
                       env={**os.environ, "FUSION3DS_PICTURES": folder})
        pieces = {}
        for name in PICTURES:
            path = os.path.join(folder, "choice-{}.png".format(name.replace("_", "-")))
            with Image.open(path) as picture:
                pieces[name] = picture.convert("RGB").crop(PIECE)
        return pieces


def path_of(name):
    return os.path.normpath(os.path.join(OUT, name + ".jpg"))


def compare(drawn, kept):
    """The mean difference, and the percentage of pixels that are far off"""
    apart = np.abs(np.asarray(drawn, dtype=int) - np.asarray(kept, dtype=int))
    return apart.mean(), 100 * (apart.max(axis=2) > 24).mean()


def main():
    arguments = sys.argv[1:]
    checks = "--check" in arguments
    if checks:
        arguments.remove("--check")
    if len(arguments) != 1:
        print(__doc__)
        return 2
    wrong = 0
    for name, piece in draw(arguments[0]).items():
        path = path_of(name)
        if not checks:
            os.makedirs(OUT, exist_ok=True)
            piece.save(path, quality=90, subsampling=0, optimize=True, progressive=True)
        with Image.open(path) as kept:
            if kept.size != piece.size:
                print("{}: has another size".format(path))
                wrong += 1
                continue
            mean, far = compare(piece, kept.convert("RGB"))
        is_right = mean <= MOST_MEAN and far <= MOST_FAR
        wrong += not is_right
        print("{}: {} bytes, mean difference {:.2f}, {:.3f} % far off{}".format(
            path, os.path.getsize(path), mean, far, "" if is_right else ", NOT THE SAME PICTURE"))
    return 1 if wrong else 0


if __name__ == "__main__":
    sys.exit(main())
