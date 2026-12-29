#!/usr/bin/env python3
# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.

"""Compares the native functions that the Android app declares in Kotlin with those in C++.

The app builds without a word if a name, a number or a type differs. It then stops at the first call,
or a function gets values that are none.
"""

import pathlib
import re
import sys

root = pathlib.Path(__file__).resolve().parents[2]
main = root / "src/android/app/src/main"
types = {
    "Unit": "void",
    "Short": "jshort",
    "Int": "jint",
    "Long": "jlong",
    "Boolean": "jboolean",
    "Float": "jfloat",
    "Double": "jdouble",
    "String": "jstring",
    "ByteArray": "jbyteArray",
    "ShortArray": "jshortArray",
    "IntArray": "jintArray",
    "LongArray": "jlongArray",
    "BooleanArray": "jbooleanArray",
    "DoubleArray": "jdoubleArray",
}
# They are made by a macro, one for each setting
generated = {"SettingKeys.kt"}


def jni_type(kotlin):
    kotlin = kotlin.strip().rstrip("?")
    if kotlin.startswith("Array<"):
        return "jobjectArray"
    return types.get(kotlin, "jobject")


def parts(text):
    return [part.strip() for part in text.split(",") if part.strip()]


def escape(name):
    return name.replace("_", "_1")


found = {}
for path in sorted(main.glob("jni/**/*.cpp")):
    text = re.sub(r"\[\[maybe_unused\]\]", "", path.read_text(encoding="utf-8"))
    for match in re.finditer(r"([\w*]+)\s+(?:JNICALL\s+)?Java_(\w+)\s*\(([^)]*)\)\s*\{", text):
        result, name, arguments = match.groups()
        found[name] = [result] + [re.split(r"[\s*]+", part)[0] for part in parts(arguments)[2:]]

wrong = []
count = 0
for path in sorted(main.glob("java/**/*.kt")):
    if path.name in generated:
        continue
    text = path.read_text(encoding="utf-8")
    package = re.search(r"^package (\S+)", text, re.M).group(1)
    owner = escape(package).replace(".", "_") + "_" + escape(path.stem)
    pattern = r"external fun (\w+)\s*\(([^)]*)\)(?::\s*([\w<>?.]+))?"
    for name, arguments, result in re.findall(pattern, text):
        count += 1
        wanted = [jni_type(result or "Unit")]
        wanted += [jni_type(part.split(":")[1]) for part in parts(arguments)]
        # A function in a companion object may be exported under another name
        names = [f"{owner}_{escape(name)}", f"{owner}_00024Companion_{escape(name)}"]
        native = next((found[candidate] for candidate in names if candidate in found), None)
        if native != wanted:
            wrong.append(f"{path.stem}.{name}: Kotlin {wanted}, C++ {native or 'has none'}")

print("\n".join(wrong))
print(f"{count} native functions of the Android app, {len(wrong)} differ from C++")
sys.exit(1 if wrong or count < 100 else 0)
