#!/bin/bash
# Copyright Fusion3DS contributors
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.

# Picks what the recompiler needs to compile and link a game out of a conda environment, for the
# folder recompiler/compiler of the Linux version. It needs nothing from the player's system but a C
# library of version 2.28 or newer. The environment is made with
#
#   micromamba create -p <environment> -c conda-forge clang=23 lld=23 sysroot_linux-64=2.28
#
#   tools/packaging/pick-compiler-linux.sh <environment> <target folder>

set -euo pipefail

from=$(realpath "$1")
to=$2
system=$from/x86_64-conda-linux-gnu/sysroot

if [ -e "$to" ]; then
    echo "$to exists already" >&2
    exit 1
fi
mkdir -p "$to"/bin "$to"/lib "$to"/sysroot/usr/include "$to"/licences
to=$(realpath "$to")

cp -L "$from/bin/clang" "$from/bin/ld.lld" "$to/bin/"
# with the libraries they use, except for those of the C library
for file in "$from/bin/clang" "$from/bin/ld.lld"; do
    ldd "$file" | awk '{print $3}' | { grep "^$from/" || true; }
done | sort -u | while read -r library; do
    cp -L "$library" "$to/lib/"
done
strip --strip-unneeded "$to"/bin/* "$to"/lib/*.so* 2>/dev/null

resources=$(cd "$from/lib/clang" && echo *)
mkdir -p "$to/lib/clang/$resources/include"
cp "$from/lib/clang/$resources/include"/{__std*,std*,limits,float,inttypes}.h \
    "$to/lib/clang/$resources/include/"

# The generated code includes three headers. These are they, with all that they include.
printf '#include <math.h>\n#include <stdint.h>\n#include <string.h>\n' |
    "$from/bin/clang" --no-default-config --sysroot="$system" -O2 -M -x c - |
    tr ' ' '\n' | { grep "^$system/" || true; } | while read -r header; do
    header=${header#"$system"/}
    mkdir -p "$to/sysroot/$(dirname "$header")"
    cp -L "$system/$header" "$to/sysroot/$header"
done

cp "$from/lib/clang/$resources/lib/linux/libclang_rt.builtins-x86_64.a" "$to/lib/"

# Nothing is linked to the C library. Fusion3DS has loaded it before it loads a game's code.
cat > "$to/bin/clang.cfg" <<'CFG'
--target=x86_64-unknown-linux-gnu
--sysroot=<CFGDIR>/../sysroot
-fuse-ld=lld
-nostdlib
$<CFGDIR>/../lib/libclang_rt.builtins-x86_64.a
CFG

for package in "$from"/conda-meta/*.json; do
    name=$(basename "$package" .json)
    case $name in binutils* | ld_impl* | tzdata* | kernel-headers* | _openmp* | llvm-openmp*) continue ;; esac
    source=$(sed -n 's/.*"extracted_package_dir": *"\([^"]*\)".*/\1/p' "$package")
    if [ -d "$source/info/licenses" ]; then
        cp -r "$source/info/licenses" "$to/licences/$name"
    fi
done
