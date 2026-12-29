#!/bin/bash
# Copyright Fusion3DS contributors
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.

# Picks what the recompiler needs to compile and link a game out of a conda environment, for the
# folder recompiler/compiler of the Mac version. It needs neither Xcode nor any of Apple's headers.
# The environment is made for arm64 or 64, with
#
#   micromamba create -p <environment> --platform osx-<arm64 or 64> -c conda-forge clang=23 lld=23
#
#   tools/packaging/pick-compiler-mac.sh <environment> <target folder>
#
# OTOOL names a program to use instead of `otool -L`. That way this works on Linux too.

set -euo pipefail

from=$(cd "$1" && pwd)
to=$2

if [ -e "$to" ]; then
    echo "$to exists already" >&2
    exit 1
fi
mkdir -p "$to"/bin "$to"/lib "$to"/include "$to"/licences
to=$(cd "$to" && pwd)

cp -L "$from/bin/clang" "$from/bin/ld64.lld" "$to/bin/"
# with the libraries they use, except for those that every Mac has
add_libraries() {
    ${OTOOL:-otool -L} "$1" | sed -n 's|^[[:space:]]*@rpath/\([^ ]*\) .*|\1|p' | while read -r name; do
        if [ ! -e "$to/lib/$name" ]; then
            cp -L "$from/lib/$name" "$to/lib/$name"
            add_libraries "$to/lib/$name"
        fi
    done
}
add_libraries "$to/bin/clang"
add_libraries "$to/bin/ld64.lld"

resources=$(cd "$from/lib/clang" && echo *)
mkdir -p "$to/lib/clang/$resources/include"
cp "$from/lib/clang/$resources/include"/{stdint,__stddef_size_t}.h "$to/lib/clang/$resources/include/"

# The generated code includes stdint.h, which clang has, and these two. They hold what it uses.
cat > "$to/include/math.h" <<'HEADER'
#pragma once
float sqrtf(float);
double sqrt(double);
float fabsf(float);
double fabs(double);
double rint(double);
HEADER
cat > "$to/include/string.h" <<'HEADER'
#pragma once
#include <__stddef_size_t.h>
void* memcpy(void* restrict, const void* restrict, size_t);
void* memmove(void*, const void*, size_t);
void* memset(void*, int, size_t);
int memcmp(const void*, const void*, size_t);
HEADER

# Nothing is linked to the system's library. Fusion3DS has loaded it before it loads a game's code.
cat > "$to/bin/clang.cfg" <<'CFG'
-mmacosx-version-min=13.4
-nostdlibinc
-isystem <CFGDIR>/../include
-fuse-ld=lld
-nostdlib
$-Wl,-undefined,dynamic_lookup
CFG

for package in "$from"/conda-meta/*.json; do
    name=$(basename "$package" .json)
    case $name in clang* | libclang* | libllvm* | lld* | libcxx* | libzlib* | zstd* | libxml2* | libiconv* | icu*) ;; *) continue ;; esac
    source=$(sed -n 's/.*"extracted_package_dir": *"\([^"]*\)".*/\1/p' "$package")
    if [ -d "$source/info/licenses" ]; then
        cp -r "$source/info/licenses" "$to/licences/$name"
    fi
done
