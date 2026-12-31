// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

// Made by tools/whats_new.py from dist/whats_new. Do not change it here.

// clang-format off

#include "fusion/news/entries.h"

// This folder does without Qt. lupdate finds the texts by this name.
#ifndef QT_TRANSLATE_NOOP
#define QT_TRANSLATE_NOOP(context, text) text
#endif

namespace Fusion::News {

namespace {

constexpr Entry Entries_0_4[]{
    {QT_TRANSLATE_NOOP("WhatsNew", "Play now, faster in a moment"),
     QT_TRANSLATE_NOOP("WhatsNew", "Fusion3DS can recompile a new game while you play it. The game starts right away, and changes over to its own code for this computer as soon as that is ready, without a stop. Fusion3DS asks you once, with the next new game. Later you find it under Emulation > Configure... > General."),
     nullptr, Target::None},
    {QT_TRANSLATE_NOOP("WhatsNew", "Export a recompiled game"),
     QT_TRANSLATE_NOOP("WhatsNew", "It gets its own folder and starts without Fusion3DS. On Windows, right-click a recompiled game and choose Recompiled Code > Export This Game. A copy of your save goes along, and you can move the folder anywhere. Keep it to yourself, because the whole game is in it."),
     nullptr, Target::None},
    {QT_TRANSLATE_NOOP("WhatsNew", "Put the small screen anywhere"),
     QT_TRANSLATE_NOOP("WhatsNew", "Choose View > Screen Layout > Overlay, and the lower screen lies on top of the upper one. Now you can drag it anywhere with the mouse and pull its corners to change its size. At the left or right edge of the window, it goes beside the picture. Right-click its bar for more. Every game remembers its own place."),
     nullptr, Target::None},
    {QT_TRANSLATE_NOOP("WhatsNew", "See the lower screen large"),
     QT_TRANSLATE_NOOP("WhatsNew", "Hold C, and the whole lower screen appears large in the middle. Click what you need, let go, and it is gone. View > Show Lower Screen Large opens it until you close it. In the settings, you can choose another key or a button of your controller."),
     nullptr, Target::LowerScreenKey},
    {QT_TRANSLATE_NOOP("WhatsNew", "Cut pieces out of the lower screen"),
     QT_TRANSLATE_NOOP("WhatsNew", "Open View > Screen Workshop while you play. Draw a box around a map or a button of the lower screen and drag it onto the big picture, as large and as see-through as you like. You can still click it. Make several pages and press E to switch between them. Every game keeps its own, and a game profile takes them along."),
     nullptr, Target::None},
    {QT_TRANSLATE_NOOP("WhatsNew", "Three games ready for one screen"),
     QT_TRANSLATE_NOOP("WhatsNew", "Mario Kart 7, Xenoblade Chronicles 3D and A Link Between Worlds come with a screen layout that we made: the big picture, with the map and other useful parts of the lower screen on it. Fusion3DS asks once when you start the game. Later, you find it in View > Screen Layout > Made for This Game."),
     nullptr, Target::None},
    {QT_TRANSLATE_NOOP("WhatsNew", "Share how you set up a game"),
     QT_TRANSLATE_NOOP("WhatsNew", "Right-click a game and choose Game Profile, or open it from the Emulation menu while you play. Save its screens, look, effects and settings as one small file and send it to a friend. When you open a profile, you see every change first and untick what you do not want. One click brings your old settings back."),
     nullptr, Target::None},
    {QT_TRANSLATE_NOOP("WhatsNew", "Miis have faces"),
     QT_TRANSLATE_NOOP("WhatsNew", "Without the system files of a 3DS, every Mii had a \"no entry\" sign for a face. Now Miis have faces, which we drew ourselves. When a game asks for a Mii, you see all of them and pick one. Do you have the file CFL_Res.dat from your own 3DS? Then you can use the original faces, under File > Mii Faces..."),
     nullptr, Target::MiiFaces},
    {QT_TRANSLATE_NOOP("WhatsNew", "Shadows and light for smaller devices"),
     QT_TRANSLATE_NOOP("WhatsNew", "Lighter Effects is a new switch for laptops and small computers, in the settings under Graphics > Enhancements. Ambient Occlusion, Rim Light and Sun Shadows take less work and look nearly the same. If a game runs slowly with Enhanced, Fusion3DS offers it to you."),
     nullptr, Target::None},
    {QT_TRANSLATE_NOOP("WhatsNew", "Recompile compressed games directly"),
     QT_TRANSLATE_NOOP("WhatsNew", "Games in the compressed formats .zcci and .zcxi can now be recompiled as they are. Before, you had to decompress them first. They run as recompiled code from the compressed file, too."),
     nullptr, Target::None},
    {QT_TRANSLATE_NOOP("WhatsNew", "Show your game on Discord"),
     QT_TRANSLATE_NOOP("WhatsNew", "Your Discord status can show the game you are playing. You can switch it off in the settings, under General > Network."),
     nullptr, Target::None},
};

constexpr Entry Entries_0_3[]{
    {QT_TRANSLATE_NOOP("WhatsNew", "Original or Enhanced"),
     QT_TRANSLATE_NOOP("WhatsNew", "Enhanced turns on a higher resolution, Smooth Motion, Smooth Models, Ambient Occlusion, Rim Light and Sun Shadows with one click. Original sets all of them back to normal. Nothing changes until you choose."),
     QT_TRANSLATE_NOOP("WhatsNew", "Choose..."), Target::Enhanced},
    {QT_TRANSLATE_NOOP("WhatsNew", "First steps"),
     QT_TRANSLATE_NOOP("WhatsNew", "A short guide for the start: your folder with games, the picture and the controls. You find it later under Help > First steps..."),
     QT_TRANSLATE_NOOP("WhatsNew", "Open"), Target::FirstSteps},
    {QT_TRANSLATE_NOOP("WhatsNew", "Updates with one click"),
     QT_TRANSLATE_NOOP("WhatsNew", "When there is a new version, Fusion3DS tells you at the start. One click downloads it, puts it in place and starts it. Your saves, settings and recompiled games stay. Save states do not load in a new version, so save inside your games first. Help > Check for updates... looks at any time."),
     nullptr, Target::None},
    {QT_TRANSLATE_NOOP("WhatsNew", "Sliders for the sun"),
     QT_TRANSLATE_NOOP("WhatsNew", "Sun Shadows now have sliders for where the sun stands and how dark the shadows are. While a game runs, they are under View > Sun shadows..."),
     nullptr, Target::None},
    {QT_TRANSLATE_NOOP("WhatsNew", "The loading screen waits for shaders"),
     QT_TRANSLATE_NOOP("WhatsNew", "With Vulkan, the loading screen waits up to 10 seconds for the shaders that a game used the last time. Before, the game could stop for a moment for each of them. Windows and Linux start with OpenGL. You can choose Vulkan under Graphics > Advanced in the settings."),
     nullptr, Target::None},
    {QT_TRANSLATE_NOOP("WhatsNew", "Fewer freezes (experimental)"),
     QT_TRANSLATE_NOOP("WhatsNew", "When something appears for the first time ever, a game can stop for a moment. This new switch can make that much shorter. It works with Vulkan, is off at first, and is in the settings under Graphics > Advanced."),
     nullptr, Target::None},
    {QT_TRANSLATE_NOOP("WhatsNew", "Recompile your games again"),
     QT_TRANSLATE_NOOP("WhatsNew", "Recompiled games now calculate and keep time more exactly, like a 3DS does. A game that you already recompiled goes on working, and gets this once you recompile it again from its page."),
     nullptr, Target::None},
    {QT_TRANSLATE_NOOP("WhatsNew", "This page"),
     QT_TRANSLATE_NOOP("WhatsNew", "It opens once after a big update and shows what was added or moved. Later you find it under Help > What's new..."),
     nullptr, Target::None},
};

constexpr Entry Entries_0_2[]{
    {QT_TRANSLATE_NOOP("WhatsNew", "Screen looks"),
     QT_TRANSLATE_NOOP("WhatsNew", "Show your games with an LCD grid, like a real 3DS panel, in the colors of a 3DS, like an old TV, with sharp pixels, with stronger colors, or in black and white. While a game runs, View > Screen look... has sliders for them."),
     nullptr, Target::Looks},
    {QT_TRANSLATE_NOOP("WhatsNew", "Bring your things over from Azahar"),
     QT_TRANSLATE_NOOP("WhatsNew", "Saves, installed games, texture packs, mods, cheats, controls and settings from Azahar, Citra or Lime3DS. You tick what you want, and the old folder is only read. It is under File > Bring over from Azahar..."),
     QT_TRANSLATE_NOOP("WhatsNew", "Open"), Target::Azahar},
    {QT_TRANSLATE_NOOP("WhatsNew", "Turbo is now called Fast forward"),
     QT_TRANSLATE_NOOP("WhatsNew", "Hold Tab while a game runs, or switch it on under Emulation > Fast forward. The sound keeps its pitch. If Tab does something else for you, choose another key."),
     nullptr, Target::Hotkeys},
};

constexpr Release Releases[]{
    {"0.4", Entries_0_4},
    {"0.3", Entries_0_3},
    {"0.2", Entries_0_2},
};

} // Anonymous namespace

std::span<const Release> All() {
    return Releases;
}

} // namespace Fusion::News
