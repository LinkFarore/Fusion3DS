// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include "fusion/launcher/popups.h"

// Everything that asks or tells the player something goes through these functions, so that it opens
// inside the main window. After a merge, replace new calls: QMessageBox::question() and its sisters
// by Popups::Question() ..., dialog.exec() by Popups::Exec(dialog), dialog->show() by
// Popups::Show(dialog), menu.exec(position) by Popups::ShowMenu(this, menu, position).
// tools/checks/popups.py finds them.
namespace Popups = Fusion::Launcher::Popups;
