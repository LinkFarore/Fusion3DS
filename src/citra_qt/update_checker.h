// Copyright 2025 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#pragma once

#include <optional>
#include <string>

namespace UpdateChecker {
/// Returns the newest release that is newer than this version and has a file for this system.
std::optional<std::string> GetNewerRelease(const std::string& version, bool include_prereleases);

/// Returns less than 0 if a is older than b, more than 0 if it is newer, and 0 if they are equal.
int CompareVersions(const std::string& a, const std::string& b);
}
