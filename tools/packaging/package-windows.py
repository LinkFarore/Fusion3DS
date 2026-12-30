#!/usr/bin/env python3
# Copyright Fusion3DS contributors
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.
"""Makes the Windows download from a finished build.

    python tools/packaging/package-windows.py --build <build folder> --compiler <folder made by
        pick-compiler.sh> --runtime <Microsoft.VC143.CRT folder of Visual Studio> --version <version>
        --before <the .zip of the last release> --out <new folder>

Only what is listed here is copied, so that nothing from a test ends up in the download. Writes
<out>/Fusion3DS-<version>-windows-x64/, the same as a .zip, and its SHA-256 checksum.
"""

import argparse
import hashlib
import os
import re
import shutil
import subprocess
import sys
import zipfile

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
APP_FILES = ["fusion3ds.exe", "qt.conf"] + [
    "Qt6{}.dll".format(m)
    for m in ("Concurrent", "Core", "Gui", "Multimedia", "Network", "Svg", "Widgets")]
APP_PLUGINS = [
    "iconengines/qsvgicon.dll", "imageformats/qgif.dll", "imageformats/qico.dll",
    "imageformats/qjpeg.dll", "imageformats/qsvg.dll", "multimedia/windowsmediaplugin.dll",
    "networkinformation/qnetworklistmanager.dll", "platforms/qwindows.dll",
    "styles/qmodernwindowsstyle.dll", "tls/qcertonlybackend.dll", "tls/qschannelbackend.dll"]
RUNTIME_FILES = ["msvcp140.dll", "msvcp140_1.dll", "msvcp140_2.dll", "msvcp140_atomic_wait.dll",
                 "vcruntime140.dll", "vcruntime140_1.dll"]
LICENCE_NAME = re.compile(r"(licen[cs]e|copying|copyright)([-_.].*)?", re.IGNORECASE)
# libraries with their licence at the start of a source file only
LICENCE_IN_SOURCE = ["httplib/httplib.h", "json/json.hpp", "getopt/getopt.c"]
# not part of the Windows build
NOT_USED = {"biscuit", "catch", "catch2", "discord-rpc", "gamemode", "googletest",
            "libadrenotools", "libretro-common", "oaknut", ".git", ".github", "kokoro", "doc", "docs",
            "test", "tests", "sample", "samples", "example", "examples"}
MIT = """\
Permission is hereby granted, free of charge, to any person obtaining a copy of this software and
associated documentation files (the "Software"), to deal in the Software without restriction,
including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense,
and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so,
subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial
portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT
LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN
NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY,
WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE
SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
"""
FOREIGN = re.compile(r"\.(3ds|cci|cia|cxi|cfa|app|cro|cst|sav|pdb|log)$|keys\.txt$|boot9|boot11",
                     re.IGNORECASE)


def copy(source, target):
    os.makedirs(os.path.dirname(target), exist_ok=True)
    shutil.copyfile(source, target)


def first_comment(path):
    """The comment that a source file begins with."""
    lines = []
    in_block = False
    with open(path, encoding="utf-8", errors="replace") as file:
        for line in file:
            text = line.strip()
            in_block = in_block or text.startswith("/*")
            if text and not in_block and not text.startswith("//"):
                break
            lines.append(line)
            in_block = in_block and "*/" not in text
    return "".join(lines)


def copy_licences(target):
    copy(os.path.join(ROOT, "LICENSE.txt"), os.path.join(target, "..", "LICENSE.txt"))
    copy(os.path.join(ROOT, "docs", "third-party.md"), os.path.join(target, "third-party.md"))
    copy(os.path.join(ROOT, "tools", "recompiler", "LICENSE"),
         os.path.join(target, "3dsrecomp", "LICENSE"))
    copy(os.path.join(ROOT, "tools", "recompiler", "licenses", "ruzstd.txt"),
         os.path.join(target, "3dsrecomp", "ruzstd.txt"))
    copy(os.path.join(ROOT, "dist", "launcher_themes", "fonts", "OFL.txt"),
         os.path.join(target, "nunito", "OFL.txt"))
    for name in ("gplv2.txt", "lgplv3.txt"):
        copy(os.path.join(ROOT, "misc", "licenses", name), os.path.join(target, name))
    externals = os.path.join(ROOT, "externals")
    for library in sorted(os.listdir(externals)):
        folder = os.path.join(externals, library)
        if library in NOT_USED or not os.path.isdir(folder):
            continue
        for base, folders, names in os.walk(folder):
            folders[:] = [f for f in folders if f.lower() not in NOT_USED]
            for name in names:
                path = os.path.join(base, name)
                if LICENCE_NAME.fullmatch(name):
                    copy(path, os.path.join(target, library, os.path.relpath(path, folder)))
    for source in LICENCE_IN_SOURCE:
        folder, name = source.split("/")
        os.makedirs(os.path.join(target, folder), exist_ok=True)
        with open(os.path.join(target, folder, name + ".txt"), "w", encoding="utf-8") as file:
            file.write(first_comment(os.path.join(externals, folder, name)))
            if folder in ("httplib", "json"):
                file.write("\n" + MIT)


