#!/usr/bin/env python3
# Copyright Fusion3DS Emulator Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.

"""Finds settings that Android's default settings file neither has nor leaves out on purpose.

The Android app stops at its first start with a user folder if there is one (Config::Reload).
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
sys.exit(1 if missing or len(keys) < 100 else 0)
