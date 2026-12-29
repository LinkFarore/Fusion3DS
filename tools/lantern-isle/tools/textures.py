# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.

"""Paints all textures of the demo from code. Most are nearly white, as the models' colors tint
them. Fixed seeds: the same pictures come out each time."""
import math
import os
import sys
import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'gfx')
FONTS = sys.argv[1] if len(sys.argv) > 1 else ''


def noise(size, cells, seed, octaves=3):
    """Soft noise from 0 to 1 that repeats at the borders."""
    random = np.random.default_rng(seed)
    total = np.zeros((size, size))
    weight = 0.0
    for octave in range(octaves):
        n = cells << octave
        grid = random.random((n, n))
        at = np.arange(size) * n / size
        i = at.astype(int)
        f = at - i
        f = f * f * (3 - 2 * f)
        j = (i + 1) % n
        rows = grid[i] * (1 - f)[:, None] + grid[j] * f[:, None]
        part = rows[:, i] * (1 - f) + rows[:, j] * f
        total += part * 0.5 ** octave
        weight += 0.5 ** octave
    total /= weight
    return (total - total.min()) / (total.max() - total.min())


def save(name, array, mode='RGB'):
    array = np.clip(np.asarray(array), 0, 255).astype(np.uint8)
    Image.fromarray(array, mode).save(os.path.join(OUT, name + '.png'))


def tint(gray, low, high):
    low, high = np.array(low, float), np.array(high, float)
    return low + (high - low) * gray[..., None]


class Tile:
    """A drawing that goes on at the opposite border."""

    def __init__(self, size, color, over=4):
        self.size, self.over = size, over
        self.image = Image.new('RGB', (size * over, size * over), color)
        self.draw = ImageDraw.Draw(self.image)

    def polygon(self, points, fill, down=True):
        w = self.size * self.over
        for dx in (-w, 0, w):
            for dy in (-w, 0, w) if down else (0,):
                self.draw.polygon([(x * self.over + dx, y * self.over + dy) for x, y in points],
                                  fill=fill)

    def done(self):
        return np.asarray(self.image.resize((self.size, self.size), Image.LANCZOS), dtype=float)


def shade(color, factor):
    return tuple(int(max(0, min(255, c * factor))) for c in color)


def grass():
    size = 512
    random = np.random.default_rng(11)
    tile = Tile(size, (118, 193, 84), 3)
    base = tile.image
    soft = tint(noise(size, 4, 5, 3), (110, 186, 80), (132, 205, 92))
    base.paste(Image.fromarray(soft.astype(np.uint8)).resize(base.size, Image.BICUBIC))
    for i in range(2600):
        x, y = random.random(2) * size
        length = random.uniform(9, 20)
        lean = random.uniform(-7, 7)
        width = random.uniform(1.4, 2.6)
        f = random.uniform(0.86, 1.15)
        color = shade((120, 196, 84), f) if random.random() < 0.8 else shade((160, 216, 98), f)
        tile.polygon([(x - width, y), (x + width, y), (x + lean, y - length)], color)
    save('grass', tile.done())


def dirt():
    size = 256
    random = np.random.default_rng(12)
    tile = Tile(size, (0, 0, 0))
    soft = tint(noise(size, 4, 6, 4), (218, 180, 124), (240, 208, 152))
    tile.image.paste(Image.fromarray(soft.astype(np.uint8)).resize(tile.image.size, Image.BICUBIC))
    for i in range(70):
        x, y = random.random(2) * size
        r = random.uniform(2, 8)
        turn = random.random() * 6.28
        n = 7
        ring = [(x + r * math.cos(turn + k * 6.283 / n) * random.uniform(0.8, 1.1),
                 y + 0.8 * r * math.sin(turn + k * 6.283 / n) * random.uniform(0.8, 1.1))
                for k in range(n)]
        f = random.uniform(0.86, 1.06)
        tile.polygon([(a + 1, b + 2) for a, b in ring], shade((196, 156, 104), 1))
        tile.polygon(ring, shade((238, 212, 164), f))
    save('dirt', tile.done())


