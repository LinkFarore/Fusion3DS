# Code from other projects

| Project | Where | Taken at | Licence |
| --- | --- | --- | --- |
| [Azahar](https://github.com/azahar-emu/azahar), from Citra | Everything not listed elsewhere | `2127.1.1` | GPLv2 or later, see `LICENSE.txt` and the file headers |
| [3dsrecomp](https://github.com/fearkov/3dsrecomp) | `tools/recompiler` and the interface in `src/fusion/cpu/recomp_abi.h` | `d143f2c` | MIT, see `tools/recompiler/LICENSE` |
| [Nunito](https://github.com/googlefonts/nunito), a font | `dist/launcher_themes/fonts`: three weights made from the variable font | `google/fonts`, 2026-12 | SIL Open Font License 1.1, see `OFL.txt` there |
| Libraries Azahar uses | `externals` | See `.gitmodules` | Each folder has its own |

The pictures and sounds of the launcher's own themes were made for Fusion3DS by the programs in
`tools/launcher-art` and `src/fusion/launcher/synth.cpp`. Nothing in them comes from another product.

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
