#!/bin/bash
# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.

# pick-compiler.sh <llvm-mingw folder> <new folder>
# Copies the part of llvm-mingw (https://github.com/mstorsjo/llvm-mingw, x86_64, ucrt) that
# recompiling a game needs. Put it beside the Windows application as recompiler/compiler, and
# nobody has to install a compiler. Works with release 20261215, which has clang 23.
set -e
from="$1"
to="$2"
if [ -e "$to" ]; then
    echo "$to is there already"
    exit 1
fi
clang=lib/clang/23
target=x86_64-w64-mingw32
mkdir -p "$to"/{bin,include,$clang/include,$clang/lib/windows,$target/lib,$target/share/mingw32}
cp "$from"/bin/{ld.lld.exe,libLLVM-23.dll,libclang-cpp.dll,libc++.dll,libunwind.dll} "$to/bin/"
cp "$from"/bin/{x86_64-w64-windows-gnu.cfg,mingw32-common.cfg} "$to/bin/"
# The package's own clang.exe only starts this one.
cp "$from/bin/clang-23.exe" "$to/bin/clang.exe"
cp "$from"/include/{_mingw.h,_mingw_mac.h,corecrt.h,corecrt_memory.h,corecrt_wstring.h} \
    "$from"/include/{math.h,stddef.h,stdint.h,string.h,vadefs.h} "$to/include/"
cp "$from/$clang"/include/{__stddef_*.h,stddef.h,stdint.h,vadefs.h} "$to/$clang/include/"
cp "$from/$clang/lib/windows/libclang_rt.builtins-x86_64.a" "$to/$clang/lib/windows/"
cp "$from/$target"/lib/{dllcrt2.o,crtbegin.o,crtend.o} \
    "$from/$target"/lib/lib{mingw32,unwind,moldname,mingwex,msvcrt,advapi32,shell32,user32,kernel32}.a \
    "$to/$target/lib/"
cp "$from/LICENSE.TXT" "$to/"
cp "$from/$target"/share/mingw32/{COPYING,COPYING.MinGW-w64.txt,COPYING.MinGW-w64-runtime.txt} \
    "$to/$target/share/mingw32/"