def tiles():
    size, rows, columns = 256, 6, 6
    random = np.random.default_rng(13)
    tile = Tile(size, (150, 146, 150))
    w, h = size / columns, size / rows
    tone = random.uniform(0.86, 1.0, (rows, columns))
    for row in range(rows, -2, -1):  # From below, as each row lies on the one under it
        for column in range(columns):
            x = (column + (0.5 if row % 2 else 0)) * w
            y = row * h
            f = tone[row % rows, column]
            round_end = [(x + w / 2 - w * 0.47 * math.cos(a), y + h * 0.82 + h * 0.42 * math.sin(a))
                         for a in np.linspace(0, math.pi, 12)]
            whole = [(x + w * 0.03, y)] + round_end + [(x + w * 0.97, y)]
            tile.polygon([(a, b + 4) for a, b in whole], (122, 116, 122), False)
            tile.polygon(whole, shade((250, 248, 248), f), False)
            tile.polygon([(a * 0.86 + (x + w / 2) * 0.14, b - h * 0.12) for a, b in whole],
                         shade((255, 254, 254), f * 1.03), False)
    save('tiles', tile.done())


def planks():
    size = 256
    random = np.random.default_rng(14)
    tile = Tile(size, (168, 158, 150))
    count = 4
    w = size / count
    for i in range(count):
        f = random.uniform(0.9, 1.0)
        x = i * w
        tile.polygon([(x + 2, -2), (x + w - 2, -2), (x + w - 2, size + 2), (x + 2, size + 2)],
                     shade((250, 246, 240), f))
        for _ in range(9):
            gx = x + random.uniform(6, w - 6)
            gy = random.random() * size
            length = random.uniform(30, 130)
            tile.polygon([(gx - 1.2, gy), (gx, gy - 6), (gx + 1.2, gy), (gx + 0.8, gy + length),
                          (gx - 0.8, gy + length)], shade((214, 204, 194), f))
    save('planks', tile.done())


def bricks():
    size, rows = 256, 5
    random = np.random.default_rng(15)
    tile = Tile(size, (164, 160, 162))
    h = size / rows
    for row in range(rows):
        x = (row % 2) * 36.0
        end = x + size
        while x < end - 1:
            w = min(random.uniform(50, 84), end - x)
            if end - x - w < 34:
                w = end - x
            f = random.uniform(0.84, 1.0)
            b = 4
            ring = [(x + b, row * h + 3), (x + w - b, row * h + 3), (x + w - 3, row * h + b + 2),
                    (x + w - 3, (row + 1) * h - b - 2), (x + w - b, (row + 1) * h - 3),
                    (x + b, (row + 1) * h - 3), (x + 3, (row + 1) * h - b - 2),
                    (x + 3, row * h + b + 2)]
            tile.polygon(ring, shade((226, 223, 224), f))
            tile.polygon([(a * 0.92 + (x + w / 2) * 0.08, c * 0.86 + (row * h + h / 2) * 0.14 - 2)
                          for a, c in ring], shade((250, 248, 248), f))
            x += w
    save('bricks', tile.done())


def plaster():
    size = 256
    gray = noise(size, 5, 16, 4) * 0.7 + noise(size, 24, 17, 2) * 0.3
    save('plaster', tint(gray, (232, 229, 226), (255, 255, 254)))


def rock():
    size = 256
    y = np.arange(size)[:, None] / size
    wave = noise(size, 3, 18, 3)
    bands = 0.5 + 0.5 * np.sin((y * 5 + wave * 0.9) * 2 * np.pi)
    gray = bands * 0.45 + noise(size, 8, 19, 4) * 0.55
    save('rock', tint(gray, (196, 192, 200), (255, 253, 250)))


