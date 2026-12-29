#!/usr/bin/env python3
# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.
"""Makes the download for Linux, an AppImage, from a build in a conda environment.

    python tools/packaging/package-linux.py --build <build folder> --environment <conda environment>
        --compiler <folder made by pick-compiler-linux.sh> --runtime <runtime-x86_64 of AppImage>
        --version <version> --out <new folder>

The runtime comes from https://github.com/AppImage/type2-runtime. `mksquashfs` and `patchelf` have to
be in the PATH; the environment has both.
"""

import argparse
import importlib.util
import os
import re
import shutil
import stat
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
SPEC = importlib.util.spec_from_file_location("windows", os.path.join(HERE, "package-windows.py"))
WINDOWS = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(WINDOWS)

ROOT = WINDOWS.ROOT
ID = "app.fusion3ds.Fusion3DS"
PLUGINS = [
    "iconengines/libqsvgicon.so", "imageformats/libqgif.so", "imageformats/libqico.so",
    "imageformats/libqjpeg.so", "imageformats/libqsvg.so",
    "networkinformation/libqnetworkmanager.so", "platforminputcontexts/libcomposeplatforminputcontextplugin.so",
    "platforminputcontexts/libibusplatforminputcontextplugin.so", "platforms/libqoffscreen.so",
    "platforms/libqwayland.so", "platforms/libqxcb.so",
    "platformthemes/libqxdgdesktopportal.so", "tls/libqopensslbackend.so",
    "wayland-decoration-client", "wayland-graphics-integration-client", "wayland-shell-integration",
    "xcbglintegrations",
]
# These belong to the system: its C library, and what its graphics drivers and sound use too.
# See https://github.com/AppImageCommunity/pkg2appimage/blob/master/excludelist, except for FreeType:
# HarfBuzz needs a newer one than Ubuntu 20.04 has.
SYSTEM = re.compile(
    r"(ld-linux-x86-64|libanl|libc|libdl|libm|libmvec|libpthread|libresolv|librt|libutil|libGL|libEGL|"
    r"libGLdispatch|libGLX|libOpenGL|libdrm|libgbm|libxcb|libX11|libX11-xcb|libwayland-client|"
    r"libasound|libfontconfig|libexpat|libICE|libSM|libuuid|libz|libxcb-dri[23]|libvulkan)"
    r"\.so(\.\d+)*")
START = """#!/bin/sh
here=$(dirname "$(readlink -f "$0")")
# X11 first, on Wayland systems through XWayland: Qt's Wayland part needs libwayland 1.20, and older
# systems, such as Ubuntu 20.04 and Debian 11, would stop the program at its first window.
export QT_QPA_PLATFORM="${QT_QPA_PLATFORM:-xcb;wayland}"
exec "$here/usr/bin/fusion3ds" "$@"
"""


def needed(path):
    """The libraries that a file names."""
    output = subprocess.run(["patchelf", "--print-needed", path], capture_output=True, text=True,
                            check=True).stdout
    return output.split()


def place(source, target, up):
    """Copies a program or library, which then finds its libraries in usr/lib."""
    WINDOWS.copy(source, target)
    os.chmod(target, 0o755)
    subprocess.run(["strip", "--strip-unneeded", target], check=True)
    # Ubuntu and Debian leave libOpenGL out of a normal installation. libGL has the same functions.
    subprocess.run(["patchelf", "--replace-needed", "libOpenGL.so.0", "libGL.so.1", target],
                   check=True)
    subprocess.run(["patchelf", "--set-rpath", "$ORIGIN/" + up if up else "$ORIGIN", target],
                   check=True)


