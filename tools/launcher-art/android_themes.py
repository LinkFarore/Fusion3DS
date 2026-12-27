# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.
"""Makes the colors of the Android app's pages from the themes of the home screen.

    python tools/launcher-art/android_themes.py
"""

import json
import os

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
THEMES = os.path.join(ROOT, "dist", "launcher_themes")
OUT = os.path.join(ROOT, "src", "android", "app", "src", "main", "res", "values",
                   "fusion_themes.xml")
WHITE, BLACK = (255, 255, 255), (0, 0, 0)


def parse(text):
    return tuple(int(text[i:i + 2], 16) for i in (1, 3, 5))


def mix(a, b, part):
    return tuple(round(x + (y - x) * part) for x, y in zip(a, b))


def luminance(color):
    linear = [c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4
              for c in (v / 255 for v in color)]
    return 0.2126 * linear[0] + 0.7152 * linear[1] + 0.0722 * linear[2]


def contrast(a, b):
    x, y = luminance(a), luminance(b)
    return (max(x, y) + 0.05) / (min(x, y) + 0.05)


def readable(color, *backs, least=4.5):
    """The color, moved towards white or black until it can be read on all of these."""
    goal = WHITE if min(contrast(WHITE, b) for b in backs) > \
        min(contrast(BLACK, b) for b in backs) else BLACK
    for step in range(21):
        result = mix(color, goal, step / 20)
        if all(contrast(result, b) >= least for b in backs):
            return result
    raise SystemExit("no readable color for {} on {}".format(color, backs))


def palette(theme):
    surface = parse(theme["card"])
    text = readable(parse(theme["card_text"]), surface, least=7)
    accent = parse(theme["accent"])
    glow = parse(theme["cursor"])
    raised = mix(surface, accent, 0.10)
    primary = readable(accent, surface, raised)
    primary_box = mix(surface, accent, 0.24)
    second_box = mix(surface, accent, 0.16)
    third = readable(glow, surface)
    third_box = mix(surface, glow, 0.22)
    return {
        "colorPrimary": primary,
        "colorOnPrimary": readable(surface, primary),
        "colorPrimaryContainer": primary_box,
        "colorOnPrimaryContainer": readable(text, primary_box),
        "colorSecondary": primary,
        "colorOnSecondary": readable(surface, primary),
        "colorSecondaryContainer": second_box,
        "colorOnSecondaryContainer": readable(text, second_box),
        "colorTertiary": third,
        "colorOnTertiary": readable(surface, third),
        "colorTertiaryContainer": third_box,
        "colorOnTertiaryContainer": readable(text, third_box),
        "android:colorBackground": surface,
        "colorOnBackground": text,
        "colorSurface": surface,
        "colorOnSurface": text,
        "colorSurfaceVariant": raised,
        "colorOnSurfaceVariant": readable(parse(theme["card_muted"]), surface, raised),
        "colorOutline": readable(mix(surface, text, 0.5), surface, least=3),
        "colorOnSurfaceInverse": surface,
        "colorSurfaceInverse": text,
        "colorPrimaryInverse": readable(accent, text),
    }


def main():
    lines = ['<?xml version="1.0" encoding="utf-8"?>',
             "<!-- Made by tools/launcher-art/android_themes.py -->", "<resources>"]
    for name in sorted(os.listdir(THEMES)):
        path = os.path.join(THEMES, name, "theme.json")
        if not os.path.exists(path):
            continue
        with open(path, encoding="utf-8") as file:
            colors = palette(json.load(file))
        light = luminance(colors["colorSurface"]) > 0.3
        lines += ["", '    <style name="Theme.Fusion.{}" parent="Theme.Fusion">'.format(
            name.capitalize())]
        lines += ['        <item name="{}">#{:02x}{:02x}{:02x}</item>'.format(role, *color)
                  for role, color in colors.items()]
        lines += ['        <item name="android:windowLightStatusBar">{}</item>'.format(
            str(light).lower()), "    </style>"]
        print(name, "light" if light else "dark")
    lines += ["", "</resources>", ""]
    with open(OUT, "w", encoding="utf-8", newline="\n") as file:
        file.write("\n".join(lines))


if __name__ == "__main__":
    main()
