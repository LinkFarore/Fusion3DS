// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>
#include "fusion/update/parts.h"

/// Exchanges the files of a program that is a folder, file by file. A program that runs on Windows
/// cannot be overwritten, but it can be moved. So each old file goes to work/old, and the new one
/// from work/new to its place. work/steps has the whole list before the first one is moved, and is
/// removed after the last one: as long as it is there, work/old must stay.
///
/// If the program or the computer ends in between, SettleSteps() goes back at the next start. That
/// needs a program that can start, so the order is: first what only games and people need, then
/// what the program loads, at last fusion3ds.exe. What cannot be saved:
/// - Between the two moves of fusion3ds.exe itself there is none. It is in update.tmp/old then.
/// - If Qt got a new version and only some of its files are exchanged, the program may not start.
///   Files that did not change stay where they are, so this is not so with every update.
/// - A drive without a journal (FAT32, exFAT) can lose more than that.
/// All of these are some hundredths of a second. Unpacking the download by hand helps then, and
/// saves and settings are never touched.
namespace Fusion::Update {

constexpr std::string_view WindowsProgram = "fusion3ds.exe";

/// Whether a folder is one of our downloads, also if an update of it was cut off
bool IsOurs(const std::filesystem::path& root);

/// Exchanges these files, which are in work/new. If that cannot be done, it goes back and returns
/// false. Then work/steps is only there if that could not be done either.
bool Replace(const std::filesystem::path& root, const std::filesystem::path& work,
             const std::vector<std::string>& files, const MoveFunction& move);

/// Ends what an earlier update has begun: goes back if it was cut off. Returns false if that could
/// not be done now.
bool SettleSteps(const std::filesystem::path& root, const std::filesystem::path& work,
                 const MoveFunction& move);

/// Goes back after a whole exchange, for a new version that the system does not let start.
bool UndoSteps(const std::filesystem::path& root, const std::filesystem::path& work,
               const MoveFunction& move);

} // namespace Fusion::Update
