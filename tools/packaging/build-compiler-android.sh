#!/bin/bash
# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.

# Builds what the Android app needs to recompile a game on the phone itself: the recompiler, and
# clang and lld in one program. Android runs programs only from the folder with an app's libraries,
# so they get the names of libraries. What clang reads goes into the app's assets.
#
#   build-compiler-android.sh <LLVM source> <NDK> <work folder> [arm64-v8a|x86_64]...
#
# Needs cmake, ninja, python3, a C++ compiler for this computer, and cargo with the targets
# aarch64-linux-android and x86_64-linux-android.
set -euo pipefail

llvm=$(realpath "$1")
ndk=$(realpath "$2")
mkdir -p "$3"
work=$(realpath "$3")
shift 3
abis=("$@")
[ ${#abis[@]} -gt 0 ] || abis=(arm64-v8a x86_64)

here=$(dirname "$(realpath "$0")")
root=$(realpath "$here/../..")
app=$root/src/android/app/src/main
tools=$ndk/toolchains/llvm/prebuilt/linux-x86_64
api=29

# LLVM writes parts of itself with programs that have to run on this computer
if [ ! -x "$work/native/bin/clang-tblgen" ]; then
    cmake -S "$llvm/llvm" -B "$work/native" -G Ninja -DCMAKE_BUILD_TYPE=Release \
        -DLLVM_ENABLE_PROJECTS=clang -DLLVM_TARGETS_TO_BUILD="AArch64;X86" \
        -DLLVM_INCLUDE_TESTS=OFF -DLLVM_ENABLE_ZLIB=OFF -DLLVM_ENABLE_ZSTD=OFF \
        -DLLVM_ENABLE_LIBXML2=OFF
    ninja -C "$work/native" llvm-tblgen llvm-min-tblgen clang-tblgen
fi

for abi in "${abis[@]}"; do
    case $abi in
    arm64-v8a) triple=aarch64-linux-android target=AArch64 ;;
    x86_64) triple=x86_64-linux-android target=X86 ;;
    *) echo "unknown kind of processor: $abi" >&2 && exit 1 ;;
    esac
    build=$work/$abi
    cmake -S "$llvm/llvm" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=MinSizeRel \
        -DCMAKE_TOOLCHAIN_FILE="$ndk/build/cmake/android.toolchain.cmake" \
        -DANDROID_ABI="$abi" -DANDROID_PLATFORM=android-$api -DANDROID_STL=c++_static \
        -DCMAKE_EXE_LINKER_FLAGS="-static -Wl,-z,max-page-size=16384 -Wl,--gc-sections -Wl,--icf=all" \
        -DCMAKE_CXX_FLAGS="-ffunction-sections -fdata-sections" \
        -DLLVM_NATIVE_TOOL_DIR="$work/native/bin" \
        -DLLVM_ENABLE_PROJECTS="clang;lld" -DLLVM_TARGETS_TO_BUILD=$target \
        -DLLVM_HOST_TRIPLE=$triple$api -DLLVM_DEFAULT_TARGET_TRIPLE=$triple$api \
        -DLLVM_TOOL_LLVM_DRIVER_BUILD=ON -DLLVM_ENABLE_PIC=OFF -DLLVM_ENABLE_PLUGINS=OFF \
        -DLLVM_ENABLE_ZLIB=OFF -DLLVM_ENABLE_ZSTD=OFF -DLLVM_ENABLE_LIBXML2=OFF \
        -DLLVM_ENABLE_LIBEDIT=OFF -DLLVM_ENABLE_TERMINFO=OFF \
        -DLLVM_INCLUDE_TESTS=OFF -DLLVM_INCLUDE_BENCHMARKS=OFF -DLLVM_INCLUDE_EXAMPLES=OFF \
        -DLLVM_INCLUDE_DOCS=OFF -DLLVM_BUILD_UTILS=OFF \
        -DCLANG_ENABLE_STATIC_ANALYZER=OFF -DCLANG_ENABLE_OBJC_REWRITER=OFF \
        -DCLANG_PLUGIN_SUPPORT=OFF -DCLANG_BUILD_TOOLS=ON \
        -DLLVM_DISTRIBUTION_COMPONENTS="clang;lld"
    ninja -C "$build" llvm-driver clang-resource-headers

    libraries=$app/jniLibs/$abi
    mkdir -p "$libraries"
    "$tools/bin/llvm-strip" "$build/bin/llvm" -o "$libraries/libclang.so"

    linker=$(tr a-z- A-Z_ <<<"$triple")
    (cd "$root/tools/recompiler" &&
        env "CARGO_TARGET_${linker}_LINKER=$tools/bin/$triple$api-clang" \
            "CARGO_TARGET_${linker}_RUSTFLAGS=-Clink-arg=-Wl,-z,max-page-size=16384" \
            cargo build --release --bin 3dsrecomp --target $triple --target-dir "$work/cargo")
    "$tools/bin/llvm-strip" "$work/cargo/$triple/release/3dsrecomp" -o "$libraries/lib3dsrecomp.so"

    python3 "$here/pick_compiler_android.py" "$build" "$tools" $triple $api \
        "$app/assets/compiler-$abi.zip"
done