def leaves():
    size = 256
    random = np.random.default_rng(20)
    tile = Tile(size, (208, 210, 204))
    for i in range(420):
        x, y = random.random(2) * size
        r = random.uniform(9, 17)
        f = 0.80 + 0.2 * i / 420 + random.uniform(-0.05, 0.05)
        a = random.uniform(-0.7, 0.7) + math.pi / 2
        c, s = math.cos(a), math.sin(a)
        leaf = [(0, -0.45), (0.45, -0.38), (1, 0), (0.45, 0.38), (0, 0.45), (-0.4, 0.2),
                (-0.4, -0.2)]
        tile.polygon([(x + r * (u * c - v * s) + 1, y + r * (u * s + v * c) + 3)
                      for u, v in leaf], (188, 192, 184))
        tile.polygon([(x + r * (u * c - v * s), y + r * (u * s + v * c)) for u, v in leaf],
                     shade((255, 255, 250), min(f, 1.0)))
    save('leaves', tile.done())


def water():
    size = 256
    random = np.random.default_rng(21)
    grid = 5
    points = np.array([((i + random.uniform(0.15, 0.85)) / grid * size, (j + random.uniform(0.15, 0.85)) / grid * size)
                       for i in range(grid) for j in range(grid)])
    y, x = np.mgrid[0:size, 0:size].astype(float)
    x += 9 * (noise(size, 6, 23, 2) - 0.5)
    y += 9 * (noise(size, 6, 24, 2) - 0.5)
    ways = []
    for px, py in points:
        ways.append(((x - px + size / 2) % size - size / 2, (y - py + size / 2) % size - size / 2))
    distance = np.array([np.hypot(*way) for way in ways])
    nearest = distance.argmin(axis=0)
    first = distance.min(axis=0)
    own = np.array([np.choose(nearest, [w[k] for w in ways]) if False else
                    np.take_along_axis(np.array([w[k] for w in ways]), nearest[None], 0)[0] for k in (0, 1)])
    border = np.full((size, size), 1e9)
    for i, way in enumerate(ways):
        # How far it is to the line between the two nearest points
        apart = np.hypot(way[0] - own[0], way[1] - own[1])
        d = np.where(nearest == i, 1e9, (distance[i] ** 2 - first ** 2) / (2 * np.maximum(apart, 1e-3)))
        border = np.minimum(border, d)
    line = np.exp(-(border / 2.6) ** 2) * (0.35 + 0.65 * noise(size, 5, 25, 2))
    color = tint(np.clip(border / 24, 0, 1), (104, 206, 240), (62, 172, 230))
    color = color * (1 - line[..., None] * 0.75) + 255 * line[..., None] * 0.75
    alpha = 160 + 80 * line
    save('water', np.dstack([color, alpha]), 'RGBA')


def fall():
    size = 256
    random = np.random.default_rng(22)
    streak = np.zeros((size, size))
    y = np.arange(size)
    for _ in range(90):
        x = random.random() * size
        width = random.uniform(2, 8)
        start = random.random() * size
        length = random.uniform(70, 220)
        dy = (y - start) % size
        tall = np.clip(np.sin(np.clip(dy / length, 0, 1) * np.pi), 0, 1)
        dx = np.abs(np.arange(size) - x)
        dx = np.minimum(dx, size - dx)
        streak = np.maximum(streak, np.outer(tall, np.exp(-(dx / width) ** 2)) *
                            random.uniform(0.5, 1))
    color = tint(streak, (112, 204, 240), (255, 255, 255))
    save('fall', np.dstack([color, 190 + 60 * streak]), 'RGBA')


def puff():
    size = 64
    y, x = (np.mgrid[0:size, 0:size] + 0.5) / size * 2 - 1
    r = np.hypot(x, y)
    alpha = np.clip(1 - r, 0, 1) ** 1.3 * 255
    save('puff', np.dstack([np.full((size, size, 3), 255.0), alpha]), 'RGBA')


