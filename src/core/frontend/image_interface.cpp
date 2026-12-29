// Copyright 2023 Citra Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#include <climits>
#include <cstring>
#define DDSKTX_IMPLEMENT
#include <dds-ktx.h>
#include <lodepng.h>
#include "common/file_util.h"
#include "common/logging/log.h"
#include "core/frontend/image_interface.h"
#include "fusion/gfx/pack_files.h"

namespace Frontend {

namespace {

/// Whether the parts of a DDS or KTX file that ddsktx_parse reads are there. It does not look.
bool HasHeader(std::span<const u8> src) {
    constexpr std::size_t DDS_SIZE = 128;
    constexpr std::size_t DX10_SIZE = 20;
    constexpr std::size_t KTX_SIZE = 64;
    const auto read = [&src](std::size_t offset) {
        u32 value;
        std::memcpy(&value, src.data() + offset, sizeof(value));
        return value;
    };
    if (src.size() < KTX_SIZE || src.size() > static_cast<std::size_t>(INT_MAX)) {
        return false;
    }
    if (read(0) == DDSKTX__DDS_MAGIC) {
        const bool has_dx10 = src.size() >= DDS_SIZE && read(84) == DDSKTX__DDS_DX10;
        return src.size() >= DDS_SIZE + (has_dx10 ? DX10_SIZE : 0);
    }
    const u32 metadata_size = read(60);
    return metadata_size <= src.size() - KTX_SIZE;
}

/// The bytes of the first picture in a DDS or KTX file. Empty if the file is shorter than its
/// header says. ddsktx_get_sub does not look either, and it is wrong about ASTC with blocks above
/// 4x4.
std::span<const u8> FirstPicture(const ddsktx_texture_info& info, std::span<const u8> src) {
    constexpr int MAX_SIZE = static_cast<int>(Fusion::PackFiles::MAX_PICTURE_SIZE);
    const ddsktx__block_info& block = k__block_info[info.format];
    if (info.width <= 0 || info.height <= 0 || info.width > MAX_SIZE || info.height > MAX_SIZE ||
        block.block_size == 0) {
        return {};
    }
    // Each picture in a KTX file begins with its length
    const std::size_t offset = static_cast<std::size_t>(info.data_offset) +
                               ((info.flags & DDSKTX_TEXTURE_FLAG_KTX) != 0 ? sizeof(u32) : 0);
    const std::size_t blocks_wide = (info.width + block.block_width - 1) / block.block_width;
    const std::size_t blocks_high = (info.height + block.block_height - 1) / block.block_height;
    const std::size_t size = blocks_wide * blocks_high * block.block_size;
    if (offset > src.size() || size > src.size() - offset) {
        return {};
    }
    return src.subspan(offset, size);
}

} // Anonymous namespace

bool ImageInterface::DecodePNG(std::vector<u8>& dst, u32& width, u32& height,
                               std::span<const u8> src) {
    // A damaged file may ask for any amount of memory
    constexpr u32 MAX_SIZE = Fusion::PackFiles::MAX_PICTURE_SIZE;
    lodepng::State state;
    if (lodepng_inspect(&width, &height, &state, src.data(), src.size()) == 0 &&
        (width > MAX_SIZE || height > MAX_SIZE)) {
        LOG_ERROR(Frontend, "Failed to decode because {}x{} is too large", width, height);
        return false;
    }
    const u32 lodepng_ret = lodepng::decode(dst, width, height, src.data(), src.size());
    if (lodepng_ret) {
        LOG_ERROR(Frontend, "Failed to decode because {}", lodepng_error_text(lodepng_ret));
        return false;
    }
    return true;
}

bool ImageInterface::DecodeDDS(std::vector<u8>& dst, u32& width, u32& height, ddsktx_format& format,
                               std::span<const u8> src) {
    ddsktx_texture_info tc{};
    const int size = static_cast<int>(src.size());

    if (!HasHeader(src) || !ddsktx_parse(&tc, src.data(), size, nullptr)) {
        LOG_ERROR(Frontend, "Failed to decode");
        return false;
    }
    const auto picture = FirstPicture(tc, src);
    if (picture.empty()) {
        LOG_ERROR(Frontend, "Failed to decode because the file is cut off or its size is wrong");
        return false;
    }
    width = tc.width;
    height = tc.height;
    format = tc.format;

    dst.assign(picture.begin(), picture.end());

    return true;
}

bool ImageInterface::EncodePNG(const std::string& path, u32 width, u32 height,
                               std::span<const u8> src) {
    std::vector<u8> out;
    const u32 lodepng_ret = lodepng::encode(out, src.data(), width, height);
    if (lodepng_ret) {
        LOG_ERROR(Frontend, "Failed to encode {} because {}", path,
                  lodepng_error_text(lodepng_ret));
        return false;
    }

    FileUtil::IOFile file{path, "wb"};
    if (file.WriteBytes(out.data(), out.size()) != out.size()) {
        LOG_ERROR(Frontend, "Failed to save encode to path {}", path);
        return false;
    }

    return true;
}

} // namespace Frontend
