# Lantern Isle

A small homebrew 3D scene for the Nintendo 3DS, made to show the picture effects of Fusion3DS
without a game: an isle in the sky with a house, a windmill, a pond and a fox. Everything in it
(models, textures, character, icon) is original and comes from the scripts in `tools`.

| Button | |
| --- | --- |
| D-Pad left, right | One of seven still views |
| D-Pad up | The camera's trip around the isle, as at the start |
| A | Stop and go on |
| START | End |

It draws 30 pictures a second, with a clock of its own that counts pictures and no random numbers
while it runs, so the same buttons at the same pictures give the same scene.

## Building

The finished program, `lantern-isle.3dsx`, is kept here, so that the tests need no devkitPro. No download
of Fusion3DS has it.

Building it needs devkitARM with libctru, citro3d, picasso and tex3ds, and Python 3 with NumPy and Pillow
for the textures and models. In this folder, with `DEVKITPRO` set:

    python3 tools/textures.py ../../dist/launcher_themes/fonts   # gfx/*.png and icon.png
    python3 tools/scene.py                                       # data/isle.bin and source/isle_names.h
    make                                                         # lantern-isle.3dsx

The program was built with devkitpro/devkitarm:20260610 from Docker Hub (devkitARM r68-1, libctru 2.7.0,
citro3d 1.7.1), Python 3.13, NumPy 2.5.3 and Pillow 13.0.0. The same versions give the same file, SHA-256
`ab623423875eab710a164f55d3f1e91ca58eba047243ca359c05bdaa09f1c48e`.

## How it is drawn

Each model is drawn on its own, with its own matrix in the vertex shader, as games do it. The light is
one sun and a sky per corner, plus colors in the corners. The clouds belong to the sky: they come first,
with a camera of their own, and then their depth is cleared, so that no effect that goes by the depth
puts shade or edges on them. `tools/scene.py` prints for each model what matters to the effects of
Fusion3DS:

- `even`: the part of edges between triangles in one plane. Smooth Models leaves out models with many.
- `round`: the part of triangles that bend a little to the next one. Sun Shadows takes a model with
  many for a round thing.
- `facing`: 0 for a closed body, more for one that is open on a side.

The still views are, in this order: the isle; the fox at the door, for Smooth Models; the house, for Sun
Shadows; the windmill, for Smooth Motion; the fruit stand, for Ambient Occlusion; the fox at the ruin on
the small isle, for Rim Light; and the pond.

The sun of the scene stands where Sun Shadows puts its own for the camera at the start.

## data/isle.bin

Little endian: header `ISLE`, then the number of models, corners, indices and places, and a zero, 32
bits each. Then for each model six 32-bit numbers (first corner, corners, first index, indices,
material, 1 if both sides are drawn), for each place its model and three rows of a matrix, then the
corners (place 3 floats, texture 2 floats, normal 4 signed bytes, color 4 bytes) and the indices (16
bits, from the model's first corner).

## Where it comes from

Everything in this folder was made for Fusion3DS and is under GPLv3 or any later version, as Fusion3DS
is, except `licenses`. The text on the lower screen is set in Nunito, whose license is beside the font.

The finished program also holds parts of these projects, whose terms are in `licenses`: libctru and
citro3d (zlib license), devkitPro's build of newlib, the C library (BSD and similar licenses), and the
start code of devkitARM (Mozilla Public License 2.0). GCC's libgcc is in it, too, which its runtime library
exception allows for any program.
