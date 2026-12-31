![Fusion3DS: your 3DS games, rebuilt for PC](docs/images/banner.jpg)

# Fusion3DS

[![Latest release](https://img.shields.io/github/v/release/LinkFarore/Fusion3DS?label=release&color=ff4350&labelColor=2b3350)](https://github.com/LinkFarore/Fusion3DS/releases/latest)
[![Downloads](https://img.shields.io/github/downloads/LinkFarore/Fusion3DS/total?label=downloads&color=2bbcf7&labelColor=2b3350)](https://github.com/LinkFarore/Fusion3DS/releases)
[![Platform: Windows, Linux, Mac and Android](https://img.shields.io/badge/platform-Windows%20%7C%20Linux%20%7C%20Mac%20%7C%20Android-2bbcf7?labelColor=2b3350)](https://github.com/LinkFarore/Fusion3DS/releases/latest)
[![License: GPLv3 or later](https://img.shields.io/badge/license-GPLv3%2B-2bbcf7?labelColor=2b3350)](LICENSE.txt)
[![Website: fusion3ds.app](https://img.shields.io/badge/website-fusion3ds.app-2bbcf7?labelColor=2b3350)](https://fusion3ds.app/)

Fusion3DS is a Nintendo 3DS emulator that recompiles games ahead of time. It turns the code of a game
you dumped into a native library for your computer, runs that wherever it can, and leaves the rest to
an interpreter. A game does not need a recompilation project of its own.

It is based on [Azahar](https://github.com/azahar-emu/azahar) and carries on its work on the rest of
the console. It is a separate project: please do not report its problems to Azahar.

Its website is [fusion3ds.app](https://fusion3ds.app/).

**This is early development.** Test versions for Windows, Linux, Mac and Android are on the
[Releases](https://github.com/LinkFarore/Fusion3DS/releases) page. Expect problems, and keep copies of
saves you care about. The Mac and Android versions are new and have been tried on very few devices, so
[reports](https://github.com/LinkFarore/Fusion3DS/issues/new/choose) about them help most.

![Six games running in Fusion3DS: Mario Kart 7, Super Smash Bros., Kingdom Hearts 3D, Kid Icarus: Uprising, Luigi’s Mansion: Dark Moon and Yoshi’s New Island](docs/images/games.jpg)

*Recorded in Fusion3DS with all picture effects on.*

## Which download

| System | File | Needs |
| --- | --- | --- |
| Windows | `windows-x64.zip` | Windows 10 or 11 |
| Linux | `linux-x64.AppImage` | a system from 2020 or later |
| Mac with an Intel processor | `mac-intel.zip` | macOS 13.4 or later |
| Mac with an Apple chip (M1 and later) | `mac-apple-silicon.zip` | macOS 13.4 or later |
| Android | `android.apk` | Android 10 or later, a 64-bit processor and Vulkan |

**Mac:** the app is not signed by an Apple developer. After the first try to open it, allow it in System
Settings > Privacy & Security with *Open Anyway*.

**Android:** open the APK on the phone and allow your browser or file manager to install apps. If you had
a test version from before 0.1.0-beta3, remove it first. Your saves stay in the folder you chose.

## Updates

From 0.3.0 on, Fusion3DS looks for a new version when it starts and offers it. *Update now* downloads it
from the Releases page, checks it and puts it in place. On a computer, the new version then starts by
itself. On Android, you allow Fusion3DS to install it the first time, Android asks before each update, and
you open Fusion3DS again afterwards. Help > Check for updates... looks at any time, and so does Options >
Check for Updates on Android.

Your saves, settings and recompiled games stay. Save states only load in the version that made them, so save
inside your games before you update.

## Reporting a problem

[Open a report](https://github.com/LinkFarore/Fusion3DS/issues/new/choose) and fill in the form. Please
attach the log: Help > Open Log Folder on a computer, or Options > Save Log on Android.
Please do not attach games, keys or system files.

## What works

See [docs/status.md](docs/status.md) for what has been tested and how.

## Games

Fusion3DS comes with no games, keys, system files or recompiled code. You need a decrypted dump of a
game you own. A recompiled library is made from your dump on your computer, and holds the game's
code, so do not share it.

## The home screen

![The home screen in several themes, a game’s page and a folder](docs/images/home-screen.jpg)

Your games are tiles on a grid that you can make larger or smaller. A click opens a game's page, with
*Launch* on it. Mouse, keyboard and controller all work.

Hold a tile for a moment to pick it up and move it. Drop a game on another one and both go into a
folder, which you can name. Right-click a tile for the same and more.

There are ten plain colors and six styles to choose from: Frutiger Aero, Vaporwave, Wood, Stone,
Cybercore and Metalheart. You can also add Nintendo 3DS themes, homebrew or dumped from your own
console: Fusion3DS takes the background, tile frames, colors, sounds and music from them. No such
themes come with it. *View > Home Screen* switches to a plain list.

![The sixteen themes that come with Fusion3DS](docs/images/themes.jpg)

## Playing on recompiled code

With a new game, Fusion3DS asks whether to recompile new games while you play them. The game then starts
right away on Azahar's JIT and changes over to its own code as soon as that is ready, without a stop.
Or click a game and choose *Recompile* before you play. It is done once per game and usually takes 3 to 25
minutes. Compressed games (.zcci, .zcxi) work too.

On Windows, a recompiled game can also become a program of its own: right-click it and choose
Recompiled Code > Export This Game. The folder has the whole game in it, so keep it to yourself.

## One screen

The touch screen can lie on top of the big picture (View > Screen Layout > Overlay). Drag it anywhere and
pull its corners.

![A race with the map of the touch screen in the corner](docs/images/overlay.jpg)

- **Hold C** to see the whole touch screen large, and let go when you are done.
- **View > Screen Workshop** cuts pieces out of the touch screen, such as a map or a button, and puts them
  on the big picture. You can still click them.
- Mario Kart 7, Xenoblade Chronicles 3D and A Link Between Worlds come with a layout for one screen.
- A **game profile** is a small file with the screens, look and settings of a game, to share with others.

## Pictures

Emulation > Configure > Graphics > Enhancements has effects that work in many 3D games. All are experimental
and off at first. **Enhanced** turns on all but Widescreen with one click, together with a higher resolution, and
**Original** turns them off again.

- **Smooth Motion** draws pictures between the game's own, so that 30 a second look like 60.
- **Widescreen** shows more of the scene at the sides, in 16:9 or 21:9.
- **Ambient Occlusion**, **Rim Light** and **Sun Shadows** add shade in corners, light on edges and
  shadows on the ground. While a game runs, View > Sun shadows... has sliders for where the sun stands
  and how dark the shadows are.
- **Smooth Models** makes models that are near look round instead of angular.

![Left the game’s 30 pictures a second, right 60 with Smooth Motion](docs/images/smooth-motion.webp)

![The same moment in the original shape, in 16:9 and in 21:9](docs/images/widescreen.jpg)

*White lines: the original picture. Blue lines: 16:9. The whole picture: 21:9.*

<img src="docs/images/sun-shadows.jpg" alt="Sun Shadows off and on" width="49%"> <img src="docs/images/ambient-occlusion.jpg" alt="Ambient Occlusion off and on" width="49%">
<img src="docs/images/rim-light.jpg" alt="Rim Light off and on" width="49%"> <img src="docs/images/smooth-models.jpg" alt="Smooth Models off and on" width="49%">

*The effects are shown at their strongest setting.*

**Lighter Effects** makes Ambient Occlusion, Rim Light and Sun Shadows cheaper for laptops and phones.

## Building

You need Git, CMake, Ninja, Clang and Rust. On Windows also Visual Studio's C++ tools, with
`clang-cl` as the compiler.

```
git submodule update --init --recursive
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++
cmake --build build
```

The build puts the recompiler in the `recompiler` folder next to the application. It needs a C
compiler to work with: Clang or GCC, installed or in `recompiler/compiler`.

`-DENABLE_FUSION_HEADLESS=ON` also builds `fusion_headless`, which plays a game without a window and
writes down what it drew and how long it took.

`tools/packaging/package-windows.py` makes the Windows download. Configure the build with
`-DFUSION3DS_VERSION=<version> -DENABLE_QT_UPDATE_CHECKER=ON` first, and name the git tag the same.

`tools/packaging/package-linux.py` makes the Linux download, an AppImage. So that it runs on older
systems too, build it in a conda environment with the C library 2.28:

```
micromamba create -p env -c conda-forge clangxx_linux-64 lld sysroot_linux-64=2.28 cmake ninja \
    pkg-config patchelf squashfs-tools qt6-main=6.10 qt6-multimedia qt6-wayland alsa-lib \
    pulseaudio-client libudev dbus libxkbcommon wayland wayland-protocols libglvnd libgl-devel \
    libegl-devel xorg-libx11 xorg-libxext xorg-libxcursor xorg-libxi xorg-libxrandr \
    xorg-libxscrnsaver xorg-libxxf86vm
```

Use its compiler with `-fuse-ld=lld`, set `CARGO_TARGET_X86_64_UNKNOWN_LINUX_GNU_LINKER` to it as well,
and add `-DENABLE_LTO=OFF -DENABLE_FFMPEG=OFF` to the options above. `pick-compiler-linux.sh` in the
same folder picks the C compiler that goes into the download.

The Mac version is built by `.github/workflows/mac.yml` on GitHub's Macs, with
`tools/packaging/pick-compiler-mac.sh` and `tools/packaging/package-mac.py`. Started by hand or with
a push to the branch `mac`, it leaves the downloads among the run's artifacts.

The Android version is built with the Android SDK, NDK 27.3.13750724 and Java 17 or newer. The first
line builds the recompiler and its C compiler for the phone out of the source of LLVM 23. It takes
an hour or two, and the app works without it, but then it cannot recompile games. Give Rust the
targets `aarch64-linux-android` and `x86_64-linux-android` before.

```
tools/packaging/build-compiler-android.sh <LLVM source> <NDK> <work folder>
cd src/android
./gradlew assembleVanillaRelease
```

`FUSION3DS_VERSION` names the version. `ANDROID_KEYSTORE_FILE`, `ANDROID_KEY_ALIAS` and
`ANDROID_KEYSTORE_PASS` sign it with a key of your own, otherwise a test key is used.

## Licence

GPLv3 or any later version, see [LICENSE.txt](LICENSE.txt). Other projects' code is listed in
[docs/third-party.md](docs/third-party.md).

Fusion3DS is not affiliated with or endorsed by Nintendo or the Azahar project.
