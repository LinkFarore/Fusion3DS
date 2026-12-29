#!/bin/bash
# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.

# Builds the recompiler for the Android app. Do this before each build of the app when anything in
# tools/recompiler has changed: Gradle only packs what is in jniLibs. To see whether an app has the
# right one: tools/checks/packed_recompiler.py app.apk
#
#   build-recompiler-android.sh <NDK> <work folder> [arm64-v8a|x86_64]...
#
# Needs cargo with the targets aarch64-linux-android and x86_64-linux-android.
set -euo pipefail

ndk=$(realpath "$1")
mkdir -p "$2"
work=$(realpath "$2")
shift 2
abis=("$@")
[ ${#abis[@]} -gt 0 ] || abis=(arm64-v8a x86_64)

root=$(realpath "$(dirname "$(realpath "$0")")/../..")
tools=$ndk/toolchains/llvm/prebuilt/linux-x86_64
api=29

for abi in "${abis[@]}"; do
    case $abi in
    arm64-v8a) triple=aarch64-linux-android ;;
    x86_64) triple=x86_64-linux-android ;;
    *) echo "unknown kind of processor: $abi" >&2 && exit 1 ;;
    esac
    libraries=$root/src/android/app/src/main/jniLibs/$abi
    mkdir -p "$libraries"
    linker=$(tr a-z- A-Z_ <<<"$triple")
    (cd "$root/tools/recompiler" &&
        env "CARGO_TARGET_${linker}_LINKER=$tools/bin/$triple$api-clang" \
            "CARGO_TARGET_${linker}_RUSTFLAGS=-Clink-arg=-Wl,-z,max-page-size=16384" \
            cargo build --release --bin 3dsrecomp --target $triple --target-dir "$work/cargo")
    "$tools/bin/llvm-strip" "$work/cargo/$triple/release/3dsrecomp" -o "$libraries/lib3dsrecomp.so"
done