def white():
    save('white', np.full((8, 8, 3), 255.0))


def face():
    """The fox: the mask of its face at the top left, its belly at the top right, plain fur below."""
    over = 4
    size = 512
    fur, cream = (244, 140, 58), (255, 240, 216)
    image = Image.new('RGB', (size * over, size * over), fur)
    draw = ImageDraw.Draw(image)

    def curve(points, fill, x0=0, y0=0, unit=256):
        draw.polygon([((x0 + x * unit) * over, (y0 + y * unit) * over) for x, y in points], fill)
    # The mask: two cheeks that meet at the nose
    points = []
    for a in np.linspace(0, 2 * math.pi, 160, endpoint=False):
        x, y = math.sin(a), -math.cos(a)
        wide = 0.355 * (1 + 0.10 * math.cos(2 * a))
        top = 0.255 if y < 0 else 0.33
        dip = 0.17 * math.exp(-(x / 0.33) ** 2) if y < 0 else 0
        points.append((0.5 + x * wide, 0.66 + y * top + dip))
    curve(points, cream)
    # The belly
    draw.ellipse([(256 + 60) * over, 40 * over, (512 - 60) * over, 250 * over], fill=cream)
    # Plain colors to point at: fur, cream
    draw.rectangle([256 * over, 256 * over, size * over, size * over], fill=cream)
    draw.rectangle([0, 256 * over, 255 * over, size * over], fill=fur)
    # The ears, front and back: each is 0.36 wide and 0.45 high in the model
    for x0, is_front in ((2, True), (155.6, False)):
        y0, unit = 258, 98.3  # From the tip, at the top, to the root
        draw.rectangle([(x0 - 1) * over, (y0 - 1) * over, (x0 + unit + 1) * over, (y0 + unit + 1) * over], fill=fur)
        draw.rectangle([(x0 - 1) * over, (y0 - 1) * over, (x0 + unit + 1) * over, (y0 + unit * 0.25) * over], fill=(104, 58, 46))
        if is_front:
            shape = [(0.5 + 0.30 * s * (1 - t) ** 0.8, 0.95 - 0.66 * t) for s, ts in ((1, np.linspace(0, 1, 30)), (-1, np.linspace(1, 0, 30))) for t in ts]
            curve(shape + [(0.5 - 0.2, 1.0), (0.5 + 0.2, 1.0)], cream, x0, y0, unit)
    save('fox', np.asarray(image.resize((size, size), Image.LANCZOS), dtype=float))


def ground(shape):
    """The colors of the isle's top: where the grass is light, and in alpha where the path is."""
    size = 1024
    from ground import EXTENT, path_distance, pond_distance, spots
    half = EXTENT
    at = (np.arange(size) + 0.5) / size * 2 * half - half
    x, z = np.meshgrid(at, at)
    soft = noise(size, 5, 31, 4)
    wide = noise(size, 9, 32, 3)
    path = path_distance(x, z)
    alpha = 1 - np.clip((path + (wide - 0.5) * 0.45) / 0.10 + 0.5, 0, 1)
    pond = pond_distance(x, z)
    shore = 1 - np.clip((pond - 0.12 + (wide - 0.5) * 0.35) / 0.10 + 0.5, 0, 1)
    alpha = np.maximum(alpha, shore)
    light = tint(soft, (212, 226, 205), (255, 255, 236))
    # Darker grass beside the path, so that it seems to lie a little deeper
    edge = np.exp(-(np.clip(path - 0.05, 0, None) / 0.22) ** 2)
    light *= (1 - 0.16 * edge * (1 - alpha))[..., None]
    for px, pz, r, amount in spots():
        d = np.hypot(x - px, z - pz) / r
        light *= (1 - amount * np.exp(-d ** 2 * 1.5))[..., None]
    # The bed of the pond gets deeper and bluer
    deep = np.clip(-pond / 1.0, 0, 1)[..., None]
    light = light * (1 - deep) + np.array((120, 190, 214)) * deep
    # tex3ds makes black what cannot be seen at all, so there is always a little.
    save('ground', np.dstack([light, 6 + alpha * 249]), 'RGBA')


