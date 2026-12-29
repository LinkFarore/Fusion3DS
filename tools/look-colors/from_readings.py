#!/usr/bin/env python3
# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.

"""Works out the numbers of a console's screen for src/fusion/gfx/screen_look.cpp from readings of it.

    pip install numpy xlrd
    git clone https://github.com/Brankale/Handheld-Color-Space-Project
    from_readings.py <hcfr_report.xls>...

A report is what the program HCFR exports after somebody has held a colorimeter to the screen: the
light as X, Y and Z (CIE 1931) for eleven grays from black to white, and for full red, green, blue,
yellow, cyan and magenta. The two reports that the program uses are in that project (looked at in
December 2026, commit 4099caa):

    handhelds/Nintendo 3DS/[2024-12-21][Top][pica200]/measurements/hcfr_report.xls
    handhelds/Nintendo 3DS XL New/[2024-12-21][Top IPS][pica200]/measurements/hcfr_report.xls

Only the readings are taken from there, no shader and no result of that project. They are not kept
here. This is what happens to them:

1. The light of black is taken off everything. A monitor has a black of its own.
2. Channels: full red, green and blue are the three colors whose sums come closest to all seven full
   colors, white with them (least squares). Their sum counts as white.
3. Matrix: white is moved to that of sRGB, D65, with the Bradford transform, and the result is told
   in the light of sRGB's red, green and blue. So white stays white, and each row adds up to one.
4. Curves: the three colors of step 2 tell how much light each channel gives in each gray. For a
   value v from 0 to 1 that is v to the power of a + b*v + c*v*v. The three numbers of a channel are
   those with the smallest squares of what is left over, counted as sRGB values, which is about how
   well one sees it. If a channel would get darker towards white, its exponent is 0 there instead.

The curves are smooth and do not go through every reading. The program says how far off they are.
"""

import sys

import numpy as np
import xlrd

BRADFORD = np.array([[0.8951, 0.2664, -0.1614], [-0.7502, 1.7135, 0.0367], [0.0389, -0.0685, 1.0296]])
SRGB = [(0.64, 0.33), (0.30, 0.60), (0.15, 0.06)]
D65 = (0.3127, 0.3290)
# What each full color is made of, in the order of the report, then white
FULL = np.array([[1, 0, 0], [0, 1, 0], [0, 0, 1], [1, 1, 0], [0, 1, 1], [1, 0, 1], [1, 1, 1]])


def read(path):
    """The values of the grays (0 to 1), their light and that of the full colors, each as X, Y, Z."""
    book = xlrd.open_workbook(path, logfile=sys.stderr)

    def rows(name):
        sheet = book.sheet_by_name(name)
        found = {sheet.cell_value(i, 0): sheet.row_values(i)[1:] for i in range(sheet.nrows)}
        return found, np.array([found[axis] for axis in "XYZ"], dtype=float).T

    grays, gray_light = rows("GrayScaleSheet")
    colors, color_light = rows("PrimariesSheet")
    assert colors["Measure"] == ["Red", "Green", "Blue", "Yellow", "Cyan", "Magenta"]
    return np.array(grays["% White"]) / 100, gray_light, color_light


def light_of(x, y):
    """X, Y, Z of a color that is given by its place in the CIE diagram, with Y = 1."""
    return np.array([x / y, 1, (1 - x - y) / y])


def to_srgb(light):
    return np.where(light <= 0.0031308, light * 12.92, 1.055 * np.abs(light) ** (1 / 2.4) - 0.055)


def table(numbers):
    """The exponents for 0, 0.1 ... 1, as the shader has them."""
    v = np.arange(11) / 10
    return numbers[0] + numbers[1] * v + numbers[2] * v * v


def shown(v, numbers):
    """The light of a channel for values, as the shader works it out."""
    return np.where(v > 0, np.maximum(v, 1e-5) ** np.interp(v, np.arange(11) / 10, table(numbers)), 0)


def matrix_of(channels):
    white = channels.sum(axis=1)
    srgb = np.array([light_of(*place) for place in SRGB]).T
    srgb = srgb * np.linalg.solve(srgb, light_of(*D65))
    scale = np.diag(BRADFORD @ light_of(*D65) / (BRADFORD @ white))
    return np.linalg.inv(srgb) @ np.linalg.inv(BRADFORD) @ scale @ BRADFORD @ channels


def curve_of(v, light):
    # The logarithm of the light is the exponent times that of the value, so this is linear in a, b
    # and c. The weight turns a small step of the logarithm into one of the sRGB value.
    step = 1e-4
    weight = (to_srgb(light * (1 + step)) - to_srgb(light * (1 - step))) / (2 * step)
    part = weight * np.log(v)
    goal = weight * np.log(light)
    terms = np.array([part, part * v, part * v * v]).T
    numbers = np.linalg.lstsq(terms, goal, rcond=None)[0].round(4)
    if numbers.sum() < 0:
        terms = np.array([part * (1 - v * v), part * (v - v * v)]).T
        a, b = np.linalg.lstsq(terms, goal, rcond=None)[0].round(4)
        numbers = np.array([a, b, -(a + b)])
    assert np.diff(shown(np.arange(256) / 255, numbers)).min() >= 0, "The curve falls"
    return numbers


def main(path):
    v, grays, colors = read(path)
    full = np.vstack([colors, grays[-1]]) - grays[0]
    channels = np.linalg.lstsq(FULL, full, rcond=None)[0].T
    light = np.linalg.solve(channels, (grays - grays[0]).T).T
    matrix = matrix_of(channels)
    curves = [curve_of(v[1:-1], light[1:-1, i]) for i in range(3)]

    print(path)
    print("    {{")
    for numbers in curves:
        print("        Exponents({:.4f}f, {:.4f}f, {:.4f}f),".format(*(numbers + 0.0)))
    print("    }},\n    {{")
    for column in matrix.T:
        print("        {{{:.4f}f, {:.4f}f, {:.4f}f}},".format(*column))
    print("    }},")
    sums = np.abs(FULL @ channels.T - full).max() / channels.sum(axis=1)[1]
    off = [np.abs(to_srgb(shown(v, curves[i])) - to_srgb(light[:, i])).max() * 255 for i in range(3)]
    print(f"The full colors add up to within {sums:.2%} of the light of white.")
    print("Red, green and blue are at most {:.1f}, {:.1f} and {:.1f} of 255 off the grays.\n".format(*off))


for report in sys.argv[1:]:
    main(report)
