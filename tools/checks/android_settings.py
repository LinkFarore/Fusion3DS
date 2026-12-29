#!/usr/bin/env python3
# Copyright Fusion3DS Emulator Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.

"""Finds settings that Android's default settings file neither has nor leaves out on purpose.

The Android app stops at its first start with a user folder if there is one (Config::Reload).
Also compares the ready looks of the screen in the Android app with those in the C++ code.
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
sys.exit(1 if missing or len(keys) < 100 or not same else 0)
