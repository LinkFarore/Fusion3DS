// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>
#include "common/common_types.h"

/// Reads what comes with a texture pack without trusting it. Packs are made by hand and are often
/// copied only in part.
namespace Fusion::PackFiles {

/// No pack needs more: the largest texture of a 3DS has 1024 pixels, 16 times that is 16384.
constexpr u32 MAX_PICTURE_SIZE = 16384;

/// The options of a pack. Without a pack.json, or with a damaged one, they are these.
struct Options {
    bool skip_mipmap = true;
    bool flip_png_files = true;
    bool use_new_hash = false;
};

struct Config {
    Options options;
    /// The hashes of the textures that a picture takes the place of, by the name of its file.
    std::unordered_map<std::string, std::vector<u64>> hashes;
    /// What is wrong with the file, for the log. Empty if it is fine.
    std::string problem;
    /// False if the options of the file could not be read and are the ones above.
    bool has_options = false;
};

/// Reads the text of a pack.json. Never throws. An entry that makes no sense is left out.
Config ReadConfig(std::string_view text);

/// Keeps the path of a damaged file, so that the window can tell the player about it.
void ReportDamaged(const std::string& path);

/// The path of the file that was reported since the last call. Empty if there is none.
std::string TakeDamaged();

} // namespace Fusion::PackFiles
