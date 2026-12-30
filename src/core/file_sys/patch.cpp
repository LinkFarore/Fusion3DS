// Copyright 2019-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#include <algorithm>
#include <array>
#include <cstring>
#include <optional>
#include <string_view>
#include <type_traits>
#include <boost/crc.hpp>
#include "common/logging/log.h"
#include "core/file_sys/patch.h"

namespace FileSys::Patch {

Loader::ResultStatus ApplyIpsPatch(const std::vector<u8>& ips, std::vector<u8>& buffer) {
    constexpr std::string_view Header = "PATCH";
    constexpr std::string_view Footer = "EOF";
    const std::string_view text{reinterpret_cast<const char*>(ips.data()), ips.size()};

    if (!text.starts_with(Header)) {
        LOG_ERROR(Service_FS, "Attempted to load invalid IPS");
        return Loader::ResultStatus::ErrorPatches;
    }

    // Fusion3DS: a file that was cut off is an error. Azahar reads on behind its end.
    std::size_t cursor = Header.size();
    const auto is_left = [&](std::size_t size) { return ips.size() - cursor >= size; };

    while (cursor != ips.size() && text.substr(cursor, Footer.size()) != Footer) {
        if (!is_left(5)) {
            LOG_ERROR(Service_FS, "The IPS file is cut off");
            return Loader::ResultStatus::ErrorPatches;
        }
        const std::size_t offset = ips[cursor] << 16 | ips[cursor + 1] << 8 | ips[cursor + 2];
        std::size_t length = ips[cursor + 3] << 8 | ips[cursor + 4];
        cursor += 5;

        // A record without a length repeats one byte
        const bool is_repeated = length == 0;
        if (!is_left(is_repeated ? 3 : length)) {
            LOG_ERROR(Service_FS, "The IPS file is cut off");
            return Loader::ResultStatus::ErrorPatches;
        }
        if (is_repeated) {
            length = ips[cursor] << 8 | ips[cursor + 1];
        }
        if (buffer.size() < offset + length) {
            LOG_ERROR(Service_FS, "The IPS file changes what lies behind the code");
            return Loader::ResultStatus::ErrorPatches;
        }

        if (is_repeated) {
            std::fill_n(buffer.begin() + offset, length, ips[cursor + 2]);
            cursor += 3;
        } else {
            std::copy_n(ips.begin() + cursor, length, buffer.begin() + offset);
            cursor += length;
        }
    }
    return Loader::ResultStatus::Success;
}

namespace Bps {

// The BPS format uses variable length encoding for all integers.
// Realistically uint32s are more than enough for code patching.
using Number = u32;

constexpr std::size_t MagicSize = 4;
constexpr std::size_t FooterSize = 12;

// The BPS format uses CRC32 checksums.
static u32 crc32(const u8* data, std::size_t size) {
    boost::crc_32_type result;
    result.process_bytes(data, size);
    return result.checksum();
}

// Utility class to make keeping track of offsets and bound checks less error prone.
template <typename T>
class Stream {
public:
    Stream(T* ptr, std::size_t size) : m_ptr{ptr}, m_size{size} {}

    bool Read(void* buffer, std::size_t length) {
        if (m_offset + length > m_size)
            return false;
        std::memcpy(buffer, m_ptr + m_offset, length);
        m_offset += length;
        return true;
    }

    template <typename OtherType>
    bool CopyFrom(Stream<OtherType>& other, std::size_t length) {
        if (m_offset + length > m_size)
            return false;
        if (!other.Read(m_ptr + m_offset, length))
            return false;
        m_offset += length;
        return true;
    }

    template <typename ValueType>
    std::optional<ValueType> Read() {
        static_assert(std::is_trivial_v<ValueType>);
        ValueType val{};
        if (!Read(&val, sizeof(val)))
            return std::nullopt;
        return val;
    }

    Number ReadNumber() {
        Number data = 0, shift = 1;
        std::optional<u8> x;
        while ((x = Read<u8>())) {
            data += (*x & 0x7f) * shift;
            if (*x & 0x80)
                break;
            shift <<= 7;
            data += shift;
        }
        return data;
    }

    auto data() const {
        return m_ptr;
    }

    std::size_t size() const {
        return m_size;
    }

    std::size_t Tell() const {
        return m_offset;
    }

    bool Seek(std::size_t offset) {
        if (offset > m_size)
            return false;
        m_offset = offset;
        return true;
    }

private:
    T* m_ptr = nullptr;
    std::size_t m_size = 0;
    std::size_t m_offset = 0;
};

class PatchApplier {
public:
    PatchApplier(Stream<const u8> source, Stream<u8> target, Stream<const u8> patch)
        : m_source{source}, m_target{target}, m_patch{patch} {}

