# Code from other projects

| Project | Where | Taken at | Licence |
| --- | --- | --- | --- |
| [Azahar](https://github.com/azahar-emu/azahar), from Citra | Everything not listed elsewhere | `2127.1.1` | GPLv2 or later, see `LICENSE.txt` and the file headers |
| [3dsrecomp](https://github.com/fearkov/3dsrecomp) | `tools/recompiler` and the interface in `src/fusion/cpu/recomp_abi.h` | `d143f2c` | MIT, see `tools/recompiler/LICENSE` |
| [ruzstd](https://github.com/KillingSpark/zstd-rs) | Not in our source, `tools/recompiler/Cargo.toml` fetches it. Part of every recompiler: it reads compressed games | `0.9.1` | MIT, see `tools/recompiler/licenses/ruzstd.txt` |
| [Azahar RF](https://github.com/rfandango/azahar-rf) | The idea and a part of the code for columns in `src/video_core/rasterizer_cache/rasterizer_cache.h` (`FindWholePicture`, `LoadGaps`, `InvalidateRows`) | `097eb75` | GPLv3 or later |
| [Nunito](https://github.com/googlefonts/nunito), a font | `dist/launcher_themes/fonts`: three weights made from the variable font | `google/fonts`, 2026-12 | SIL Open Font License 1.1, see `OFL.txt` there |
| [Handheld Color Space Project](https://github.com/Brankale/Handheld-Color-Space-Project) | No code. `tools/look-colors/from_readings.py` worked out the colors of two screens in `src/fusion/gfx/screen_look.cpp` from readings that are there, by pica200, December 21, 2024 | `4099caa` | None is named there. The readings themselves are not in this repository |
| [libctru](https://github.com/devkitPro/libctru), [citro3d](https://github.com/devkitPro/citro3d), [newlib](https://sourceware.org/newlib/) as devkitPro builds it, the start code of devkitARM ([devkitarm-crtls](https://github.com/devkitPro/devkitarm-crtls)) and GCC's libgcc | No code. Parts of them are in `tools/lantern-isle/lantern-isle.3dsx`, the finished program of our own test scene, which no download has | libctru 2.7.0, citro3d 1.7.1, newlib 4.6.0, devkitarm-crtls 1.2.6, devkitARM r68-1 | zlib (libctru, citro3d), BSD and similar (newlib), MPL 2.0 (devkitarm-crtls), see `tools/lantern-isle/licenses`; GPLv3 with the runtime library exception (libgcc) |
| [meshoptimizer](https://github.com/zeux/meshoptimizer) | Only its simplifier, in `tools/mii/small/meshoptimizer`. It makes the models of `own_parts.zst` small and is not part of the program | `v0.23` | MIT, see `LICENSE.md` there |
| Libraries Azahar uses | `externals` | See `.gitmodules` | Each folder has its own |

The parts of our own Miis (`src/fusion/mii/own_parts.zst`) were drawn for Fusion3DS by the programs in
`tools/mii/art`, from descriptions in words. Nothing in them was traced, measured or taken from
another product.

The pictures and sounds of the launcher's own themes were made for Fusion3DS by the programs in
`tools/launcher-art` and `src/fusion/launcher/synth.cpp`. Nothing in them comes from another product.
The pictures in `dist/choice` show our own scene, `tools/lantern-isle`, as Fusion3DS draws it.

Not in this repository, but part of the Windows download:

| Project | Where | Taken at | Licence |
| --- | --- | --- | --- |
| [llvm-mingw](https://github.com/mstorsjo/llvm-mingw): LLVM, clang and lld | `recompiler/compiler`, picked by `tools/packaging/pick-compiler.sh` | `20261215` | Apache 2.0 with LLVM exceptions, see `LICENSE.TXT` there |
| mingw-w64 headers and libraries, from llvm-mingw | The same | The same | See the `COPYING` files in `x86_64-w64-mingw32/share/mingw32` there |
| [Qt](https://www.qt.io) | `Qt6*.dll` and `plugins` | `6.10.3` | LGPLv3, see `misc/licenses/lgplv3.txt` |
| Microsoft Visual C++ runtime | `msvcp140*.dll`, `vcruntime140*.dll` | Visual Studio 2022 | Microsoft's redistributable files |

And of the Linux download:

| Project | Where | Taken at | Licence |
| --- | --- | --- | --- |
| [LLVM](https://github.com/llvm/llvm-project): clang and lld, from [conda-forge](https://conda-forge.org) | `usr/bin/recompiler/compiler`, picked by `tools/packaging/pick-compiler-linux.sh` | `23` | Apache 2.0 with LLVM exceptions, see `licences` there |
| Headers of the GNU C Library and Linux, from conda-forge | The same | C library `2.28` | LGPL 2.1 or later, and GPL 2 with the system call note, see `licences` there |
| [Qt](https://www.qt.io), GCC's libraries and others, from conda-forge | `usr/lib` and `usr/plugins` | See `licences/libraries/origins.txt` there | Each has its own in `licences/libraries` |
| [AppImage runtime](https://github.com/AppImage/type2-runtime) | The start of the file | `fedfad5` | MIT, see `misc/licenses/appimage-runtime.txt`; it holds libfuse (LGPL 2.1), squashfuse (BSD) and zstd (BSD) |

And of the Mac app:

| Project | Where | Taken at | Licence |
| --- | --- | --- | --- |
| [LLVM](https://github.com/llvm/llvm-project): clang and lld with the libraries they use, from [conda-forge](https://conda-forge.org) | `Contents/Resources/recompiler/compiler`, picked by `tools/packaging/pick-compiler-mac.sh` | `23` | Apache 2.0 with LLVM exceptions and others, see `licences` there |
| [Qt](https://www.qt.io) | `Contents/Frameworks` and `Contents/PlugIns` | `CMakeLists.txt` | LGPL 3 |
| [MoltenVK](https://github.com/KhronosGroup/MoltenVK) | `Contents/Frameworks` | `CMakeModules/DownloadExternals.cmake` | Apache 2.0 |

And of the Android app:

| Project | Where | Taken at | Licence |
| --- | --- | --- | --- |
| [LLVM](https://github.com/llvm/llvm-project): clang and lld, built from source by `tools/packaging/build-compiler-android.sh` | `lib/<abi>/libclang.so` and `assets/compiler-<abi>.zip` | `23.1.7` | Apache 2.0 with LLVM exceptions, shown in the app |
| [Android NDK](https://developer.android.com/ndk): headers and import libraries of the C library, picked by `tools/packaging/pick_compiler_android.py` | `assets/compiler-<abi>.zip` | `27.3.13750724` | BSD and others, see `NOTICE` in that file |
