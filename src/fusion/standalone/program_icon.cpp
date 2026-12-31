// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <array>
#include <cmath>
#ifdef _WIN32
#include <windows.h>
#include "common/logging/log.h"
#endif
#include "fusion/standalone/program_icon.h"

namespace Fusion::Standalone {

namespace {

constexpr std::array<u32, 7> SIZES{256, 96, 64, 48, 32, 24, 16};
constexpr u32 HEADER_SIZE = 40;

void Put16(std::vector<u8>& data, u32 value) {
    data.push_back(static_cast<u8>(value));
    data.push_back(static_cast<u8>(value >> 8));
}

void Put32(std::vector<u8>& data, u32 value) {
    Put16(data, value & 0xFFFF);
    Put16(data, value >> 16);
}

/// The mean of all that a new pixel covers. So smaller ones miss nothing, and larger ones keep
/// their edges.
std::array<u8, 4> PixelAt(std::span<const u8> pixels, u32 size, u32 x, u32 y) {
    const double step = static_cast<double>(GAME_ICON_SIZE) / size;
    std::array<double, 4> sum{};
    double weight = 0;
    const auto part = [step](u32 at, u32 source) {
        return std::min<double>(source + 1, (at + 1) * step) - std::max<double>(source, at * step);
    };
    for (u32 v = static_cast<u32>(y * step); v < GAME_ICON_SIZE && part(y, v) > 1e-9; ++v) {
        for (u32 u = static_cast<u32>(x * step); u < GAME_ICON_SIZE && part(x, u) > 1e-9; ++u) {
            const double here = part(x, u) * part(y, v);
            for (std::size_t i = 0; i < 4; ++i) {
                sum[i] += here * pixels[(v * GAME_ICON_SIZE + u) * 4 + i];
            }
            weight += here;
        }
    }
    std::array<u8, 4> pixel{};
    for (std::size_t i = 0; i < 4; ++i) {
        pixel[i] = static_cast<u8>(std::lround(sum[i] / weight));
    }
    return pixel;
}

#ifdef _WIN32
const LPCWSTR PICTURE_TYPE = MAKEINTRESOURCEW(3); // RT_ICON, whatever UNICODE is
const LPCWSTR GROUP_TYPE = MAKEINTRESOURCEW(14);  // RT_GROUP_ICON
/// In our own .rc file
constexpr wchar_t ICON_NAME[] = L"IDI_ICON1";
/// Far behind the numbers of the pictures that are there already
constexpr u16 FIRST_PICTURE = 1000;

/// The language that our own icon is stored for. One for another language would not replace it.
WORD LanguageOfIcon(const std::filesystem::path& program) {
    WORD language = MAKELANGID(LANG_NEUTRAL, SUBLANG_NEUTRAL);
    const HMODULE module =
        LoadLibraryExW(program.c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE_EXCLUSIVE);
    if (module) {
        EnumResourceLanguagesW(
            module, GROUP_TYPE, ICON_NAME,
            [](HMODULE, LPCWSTR, LPCWSTR, WORD found, LONG_PTR result) -> BOOL {
                *reinterpret_cast<WORD*>(result) = found;
                return FALSE; // There is only one
            },
            reinterpret_cast<LONG_PTR>(&language));
        FreeLibrary(module);
    }
    return language;
}
#endif

} // Anonymous namespace

std::vector<IconPicture> MakeIconPictures(std::span<const u8> pixels) {
    std::vector<IconPicture> pictures;
    if (pixels.size() != std::size_t{GAME_ICON_SIZE} * GAME_ICON_SIZE * 4) {
        return pictures;
    }
    for (const u32 size : SIZES) {
        // After the colors comes one bit for each pixel, which only old programs look at
        const u32 mask = (size + 31) / 32 * 4 * size;
        IconPicture& picture = pictures.emplace_back(IconPicture{.size = size, .data = {}});
        std::vector<u8>& data = picture.data;
        data.reserve(HEADER_SIZE + std::size_t{size} * size * 4 + mask);
        Put32(data, HEADER_SIZE);
        Put32(data, size);
        Put32(data, size * 2); // The colors and the bits
        Put16(data, 1);
        Put16(data, 32);
        Put32(data, 0);
        Put32(data, size * size * 4 + mask);
        for (int i = 0; i < 4; ++i) {
            Put32(data, 0);
        }
        for (u32 row = size; row-- != 0;) { // The lowest comes first
            for (u32 x = 0; x < size; ++x) {
                const auto [red, green, blue, alpha] = PixelAt(pixels, size, x, row);
                data.insert(data.end(), {blue, green, red, alpha});
            }
        }
        data.resize(data.size() + mask);
    }
    return pictures;
}

std::vector<u8> MakeIconGroup(std::span<const IconPicture> pictures, u16 first) {
    std::vector<u8> group;
    Put16(group, 0);
    Put16(group, 1); // Icons
    Put16(group, static_cast<u32>(pictures.size()));
    for (std::size_t i = 0; i < pictures.size(); ++i) {
        const u8 size = static_cast<u8>(pictures[i].size); // 256 is written as 0
        group.insert(group.end(), {size, size, 0, 0});
        Put16(group, 1);
        Put16(group, 32);
        Put32(group, static_cast<u32>(pictures[i].data.size()));
        Put16(group, static_cast<u32>(first + i));
    }
    return group;
}

#ifdef _WIN32
bool SetProgramIcon(const std::filesystem::path& program, std::span<const u8> pixels) {
    const std::vector<IconPicture> pictures = MakeIconPictures(pixels);
    if (pictures.empty()) {
        return false;
    }
    const WORD language = LanguageOfIcon(program);
    // A virus scanner can hold a new program for a moment
    HANDLE update = nullptr;
    for (int tries = 0; tries < 20 && !update; ++tries) {
        if (tries != 0) {
            Sleep(100);
        }
        update = BeginUpdateResourceW(program.c_str(), FALSE);
    }
    if (!update) {
        LOG_ERROR(Frontend, "The icon cannot be changed, code {}", GetLastError());
        return false;
    }
    const auto put = [&](LPCWSTR type, LPCWSTR name, std::vector<u8> data) {
        return UpdateResourceW(update, type, name, language, data.data(),
                               static_cast<DWORD>(data.size())) != FALSE;
    };
    bool good = put(GROUP_TYPE, ICON_NAME, MakeIconGroup(pictures, FIRST_PICTURE));
    for (std::size_t i = 0; i < pictures.size() && good; ++i) {
        good = put(PICTURE_TYPE, MAKEINTRESOURCEW(FIRST_PICTURE + i), pictures[i].data);
    }
    good = EndUpdateResourceW(update, !good) != FALSE && good;
    if (!good) {
        LOG_ERROR(Frontend, "The icon was not changed, code {}", GetLastError());
    }
    return good;
}
#else
bool SetProgramIcon(const std::filesystem::path&, std::span<const u8>) {
    return false;
}
#endif

} // namespace Fusion::Standalone