def panel():
    """The lower screen: what the buttons do."""
    over = 3
    image = Image.new('RGB', (320 * over, 240 * over))
    y = np.linspace(0, 1, 240 * over)[:, None, None]
    image = Image.fromarray((np.array((20, 24, 36)) * (1 - y) + np.array((35, 42, 69)) * y).repeat(
        320 * over, axis=1).astype(np.uint8))
    draw = ImageDraw.Draw(image)
    font = lambda weight, size: ImageFont.truetype(os.path.join(FONTS, f'Nunito-{weight}.ttf'),
                                                   int(size * over))
    red, blue, pale = (255, 67, 80), (43, 188, 247), (226, 232, 246)
    # Two strands that wind around each other
    for i in range(1201):
        t = i / 1200
        px = (20 + 280 * t) * over
        for color, turn in ((red, 0), (blue, math.pi)):
            a = t * 6 * math.pi + turn
            near = math.cos(a)
            py = (92 + 9 * math.sin(a)) * over
            r = (1.7 + 0.7 * near) * over
            draw.ellipse([px - r, py - r, px + r, py + r],
                         fill=tuple(int(c * (0.78 + 0.22 * near)) for c in color))
    draw.text((160 * over, 30 * over), 'Lantern Isle', font=font('ExtraBold', 34), fill=(255,) * 3,
              anchor='mt')
    lines = [('D-Pad left, right', 'still views'), ('D-Pad up', 'camera trip'),
             ('A', 'stop and go on'), ('START', 'end')]
    for i, (key, text) in enumerate(lines):
        top = 120 + i * 26
        draw.text((148 * over, top * over), key, font=font('Bold', 15), fill=blue if i % 2 else red,
                  anchor='rt')
        draw.text((164 * over, top * over), text, font=font('SemiBold', 15), fill=pale, anchor='lt')
    small = image.resize((320, 240), Image.LANCZOS)
    whole = Image.new('RGB', (512, 256), (20, 24, 36))
    whole.paste(small, (0, 0))
    whole.save(os.path.join(OUT, 'panel.png'))


def icon():
    over = 8
    image = Image.new('RGB', (48 * over, 48 * over), (62, 168, 238))
    draw = ImageDraw.Draw(image)
    w = 48 * over

    def shape(points, fill):
        draw.polygon([(x * over, y * over) for x, y in points], fill=fill)
    draw.ellipse([4 * over, 27 * over, 44 * over, 39 * over], fill=(122, 200, 88))
    shape([(5, 34), (43, 34), (30, 44), (22, 46), (13, 42)], (150, 140, 158))
    draw.ellipse([4 * over, 26 * over, 44 * over, 37 * over], fill=(134, 212, 94))
    shape([(12, 18), (28, 18), (28, 32), (12, 32)], (255, 240, 214))
    shape([(9, 19), (20, 8), (31, 19)], (255, 67, 80))
    shape([(28, 12), (38, 12), (38, 33), (28, 33)], (255, 246, 228))
    shape([(26, 13), (33, 2), (40, 13)], (43, 188, 247))
    shape([(17, 24), (23, 24), (23, 32), (17, 32)], (150, 92, 58))
    draw.ellipse([31 * over, 17 * over, 35 * over, 22 * over], fill=(255, 208, 92))
    image.resize((48, 48), Image.LANCZOS).save(os.path.join(OUT, '..', 'icon.png'))


if __name__ == '__main__':
    os.makedirs(OUT, exist_ok=True)
    grass(), dirt(), tiles(), planks(), bricks(), plaster(), rock(), leaves(), water(), fall()
    puff(), white(), face(), ground(None), panel(), icon()
