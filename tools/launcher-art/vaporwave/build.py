#!/usr/bin/env python3
# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.

"""Vaporwave, a theme of the launcher: makes home.jpg, details.jpg and tile.png.

Run:   python3 build.py [work folder] [home] [details] [tile]     (default: all three, in <temp>/vaporwave-art)
Needs: clang++ or g++ (C++20, x86-64 with AVX2), python3 with numpy and Pillow. No network, no assets.
Time:  about half an hour on two cores for everything. Every pass is one short run and is kept in the
       work folder, so a build that was stopped goes on where it was. Delete the folder to start anew.

vapor.cpp    path tracer, sky, sea, clouds, materials, noise filter
models.inl   Ionic columns, beam, arch, palms, urn, solids
scenes.inl   the two scenes with their light, and the tile
grade.py     glow, colour offset, tone curve, grain          tile.py   tone and shadow of the tile
theme.json (colours and name) is written by hand in the theme's folder; this script does not touch it.
"""
import os, shutil, subprocess, sys, tempfile
import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.dont_write_bytecode = True
from grade import grade
import tile as tile_

OUT = os.path.normpath(os.path.join(HERE, '../../../dist/launcher_themes/vaporwave'))
W, H, SPP, PASSES = 2560, 1440, 16, {'home': 4, 'details': 5}

def run(*a):
    subprocess.run([str(x) for x in a], check=True, stdout=subprocess.DEVNULL)

def picture(work, vapor, scene):
    pre = f'{work}/{scene}'
    if not os.path.exists(pre + '-all.map'):
        run(vapor, 'clouds', scene, 1.0, f'{work}/tmp-{scene}')
        for k in ('front', 'all'):
            os.replace(f'{work}/tmp-{scene}-{k}.map', f'{pre}-{k}.map')
    rgb = []
    for i in range(PASSES[scene]):
        o = f'{pre}-{i}'
        if not os.path.exists(o + '.rgb'):
            run(vapor, 'render', scene, W, H, SPP, i, pre, f'{work}/tmp-{scene}')
            os.replace(f'{work}/tmp-{scene}.aov', o + '.aov')
            os.replace(f'{work}/tmp-{scene}.rgb', o + '.rgb')
            print(scene, 'pass', i + 1, 'of', PASSES[scene], flush=True)
        rgb.append(o + '.rgb')
    np.mean([np.fromfile(f[:-4] + '.aov', 'f4') for f in rgb], 0).astype('f4').tofile(pre + '.aov')
    run(vapor, 'denoise', W, H, pre + '.lin', pre + '.aov', *rgb)
    img = Image.fromarray(grade(np.fromfile(pre + '.lin', 'f4').reshape(H, W, 3), scene))
    img.save(pre + '.png')
    img.save(f'{OUT}/{scene}.jpg', quality=88, subsampling=0, optimize=True, progressive=True)
    print(scene + '.jpg', os.path.getsize(f'{OUT}/{scene}.jpg') // 1024, 'KiB', flush=True)

def main():
    what = [a for a in sys.argv[1:] if a in ('home', 'details', 'tile')] or ['tile', 'home', 'details']
    rest = [a for a in sys.argv[1:] if a not in ('home', 'details', 'tile')]
    work = os.path.abspath(rest[0] if rest else os.path.join(tempfile.gettempdir(), 'vaporwave-art'))
    os.makedirs(work, exist_ok=True)
    os.makedirs(OUT, exist_ok=True)
    vapor = work + '/vapor'
    cxx = shutil.which('clang++') or shutil.which('g++')
    run(cxx, '-O3', '-march=x86-64-v3', '-ffast-math', '-fno-finite-math-only', '-std=c++20', '-pthread', '-w', '-o', vapor, HERE + '/vapor.cpp')
    if 'tile' in what:
        run(vapor, 'tile', 576, 512, work + '/tile.bin')
        t = tile_.finish(np.fromfile(work + '/tile.bin', 'f4').reshape(576, 576, 4))
        Image.fromarray(t).save(OUT + '/tile.png', optimize=True)
    for s in ('home', 'details'):
        if s in what:
            picture(work, vapor, s)

if __name__ == '__main__':
    main()
