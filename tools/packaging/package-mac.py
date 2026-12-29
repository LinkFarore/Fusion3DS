#!/usr/bin/env python3
# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.
"""Makes the download for Macs from a build. Runs on a Mac.

    python3 tools/packaging/package-mac.py --build <build folder> --arch <arm64 or x86_64>
        --compiler <folder made by pick-compiler-mac.sh> --version <version> --out <new folder>

`ninja bundle` has to be done in the build folder before.
"""

import argparse
import importlib.util
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
SPEC = importlib.util.spec_from_file_location("windows", os.path.join(HERE, "package-windows.py"))
WINDOWS = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(WINDOWS)

MAGIC = b"\xcf\xfa\xed\xfe"  # of a Mach-O file for one kind of 64 bit processor


def run(*command):
    subprocess.run(command, check=True)


def main():
    parser = argparse.ArgumentParser()
    for name in ("build", "arch", "compiler", "version", "out"):
        parser.add_argument("--" + name, required=True)
    options = parser.parse_args()
    if os.path.exists(options.out):
        sys.exit("{} is there already".format(options.out))

    name = "Fusion3DS-{}-mac-{}".format(
        options.version, {"arm64": "apple-silicon", "x86_64": "intel"}[options.arch])
    app = os.path.join(options.out, "Fusion3DS.app")
    contents = os.path.join(app, "Contents")
    shutil.copytree(os.path.join(options.build, "bundle", "fusion3ds.app"), app, symlinks=True)
    program = os.path.join(contents, "MacOS", "fusion3ds")
    with open(program, "rb") as file:
        if options.version.encode() not in file.read():
            sys.exit("The build does not have the version {}. Set FUSION3DS_VERSION."
                     .format(options.version))
    WINDOWS.check_news(options.version)

    recompiler = os.path.join(contents, "Resources", "recompiler")
    if not os.path.exists(os.path.join(recompiler, "3dsrecomp")):
        sys.exit("The build has no recompiler. It needs Rust.")
    shutil.copytree(options.compiler, os.path.join(recompiler, "compiler"), symlinks=True)
    WINDOWS.copy_licences(os.path.join(contents, "Resources", "licences"))

    programs = []
    for folder, _, names in os.walk(app):
        for file in names:
            path = os.path.join(folder, file)
            if WINDOWS.FOREIGN.search(file):
                sys.exit("{} does not belong in the download".format(path))
            if os.path.islink(path):
                continue
            with open(path, "rb") as data:
                if data.read(4) == MAGIC:
                    programs.append(path)
    for path in programs:
        run("lipo", path, "-verify_arch", options.arch)
        # Signing the app does not sign programs among its resources
        if path.startswith(recompiler):
            run("codesign", "--force", "--sign", "-", path)
    run("codesign", "--force", "--sign", "-", app)
    run("codesign", "--verify", "--deep", "--strict", "--verbose=2", app)

    packed = os.path.join(options.out, name + ".zip")
    run("ditto", "-c", "-k", "--sequesterRsrc", "--keepParent", app, packed)
    print("{}: {:.1f} MB".format(packed, os.path.getsize(packed) / 1e6))


if __name__ == "__main__":
    main()