def check_news(version):
    """Stops if the program would tell nothing about this release, or something that is not in it."""
    check = os.path.join(ROOT, "tools", "checks", "whats_new.py")
    if subprocess.run([sys.executable, check, "--release", version]).returncode != 0:
        sys.exit("The texts about what is new are not ready for {}.".format(version))


def check_names(names, before):
    """Stops if a file has the name of a folder of the last release, or a folder that of a file. Its
    updater would go back each time."""
    def split(files):
        files = {file.replace(os.sep, "/").lower() for file in files}
        return files, {file[:i] for file in files for i, letter in enumerate(file) if letter == "/"}
    with zipfile.ZipFile(before) as last:
        old, old_folders = split(name.split("/", 1)[1] for name in last.namelist()
                                 if not name.endswith("/"))
    new, new_folders = split(names)
    clash = sorted((new & old_folders) | (old & new_folders))
    if clash:
        sys.exit("The last release could not update to this, because of {}".format(clash))


def main():
    parser = argparse.ArgumentParser()
    for name in ("build", "compiler", "runtime", "version", "out"):
        parser.add_argument("--" + name, required=True)
    parser.add_argument("--before", help="the .zip of the last release")
    options = parser.parse_args()

    name = "Fusion3DS-{}-windows-x64".format(options.version)
    target = os.path.join(options.out, name)
    if os.path.exists(options.out):
        sys.exit("{} is there already".format(options.out))
    built = os.path.join(options.build, "bin", "Release")

    with open(os.path.join(built, "fusion3ds.exe"), "rb") as file:
        if options.version.encode() not in file.read():
            sys.exit("The build does not have the version {}. Set FUSION3DS_VERSION."
                     .format(options.version))
    check_news(options.version)

    for file in APP_FILES:
        copy(os.path.join(built, file), os.path.join(target, file))
    for file in APP_PLUGINS:
        copy(os.path.join(built, "plugins", file), os.path.join(target, "plugins", file))
    copy(os.path.join(built, "recompiler", "3dsrecomp.exe"),
         os.path.join(target, "recompiler", "3dsrecomp.exe"))
    shutil.copytree(options.compiler, os.path.join(target, "recompiler", "compiler"))
    for file in RUNTIME_FILES:
        copy(os.path.join(options.runtime, file), os.path.join(target, file))
    copy(os.path.join(options.runtime, "vcruntime140.dll"),
         os.path.join(target, "recompiler", "vcruntime140.dll"))
    copy(os.path.join(ROOT, "dist", "README-windows.txt"), os.path.join(target, "README.txt"))
    copy_licences(os.path.join(target, "licences"))

    files = sorted(os.path.join(folder, file)
                   for folder, _, names in os.walk(target) for file in names)
    foreign = [file for file in files if FOREIGN.search(os.path.basename(file))]
    if foreign:
        sys.exit("These do not belong in the download: {}".format(foreign))

    if options.before:
        check_names([os.path.relpath(file, target) for file in files], options.before)

    archive = os.path.join(options.out, name + ".zip")
    with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as file:
        for path in files:
            file.write(path, os.path.relpath(path, options.out))
    with open(archive, "rb") as file:
        checksum = hashlib.sha256(file.read()).hexdigest()
    with open(archive + ".sha256", "w", encoding="ascii", newline="\n") as file:
        file.write("{} *{}\n".format(checksum, os.path.basename(archive)))
    print("{}: {} files, {:.1f} MB, SHA-256 {}".format(
        archive, len(files), os.path.getsize(archive) / 1e6, checksum))


if __name__ == "__main__":
    main()