def main():
    parser = argparse.ArgumentParser()
    for name in ("build", "environment", "compiler", "runtime", "version", "out"):
        parser.add_argument("--" + name, required=True)
    options = parser.parse_args()
    if os.path.exists(options.out):
        sys.exit("{} is there already".format(options.out))
    built = os.path.join(options.build, "bin", "Release")
    app = os.path.join(options.out, "AppDir")
    usr = os.path.join(app, "usr")
    with open(os.path.join(built, "fusion3ds"), "rb") as file:
        if options.version.encode() not in file.read():
            sys.exit("The build does not have the version {}. Set FUSION3DS_VERSION."
                     .format(options.version))
    WINDOWS.check_news(options.version)

    libraries = os.path.join(options.environment, "lib")
    sources = [os.path.join(built, "fusion3ds")]
    place(sources[0], os.path.join(usr, "bin", "fusion3ds"), "../lib")
    recompiler = os.path.join(usr, "bin", "recompiler")
    WINDOWS.copy(os.path.join(built, "recompiler", "3dsrecomp"), os.path.join(recompiler, "3dsrecomp"))
    os.chmod(os.path.join(recompiler, "3dsrecomp"), 0o755)
    shutil.copytree(options.compiler, os.path.join(recompiler, "compiler"), symlinks=True)
    with open(os.path.join(usr, "bin", "qt.conf"), "w", encoding="utf-8") as file:
        file.write("[Paths]\nPrefix = ..\nPlugins = plugins\n")

    for plugin in PLUGINS:
        path = os.path.join(libraries, "qt6", "plugins", plugin)
        found = [path] if path.endswith(".so") else [
            os.path.join(path, name) for name in sorted(os.listdir(path))]
        for file in found:
            target = os.path.join(usr, "plugins", plugin.split("/")[0], os.path.basename(file))
            place(file, target, "../../lib")
            sources.append(file)

    done = set()
    while sources:
        for name in needed(sources.pop()):
            if name in done or SYSTEM.fullmatch(name):
                continue
            done.add(name)
            places = [os.path.join(libraries, name), os.path.join(libraries, "pulseaudio", name)]
            source = next(filter(os.path.exists, places), None)
            if source is None:
                sys.exit("{} is not in the environment".format(name))
            place(os.path.realpath(source), os.path.join(usr, "lib", name), "")
            sources.append(source)

    desktop = os.path.join(ROOT, "dist", "fusion3ds.desktop")
    icon = os.path.join(ROOT, "dist", "azahar.png")
    for target in (ID + ".desktop", "usr/share/applications/" + ID + ".desktop"):
        WINDOWS.copy(desktop, os.path.join(app, target))
    for target in (ID + ".png", ".DirIcon", "usr/share/icons/hicolor/512x512/apps/" + ID + ".png"):
        WINDOWS.copy(icon, os.path.join(app, target))
    WINDOWS.copy(os.path.join(ROOT, "dist", ID + ".xml"),
                 os.path.join(usr, "share", "mime", "packages", ID + ".xml"))
    licences = os.path.join(usr, "share", "doc", "fusion3ds", "licences")
    WINDOWS.copy_licences(licences)
    WINDOWS.copy(os.path.join(ROOT, "misc", "licenses", "appimage-runtime.txt"),
                 os.path.join(licences, "appimage-runtime.txt"))
    # GCC's own libraries: the GPL, which is there already, with this exception
    WINDOWS.copy(os.path.join(options.environment, "share", "licenses", "libstdc++",
                              "RUNTIME.LIBRARY.EXCEPTION"),
                 os.path.join(licences, "libraries", "gcc", "RUNTIME.LIBRARY.EXCEPTION"))
    origins = []
    for file in sorted(os.listdir(os.path.join(options.environment, "conda-meta"))):
        if not file.endswith(".json"):
            continue
        with open(os.path.join(options.environment, "conda-meta", file), encoding="utf-8") as meta:
            text = meta.read()
        # only of the packages whose libraries are in the download
        if "-devel_" in file or not any("/{}\"".format(name) in text for name in done):
            continue
        origins.append(re.search(r'"url": *"([^"]*)"', text).group(1))
        folder = re.search(r'"extracted_package_dir": *"([^"]*)"', text).group(1)
        folder = os.path.join(folder, "info", "licenses")
        if os.path.isdir(folder):
            shutil.copytree(folder, os.path.join(licences, "libraries", file[:-len(".json")]))
        elif not file.startswith(("libgcc-", "libstdcxx-")):
            sys.exit("no licence file: " + file)
    with open(os.path.join(licences, "libraries", "origins.txt"), "w", encoding="utf-8") as file:
        file.write("The libraries in usr/lib are builds from conda-forge, stripped. Each package below "
                   "names its source\nand how it was built in info/recipe.\n\n"
                   + "\n".join(origins) + "\n")
    start = os.path.join(app, "AppRun")
    with open(start, "w", encoding="utf-8") as file:
        file.write(START)
    os.chmod(start, 0o755)

    for folder, _, names in os.walk(app):
        for name in names:
            if WINDOWS.FOREIGN.search(name):
                sys.exit("{} does not belong in the download".format(os.path.join(folder, name)))

    image = os.path.join(options.out, "Fusion3DS-{}-linux-x64.AppImage".format(options.version))
    packed = image + ".squashfs"
    subprocess.run(["mksquashfs", app, packed, "-root-owned", "-noappend", "-comp", "zstd",
                    "-Xcompression-level", "19", "-b", "1M", "-quiet", "-no-progress"], check=True)
    with open(image, "wb") as file:
        for part in (options.runtime, packed):
            with open(part, "rb") as source:
                shutil.copyfileobj(source, file)
    os.remove(packed)
    os.chmod(image, os.stat(image).st_mode | stat.S_IXUSR | stat.S_IXGRP | stat.S_IXOTH)
    print("{}: {:.1f} MB".format(image, os.path.getsize(image) / 1e6))


if __name__ == "__main__":
    main()
