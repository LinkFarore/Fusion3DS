// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <span>
#include <string_view>

// What the page "What's new" tells on the computer. The texts are in dist/whats_new, and
// tools/whats_new.py makes entries.cpp and the texts of the Android app from them.
namespace Fusion::News {

/// What the button of an entry opens
enum class Target {
    None,           ///< There is no button
    Looks,          ///< The list "Screen look" in the settings
    Hotkeys,        ///< The keyboard hotkeys in the settings
    Azahar,         ///< The page "Bring over from Azahar"
    Enhanced,       ///< The choice between Original and Enhanced
    FirstSteps,     ///< The first steps
    MiiFaces,       ///< The page "Mii Faces"
    LowerScreenKey, ///< The hotkey that shows the lower screen large
};

struct Entry {
    // In English. QCoreApplication::translate finds them in the context "WhatsNew".
    const char* title;
    const char* text;
    const char* button; ///< nullptr for "Show me"
    Target target;
};

struct Release {
    std::string_view number;
    std::span<const Entry> entries;
};

/// All releases, the newest first
std::span<const Release> All();

/// Those after the one that the player has seen
std::span<const Release> Unseen(std::string_view seen);

} // namespace Fusion::News
