// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <string>

// Steps of main.cpp that updates.cpp needs, too

/// Waits for the main window and makes it 1280x720.
void AwaitMain();
/// Waits until the program runs that was named at the start.
void AwaitGame();
/// As with the X of the window
void CloseProgram();
/// Opens the last program of --programs, as the Finder of a Mac does.
void SendFile();

#ifdef ENABLE_QT_UPDATE_CHECKER
/// The page that looks for a new version, with a made-up GitHub behind it. No case asks the real
/// one, and none replaces a file.
namespace Updates {

/// Call it before the program starts. There is no new version until Announce().
void MakeUp();
/// From now on, version 9.9 is there.
void Announce();
/// What the program had done, such as "check download install start "
std::string Done();

// The cases
void Menu();
void Problems();
void ByHand();
void Installed();
void AfterGame();
void FileMeanwhile();
void DuringGame();
void ClosedDuringCheck();
void ClosedDuringDownload();
void ClosedDuringInstall();
void ByController();
void AsWindow();
void Pictures();

} // namespace Updates
#endif
