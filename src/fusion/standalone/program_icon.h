// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <filesystem>
#include <span>
#include <vector>
#include "common/common_types.h"

/// The picture that Windows shows for the file of a program
namespace Fusion::Standalone {

/// How many pixels an icon of a 3DS game is wide and high
constexpr u32 GAME_ICON_SIZE = 48;

struct IconPicture {
    u32 size = 0;
    std::vector<u8> data; ///< As in an .ico file or in the resource RT_ICON
};

/// Pictures in all sizes that Windows asks for, made of one of 48 x 48 pixels with four bytes, red
/// first.
std::vector<IconPicture> MakeIconPictures(std::span<const u8> pixels);

/// The list of these pictures as in the resource RT_GROUP_ICON. Their numbers begin at `first`.
std::vector<u8> MakeIconGroup(std::span<const IconPicture> pictures, u16 first);

/// Puts the icon into a program. Returns false on other systems than Windows, whose programs have
/// no icon in their file.
bool SetProgramIcon(const std::filesystem::path& program, std::span<const u8> pixels);

} // namespace Fusion::Standalone
