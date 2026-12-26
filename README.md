![Fusion3DS: your 3DS games, rebuilt for PC](docs/images/banner.jpg)

# Fusion3DS

Fusion3DS is a Nintendo 3DS emulator that recompiles games ahead of time. It turns the code of a game
you dumped into a native library for your computer, runs that wherever it can, and leaves the rest to
an interpreter. A game does not need a recompilation project of its own.

It is based on [Azahar](https://github.com/azahar-emu/azahar) and carries on its work on the rest of
the console. It is a separate project: please do not report its problems to Azahar.

Its website is [fusion3ds.app](https://fusion3ds.app/).

**This is early development.** Test versions for Windows are on the
[Releases](https://github.com/LinkFarore/Fusion3DS/releases) page. Expect problems, and keep copies of
saves you care about.

![Six games running in Fusion3DS: Mario Kart 7, Super Smash Bros., Kingdom Hearts 3D, Kid Icarus: Uprising, Luigi’s Mansion: Dark Moon and Yoshi’s New Island](docs/images/games.jpg)

*Recorded in Fusion3DS with all picture effects on.*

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

Click a game and choose *Recompile*. It is done once per game and usually takes 3 to 25 minutes.
Until then the game runs on Azahar's JIT.

## Pictures

Emulation > Configure > Graphics > Enhancements has effects that work in many 3D games. All are experimental
and off at first.

- **Smooth Motion** draws pictures between the game's own, so that 30 a second look like 60.
- **Widescreen** shows more of the scene at the sides, in 16:9 or 21:9.
- **Ambient Occlusion**, **Rim Light** and **Sun Shadows** add shade in corners, light on edges and
  shadows on the ground.
- **Smooth Models** makes models that are near look round instead of angular.

![Left the game’s 30 pictures a second, right 60 with Smooth Motion](docs/images/smooth-motion.webp)

![The same moment in the original shape, in 16:9 and in 21:9](docs/images/widescreen.jpg)

*White lines: the original picture. Blue lines: 16:9. The whole picture: 21:9.*

<img src="docs/images/sun-shadows.jpg" alt="Sun Shadows off and on" width="49%"> <img src="docs/images/ambient-occlusion.jpg" alt="Ambient Occlusion off and on" width="49%">
<img src="docs/images/rim-light.jpg" alt="Rim Light off and on" width="49%"> <img src="docs/images/smooth-models.jpg" alt="Smooth Models off and on" width="49%">

*The effects are shown at their strongest setting.*

The touch screen can lie on top of the game in a corner:

![A race with the map of the touch screen in the corner](docs/images/overlay.jpg)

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

## Licence

GPLv3 or any later version, see [LICENSE.txt](LICENSE.txt). Other projects' code is listed in
[docs/third-party.md](docs/third-party.md).

Fusion3DS is not affiliated with or endorsed by Nintendo or the Azahar project.
