// Copyright 2023 Citra Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#include "video_core/custom_textures/custom_format.h"

namespace VideoCore {

std::string_view CustomPixelFormatAsString(CustomPixelFormat format) {
    switch (format) {
    case CustomPixelFormat::RGBA8:
        return "RGBA8";
    case CustomPixelFormat::BC1:
        return "BC1";
    case CustomPixelFormat::BC3:
        return "BC3";
    case CustomPixelFormat::BC5:
        return "BC5";
    case CustomPixelFormat::BC7:
        return "BC7";
    case CustomPixelFormat::ASTC4:
        return "ASTC4";
    case CustomPixelFormat::ASTC6:
        return "ASTC6";
    case CustomPixelFormat::ASTC8:
        return "ASTC8";
    default:
        return "NotReal";
    }
}

bool IsCustomFormatCompressed(CustomPixelFormat format) {
    return format != CustomPixelFormat::RGBA8 && format != CustomPixelFormat::Invalid;
}

u64 CustomFormatDataSize(CustomPixelFormat format, u32 width, u32 height) {
    const auto blocks = [width, height](u64 block_width, u64 block_height) {
        return (width + block_width - 1) / block_width *
               ((height + block_height - 1) / block_height);
    };
    switch (format) {
    case CustomPixelFormat::RGBA8:
        return blocks(1, 1) * 4;
    case CustomPixelFormat::BC1:
        return blocks(4, 4) * 8;
    case CustomPixelFormat::ASTC6:
        return blocks(6, 6) * 16;
    case CustomPixelFormat::ASTC8:
        return blocks(8, 6) * 16;
    default:
        return blocks(4, 4) * 16;
    }
}

} // namespace VideoCore
