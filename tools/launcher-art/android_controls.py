# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.
"""Draws the buttons on the touch screen of the Android app, the cartridge and the missing icon.

    python tools/launcher-art/android_controls.py

Needs Pillow and numpy. The letters are Nunito (dist/launcher_themes/fonts).
"""

import math
import os

import numpy
from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
OUT = os.path.join(ROOT, "src", "android", "app", "src", "main", "res", "drawable-nodpi")
FONT = os.path.join(ROOT, "dist", "launcher_themes", "fonts", "Nunito-ExtraBold.ttf")

SIZE = 384
BIG = SIZE * 4  # Drawn larger, for smooth edges
BLUE, RED = (38, 160, 232), (232, 52, 68)
TOP, BOTTOM = (62, 70, 100), (24, 28, 46)
WHITE = (246, 249, 255)


def ramp(start, end, angle):
    """A picture that goes from one color to the other."""
    x = numpy.linspace(-0.5, 0.5, BIG)
    along = x[None, :] * math.cos(angle) + x[:, None] * math.sin(angle)
    part = numpy.clip(along + 0.5, 0, 1)[..., None]
    colors = numpy.array(start) * (1 - part) + numpy.array(end) * part
    return Image.fromarray(colors.round().astype("uint8"), "RGB")


DOWN = ramp(TOP, BOTTOM, math.pi / 2)
FUSION = ramp(BLUE, RED, math.pi / 5)


def mask(draw_shape):
    image = Image.new("L", (BIG, BIG), 0)
    draw_shape(ImageDraw.Draw(image))
    return image


def shrink(shape, by):
    """The shape without its edge. By a blur, because a filter this wide would take minutes."""
    small = shape.resize((SIZE, SIZE), Image.BOX)
    steps = max(1, round(by * SIZE))
    padded = Image.new("L", (SIZE + 2 * steps, SIZE + 2 * steps), 0)
    padded.paste(small, (steps, steps))
    y, x = numpy.mgrid[-steps:steps + 1, -steps:steps + 1]
    disc = x * x + y * y <= steps * steps
    data = numpy.asarray(padded).astype("uint8")
    result = numpy.full((SIZE, SIZE), 255, dtype="uint8")
    for v, u in zip(*numpy.nonzero(disc)):
        result = numpy.minimum(result, data[v:v + SIZE, u:u + SIZE])
    return Image.fromarray(result, "L").resize((BIG, BIG), Image.BICUBIC)


def compose(shape, sign=None, pressed=False, ring=0.026):
    """A dark button with a light edge. A pressed one has the colors of the double helix."""
    inside = shrink(shape, ring)
    image = Image.new("RGBA", (BIG, BIG))
    image.paste(Image.new("RGB", (BIG, BIG), WHITE), (0, 0), shape)
    image.paste(FUSION if pressed else DOWN, (0, 0), inside)
    if not pressed:
        # A thin line of the two colors inside the edge
        line = ImageChops.subtract(inside, shrink(shape, ring + 0.016))
        image.paste(FUSION, (0, 0), line)
    if sign:
        image.paste(Image.new("RGB", (BIG, BIG), WHITE), (0, 0), ImageChops.multiply(sign, shape))
    return image


def save(image, name):
    image.resize((SIZE, SIZE), Image.LANCZOS).save(os.path.join(OUT, name + ".png"))


def text(words, height, center=(0.5, 0.5)):
    def draw_text(draw):
        font = ImageFont.truetype(FONT, round(height * BIG))
        draw.text((center[0] * BIG, center[1] * BIG), words, 255, font, anchor="mm")
    image = mask(draw_text)
    # Capitals stand a little above the middle of the line
    box = image.getbbox()
    return ImageChops.offset(image, 0, round(center[1] * BIG - (box[1] + box[3]) / 2))


def circle(radius, center=(0.5, 0.5)):
    x, y, r = center[0] * BIG, center[1] * BIG, radius * BIG
    return mask(lambda draw: draw.ellipse((x - r, y - r, x + r, y + r), 255))


def box(left, top, right, bottom, radius, corners=None):
    area = [round(v * BIG) for v in (left, top, right, bottom)]
    return mask(lambda draw: draw.rounded_rectangle(area, radius * BIG, 255, corners=corners))


def shapes(points):
    return mask(lambda draw: [draw.polygon([(x * BIG, y * BIG) for x, y in part], 255)
                              for part in points])


