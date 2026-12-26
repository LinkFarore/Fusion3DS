// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <vector>
#include <QImage>
#include <QStringList>
#include "fusion/launcher/look.h"

/// All controls in all states, in the style that the application has right now.
QImage PaintControls();

/// Colors of a look that are hard to tell apart. Empty if all is well.
QStringList CheckLook(const Fusion::Launcher::Look& look);

/// Goes from theme to theme, and to the style of the system and back, while a
/// window, a menu and the list of a combo box are open. Returns what went
/// wrong, and at the end how long it took.
QStringList CheckSwitching(const std::vector<Fusion::Launcher::Theme>& themes);
