#!/usr/bin/env python3
# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.

"""Packs what clang reads on the phone when it compiles a recompiled game.

pick_compiler_android.py <LLVM build> <NDK's toolchain folder> <triple> <API level> <zip>

The recompiler's C includes math.h, stdint.h, string.h and the headers of the processor's vectors.
Their own includes are followed, so nothing is packed that is not read.
"""

import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path

INCLUDES = {
    "aarch64": ["math.h", "stdint.h", "stddef.h", "string.h", "stdio.h", "arm_neon.h"],
    "x86_64": ["math.h", "stdint.h", "stddef.h", "string.h", "stdio.h", "emmintrin.h"],
}


def main():
    build, tools, triple, api, target = sys.argv[1:]
    build, tools = Path(build), Path(tools)
    sysroot = tools / "sysroot"
    resources = next((build / "lib/clang").iterdir())
    files = {}

    # The NDK's clang reads the same headers of the system, and the vectors' headers come from the
    # LLVM that is on the phone.
    with tempfile.TemporaryDirectory() as folder:
        source = Path(folder) / "all.c"
        source.write_text("".join(f"#include <{name}>\n" for name in INCLUDES[triple.split("-")[0]]))
        run = subprocess.run(
            [tools / "bin/clang", f"--target={triple}{api}", f"--sysroot={sysroot}",
             "-nostdlibinc", "-nobuiltininc", "-isystem", resources / "include",
             "-isystem", sysroot / "usr/include" / triple, "-isystem", sysroot / "usr/include",
             "-M", "-fsyntax-only", "-Wno-everything", source],
            capture_output=True, text=True)
    names = [Path(name) for name in run.stdout.replace("\\\n", " ").split()[1:]]
    if run.returncode != 0 and not names:
        sys.exit(run.stderr)
    for name in names:
        if name.is_relative_to(resources / "include"):
            files["resources/include/" + str(name.relative_to(resources / "include"))] = name
        elif name.is_relative_to(sysroot):
            files["sysroot/" + str(name.relative_to(sysroot))] = name

    libraries = sysroot / "usr/lib" / triple / api
    for name in ("libc.so", "libm.so"):
        files[f"sysroot/usr/lib/{triple}/{api}/{name}"] = libraries / name
    arch = triple.split("-")[0]
    builtins = next(tools.glob(f"lib/clang/*/lib/linux/libclang_rt.builtins-{arch}-android.a"))
    files["libbuiltins.a"] = builtins
    files["NOTICE"] = sysroot / "NOTICE"

    # <CFGDIR> is where this file is
    config = "\n".join([
        f"--target={triple}{api}",
        "--sysroot=<CFGDIR>/sysroot",
        "-resource-dir=<CFGDIR>/resources",
        "--ld-path=<CFGDIR>/bin/ld.lld",
        # what is only for linking is not missed when compiling
        "-Wno-unused-command-line-argument",
        "-nostdlib",
        "-Wl,-z,max-page-size=16384",
        # Android looks for functions only in the libraries that are named
        "-Wl,-lm,-lc,<CFGDIR>/libbuiltins.a",
        "",
    ])

    Path(target).parent.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(target, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as pack:
        def add(name, data):
            info = zipfile.ZipInfo(name, (2020, 1, 1, 0, 0, 0))
            info.compress_type = zipfile.ZIP_DEFLATED
            pack.writestr(info, data)

        add("clang.cfg", config)
        for name in sorted(files):
            add(name, files[name].read_bytes())
    print(f"{target}: {len(files) + 1} files, {Path(target).stat().st_size / 1e6:.1f} MB")


if __name__ == "__main__":
    main()