def pair(name, shape, sign):
    save(compose(shape, sign), name)
    save(compose(shape, sign, True), name + "_pressed")


def shoulder():
    """The left one: round towards the outer edge of the device."""
    body = box(0.004, 0.255, 0.996, 0.745, 0.085)
    round_side = mask(lambda draw: (
        draw.pieslice((0.004 * BIG, 0.255 * BIG, 0.996 * BIG, 1.235 * BIG), 180, 270, 255),
        draw.rectangle((0.5 * BIG, 0, BIG, BIG), 255)))
    return ImageChops.multiply(body, round_side)


def cross():
    return ImageChops.lighter(box(0.004, 0.335, 0.996, 0.665, 0.07),
                              box(0.335, 0.004, 0.665, 0.996, 0.07))


def arrow(direction):
    """The sign on an arm of the cross: 0 is up, then clockwise."""
    angle = direction * math.pi / 2

    def turn(x, y):
        return (0.5 + x * math.cos(angle) - y * math.sin(angle),
                0.5 + x * math.sin(angle) + y * math.cos(angle))
    return shapes([[turn(0, -0.425), turn(0.075, -0.315), turn(-0.075, -0.315)]])


def direction_pad(name, held):
    image = compose(cross())
    arms = [box(0.335, 0.004, 0.665, 0.45, 0.07), None, None, box(0.004, 0.335, 0.45, 0.665, 0.07)]
    light = Image.new("L", (BIG, BIG), 0)
    for direction in held:
        light = ImageChops.lighter(light, arms[direction])
    light = ImageChops.multiply(light.filter(ImageFilter.GaussianBlur(BIG * 0.02)),
                                shrink(cross(), 0.026))
    image.paste(FUSION, (0, 0), light)
    for direction in range(4):
        sign = arrow(direction)
        if held and direction not in held:
            sign = sign.point(lambda value: value * 2 // 5)
        image.paste(Image.new("RGB", (BIG, BIG), WHITE), (0, 0), sign)
    save(image, name)


def stick(name, radius, pressed_radius, sign=None):
    def cap(size, pressed):
        shape = circle(size)
        image = compose(shape, None, pressed, 0.02)
        hollow = ImageChops.subtract(circle(size * 0.72), circle(size * 0.68))
        image.paste(Image.new("RGB", (BIG, BIG), WHITE), (0, 0),
                    hollow.point(lambda value: value // 2))
        if sign:
            image.paste(Image.new("RGB", (BIG, BIG), WHITE), (0, 0), sign)
        return image
    save(cap(radius, False), name)
    save(cap(pressed_radius, True), name + "_pressed")
    ring = circle(0.498)
    image = Image.new("RGBA", (BIG, BIG))
    image.paste(Image.new("RGB", (BIG, BIG), BOTTOM), (0, 0),
                ring.point(lambda value: value * 5 // 8))
    image.paste(Image.new("RGB", (BIG, BIG), WHITE), (0, 0),
                ImageChops.subtract(ring, circle(0.478)))
    image.paste(FUSION, (0, 0), ImageChops.subtract(circle(0.478), circle(0.462)))
    save(image, name + "_range")


def screens():
    outer = ImageChops.lighter(
        ImageChops.subtract(box(0.2, 0.22, 0.66, 0.5, 0.05), box(0.245, 0.265, 0.615, 0.455, 0.02)),
        Image.new("L", (BIG, BIG), 0))
    second = box(0.34, 0.5, 0.8, 0.78, 0.05)
    outer = ImageChops.subtract(outer, box(0.31, 0.47, 0.83, 0.81, 0.07))
    return ImageChops.lighter(outer, second)


def screen_in_the_middle():
    frame = ImageChops.subtract(box(0.17, 0.27, 0.83, 0.73, 0.05), box(0.215, 0.315, 0.785, 0.685, 0.02))
    return ImageChops.lighter(frame, box(0.31, 0.36, 0.69, 0.64, 0.03))


def house():
    roof = shapes([[(0.5, 0.2), (0.82, 0.5), (0.74, 0.5), (0.26, 0.5), (0.18, 0.5)]])
    walls = box(0.28, 0.46, 0.72, 0.76, 0.03)
    door = box(0.43, 0.56, 0.57, 0.77, 0.02)
    return ImageChops.subtract(ImageChops.lighter(roof, walls), door)


def two_buttons():
    back = circle(0.17, (0.39, 0.39))
    front = circle(0.17, (0.61, 0.61))
    back = ImageChops.subtract(back, circle(0.125, (0.39, 0.39)))
    return ImageChops.lighter(ImageChops.subtract(back, circle(0.2, (0.61, 0.61))), front)


def helix(draw, area, width, turns=1.0):
    """Two strands that cross, as in the program's icon."""
    left, top, right, bottom = area
    steps = 200
    for color, side in ((BLUE, 1), (RED, -1)):
        points = [((left + right) / 2
                   + side * (right - left) / 2 * math.cos(turns * 2 * math.pi * i / steps),
                   top + (bottom - top) * i / steps) for i in range(steps + 1)]
        for x, y in points:
            draw.ellipse((x - width, y - width, x + width, y + width), color)


def card(name, size, broken):
    body = ImageChops.lighter(box(0.14, 0.06, 0.86, 0.94, 0.09), box(0.80, 0.16, 0.92, 0.36, 0.03))
    image = Image.new("RGBA", (BIG, BIG))
    image.paste(Image.new("RGB", (BIG, BIG), BOTTOM), (0, 0), body)
    image.paste(ramp((236, 240, 248), (196, 204, 220), math.pi / 2), (0, 0), shrink(body, 0.05))
    label = box(0.26, 0.18, 0.74, 0.66, 0.05)
    image.paste(DOWN, (0, 0), label)
    if broken:
        image.paste(Image.new("RGB", (BIG, BIG), WHITE), (0, 0), text("?", 0.44, (0.5, 0.42)))
    else:
        helix(ImageDraw.Draw(image), (0.40 * BIG, 0.25 * BIG, 0.60 * BIG, 0.59 * BIG), 0.026 * BIG)
    draw = ImageDraw.Draw(image)
    for i in range(6):
        x = 0.28 + i * 0.077
        draw.rounded_rectangle((x * BIG, 0.74 * BIG, (x + 0.045) * BIG, 0.85 * BIG), 0.012 * BIG,
                               (120, 130, 152))
    image.resize((size, size), Image.LANCZOS).save(os.path.join(OUT, name + ".png"))


def main():
    os.makedirs(OUT, exist_ok=True)
    disc = circle(0.498)
    for letter in "abxy":
        pair("button_" + letter, disc, text(letter.upper(), 0.62))
    pair("button_start", disc, text("START", 0.25))
    pair("button_select", disc, text("SELECT", 0.225))
    pair("button_home", disc, house())
    pair("button_combo", disc, two_buttons())
    pair("button_turbo", disc, shapes([[(0.24, 0.3), (0.5, 0.5), (0.24, 0.7)],
                                       [(0.5, 0.3), (0.78, 0.5), (0.5, 0.7)]]))
    pair("button_lower_screen", disc, screen_in_the_middle())
    pair("button_swap", box(0.004, 0.004, 0.996, 0.996, 0.2), screens())
    left = shoulder()
    pair("button_l", left, text("L", 0.36, (0.6, 0.5)))
    pair("button_r", left.transpose(Image.FLIP_LEFT_RIGHT), text("R", 0.36, (0.4, 0.5)))
    bar = box(0.004, 0.255, 0.996, 0.745, 0.16)
    pair("button_zl", bar, text("ZL", 0.36))
    pair("button_zr", bar, text("ZR", 0.36))
    direction_pad("dpad", [])
    direction_pad("dpad_pressed_one_direction", [0])
    direction_pad("dpad_pressed_two_directions", [0, 3])
    stick("stick_main", 0.33, 0.33)
    stick("stick_c", 0.38, 0.43, text("C", 0.34))

    # Four buttons with A lit, for the question which layout a controller has
    image = Image.new("RGBA", (BIG, BIG))
    for letter, x, y in (("X", 0.5, 0.185), ("Y", 0.185, 0.5), ("A", 0.815, 0.5), ("B", 0.5, 0.815)):
        button = compose(disc, text(letter, 0.62), letter == "A")
        side = round(BIG * 0.36)
        button = button.resize((side, side), Image.LANCZOS)
        image.paste(button, (round(x * BIG - side / 2), round(y * BIG - side / 2)), button)
    save(image, "automap_face_buttons")

    card("cartridge", 128, False)
    card("no_icon", SIZE, True)


if __name__ == "__main__":
    main()