    Loader::ResultStatus Apply() {
        if (m_patch.size() < MagicSize + FooterSize) {
            LOG_ERROR(Service_FS, "The BPS file is cut off");
            return Loader::ResultStatus::ErrorPatches;
        }

        const auto magic = *m_patch.Read<std::array<char, MagicSize>>();
        if (std::string_view(magic.data(), magic.size()) != "BPS1") {
            LOG_ERROR(Service_FS, "Invalid BPS magic");
            return Loader::ResultStatus::ErrorPatches;
        }

        const Bps::Number source_size = m_patch.ReadNumber();
        const Bps::Number target_size = m_patch.ReadNumber();
        const Bps::Number metadata_size = m_patch.ReadNumber();
        if (source_size > m_source.size() || target_size > m_target.size() || metadata_size != 0) {
            LOG_ERROR(Service_FS, "Invalid sizes");
            return Loader::ResultStatus::ErrorPatches;
        }

        const std::size_t command_start_offset = m_patch.Tell();
        const std::size_t command_end_offset = m_patch.size() - FooterSize;
        if (command_start_offset > command_end_offset) {
            LOG_ERROR(Service_FS, "The BPS file is cut off");
            return Loader::ResultStatus::ErrorPatches;
        }
        m_patch.Seek(command_end_offset);
        const u32 source_crc32 = *m_patch.Read<u32>();
        const u32 target_crc32 = *m_patch.Read<u32>();
        m_patch.Seek(command_start_offset);

        if (crc32(m_source.data(), source_size) != source_crc32) {
            LOG_ERROR(Service_FS, "Unexpected source hash");
            return Loader::ResultStatus::ErrorPatchesInvalidTitle;
        }

        // Process all patch commands.
        std::memset(m_target.data(), 0, m_target.size());
        while (m_patch.Tell() < command_end_offset) {
            if (!HandleCommand())
                return Loader::ResultStatus::ErrorPatches;
        }

        if (crc32(m_target.data(), target_size) != target_crc32) {
            LOG_ERROR(Service_FS, "Unexpected target hash");
            return Loader::ResultStatus::ErrorPatches;
        }

        return Loader::ResultStatus::Success;
    }

private:
    bool HandleCommand() {
        const std::size_t offset = m_patch.Tell();
        const Number data = m_patch.ReadNumber();
        const Number command = data & 3;
        const Number length = (data >> 2) + 1;

        const bool ok = [&] {
            switch (command) {
            case 0:
                return SourceRead(length);
            case 1:
                return TargetRead(length);
            case 2:
                return SourceCopy(length);
            case 3:
                return TargetCopy(length);
            default:
                return false;
            }
        }();
        if (!ok)
            LOG_ERROR(Service_FS, "Failed to process command {} at 0x{:x}", command, offset);
        return ok;
    }

    bool SourceRead(Number length) {
        return m_source.Seek(m_target.Tell()) && m_target.CopyFrom(m_source, length);
    }

    bool TargetRead(Number length) {
        return m_target.CopyFrom(m_patch, length);
    }

    bool SourceCopy(Number length) {
        const Number data = m_patch.ReadNumber();
        m_source_relative_offset += (data & 1 ? -1 : +1) * int(data >> 1);
        if (!m_source.Seek(m_source_relative_offset) || !m_target.CopyFrom(m_source, length))
            return false;
        m_source_relative_offset += length;
        return true;
    }

    bool TargetCopy(Number length) {
        const Number data = m_patch.ReadNumber();
        m_target_relative_offset += (data & 1 ? -1 : +1) * int(data >> 1);
        if (m_target.Tell() + length > m_target.size())
            return false;
        // An offset from before the beginning is a very large number
        if (m_target_relative_offset > m_target.size() ||
            m_target_relative_offset + length > m_target.size())
            return false;
        // Byte by byte copy.
        for (std::size_t i = 0; i < length; ++i)
            m_target.data()[m_target.Tell() + i] = m_target.data()[m_target_relative_offset++];
        m_target.Seek(m_target.Tell() + length);
        return true;
    }

    std::size_t m_source_relative_offset = 0;
    std::size_t m_target_relative_offset = 0;
    Stream<const u8> m_source;
    Stream<u8> m_target;
    Stream<const u8> m_patch;
};

} // namespace Bps

Loader::ResultStatus ApplyBpsPatch(const std::vector<u8>& patch, std::vector<u8>& buffer) {
    Bps::Stream patch_stream{patch.data(), patch.size()};

    /// More than all memory of a New 3DS. A damaged file can ask for 4 GiB.
    constexpr Bps::Number MaxTargetSize = 256 * 1024 * 1024;

    // Move the offset past the file format marker (i.e. "BPS1")
    patch_stream.Seek(Bps::MagicSize);

    patch_stream.ReadNumber(); // The size of the source
    const Bps::Number target_size = patch_stream.ReadNumber();

    // Fusion3DS: the buffer already ends with the game's empty memory, so there is mostly room for
    // code that got longer. Azahar cut the buffer to the size of the code then, and the game got
    // whatever lay behind it.
    if (target_size > MaxTargetSize) {
        LOG_ERROR(Service_FS, "A target of {} bytes is too large", target_size);
        return Loader::ResultStatus::ErrorPatches;
    }
    if (target_size > buffer.size()) {
        LOG_INFO(Service_FS, "Resizing target to {}", target_size);
        buffer.resize(target_size);
    }

    patch_stream.Seek(0);

    const std::vector<u8> source = buffer;
    Bps::Stream source_stream{source.data(), source.size()};
    Bps::Stream target_stream{buffer.data(), buffer.size()};
    Bps::PatchApplier applier{source_stream, target_stream, patch_stream};
    return applier.Apply();
}

} // namespace FileSys::Patch
