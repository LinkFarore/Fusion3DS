#!/usr/bin/env python3
# Copyright Fusion3DS Emulator Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.

"""Finds settings that Android's default settings file neither has nor leaves out on purpose.

The Android app stops at its first start with a user folder if there is one (Config::Reload).
Also compares the ready looks of the screen in the Android app with those in the C++ code, and what
"Enhanced" turns on.
"""

import pathlib
import re
import sys

root = pathlib.Path(__file__).resolve().parents[2]
cmake = (root / "CMakeModules/GenerateSettingKeys.cmake").read_text()
# Keys that only the Qt or the SDL program has are added in "if" blocks
cmake = re.sub(r"\n\s*if ?\(.*?\n\s*endif ?\(\)", "\n", cmake, flags=re.S)
keys = set(re.findall(r'^\s*"(\w+)"', cmake, re.M))

ini = (root / "src/android/app/src/main/jni/default_ini.h").read_text()
omitted = ini.split("android_config_omitted_keys", 1)[1].split("};", 1)[0]
known = set(re.findall(r"Keys::(\w+)", omitted)) | set(re.findall(r"DECLARE_KEY\((\w+)\)", ini))

missing = sorted(keys - known)
print(f"{len(keys)} settings, missing on Android: {', '.join(missing) or 'none'}")

# The unit test compares these with the C++ code
test = (root / "src/tests/fusion/screen_look.cpp").read_text()
texts = re.findall(r'"([^"]+)"', test.split("AndroidTexts{", 1)[1].split("};", 1)[0])
kotlin = "src/android/app/src/main/java/org/citra/citra_emu/fusion/ScreenLooks.kt"
looks = re.findall(r'Look\(\s*"([^"]+)"', (root / kotlin).read_text())
same = len(texts) > 1 and texts == looks
print(f"{len(looks)} looks of the screen on Android, {'the same' if same else 'NOT the same'} as in C++")

# Original and Enhanced: the same settings with the same values. Only the resolution of Enhanced may
# differ, which the computer version takes from the screen and the graphics card.
presets = (root / "src/fusion/presets/presets.cpp").read_text()
enhanced = presets.split("Values Enhanced(", 1)[1].split("};", 1)[0]
on_computer = dict(re.findall(r"\.(\w+) = ([^,]+(?:\([^)]*\))?),\n", enhanced))
on_computer.pop("resolution", None)
strength = {"true": "on", "Normal": "1", "Strong": "2"}
on_computer = {name: strength.get(value.split("::")[-1]) for name, value in on_computer.items()}

folder = root / "src/android/app/src/main/java/org/citra/citra_emu"
settings = "".join((folder / f"features/settings/model/{name}Setting.kt").read_text()
                   for name in ("Int", "Boolean"))
defaults = {}
for name, key, default in re.findall(
        r"^\s*(\w+)\(\s*SettingKeys\.(\w+)\(\),\s*CitraSettings\.\w+,\s*([\w-]+)\s*\)", settings, re.M):
    defaults[name] = (key, default)
choice = (folder / "fusion/PictureChoice.kt").read_text()
switches = re.search(r"val switches =\s*listOf\((.*?)\)", choice, re.S).group(1)
strengths = re.search(r"val strengths =\s*listOf\((.*?)\)", choice, re.S).group(1)
on_android = {}
for text, off, on in ((switches, "false", "on"), (strengths, "0", "1")):
    for name in re.findall(r"Setting\.(\w+)", text):
        key, default = defaults[name]
        # Original is written with these values, so they have to be the ones of a new installation
        on_android[key] = on if default == off else f"{on}, but Original is not its default"
if defaults["RESOLUTION_FACTOR"][1] != "1":
    on_android["resolution_factor"] = "not 1 by default"
same_choice = len(on_computer) == 5 and on_computer == on_android
print(f"Enhanced on Android is {'the same' if same_choice else 'NOT the same'} as on a computer")
if not same_choice:
    print(f"  computer: {on_computer}\n  Android:  {on_android}")

sys.exit(1 if missing or len(keys) < 100 or not same or not same_choice else 0)
