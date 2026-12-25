// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <array>
#include <cstddef>
#include <exception>
#include "common/common_types.h"
#include "fusion/launcher/wave_file.h"

namespace Fusion::Launcher {

namespace {

enum class Encoding : u8 { PCM8 = 0, PCM16 = 1, DspAdpcm = 2, ImaAdpcm = 3 };

constexpr u32 MaxSampleRate = 192000;
constexpr u32 DspFrameBytes = 8;
constexpr u32 DspFrameSamples = 14;

/// Reads a little-endian number. What lies past the end reads as 0, so that no caller has to check
/// each field. Offsets in the file have 32 bits, so sums of a few of them fit into a u64.
template <typename T>
T Get(std::span<const u8> data, u64 position) {
    if (data.size() < sizeof(T) || position > data.size() - sizeof(T)) {
        return 0;
    }
    u32 value = 0;
    for (std::size_t i = 0; i < sizeof(T); ++i) {
        value |= static_cast<u32>(data[static_cast<std::size_t>(position) + i]) << (8 * i);
    }
    return static_cast<T>(value);
}

/// The part of `data` that is really there.
std::span<const u8> Part(std::span<const u8> data, u64 position, u64 length) {
    if (position >= data.size()) {
        return {};
    }
    const u64 left = data.size() - position;
    return data.subspan(static_cast<std::size_t>(position),
                        static_cast<std::size_t>(std::min(left, length)));
}

s16 Clamp(s32 sample) {
    return static_cast<s16>(std::clamp(sample, -32768, 32767));
}

/// One channel, and where its decoder is.
struct Channel {
    u64 start = 0; ///< Of its samples in the file. With blocks, of its part of the first one.
    std::array<s32, 16> coefficients{};
    s32 last = 0;
    s32 older = 0;
    s32 step = 0;
};

struct Layout {
    Encoding encoding = Encoding::PCM16;
    u32 frames = 0;
    std::vector<Channel> channels;
    // Streamed music has blocks, first one for each channel, then the next one for each.
    u64 block_count = 1;
    u64 block_bytes = 0;
    u64 block_frames = 0;
    u64 last_block_bytes = 0; ///< With padding
    u64 file_channels = 1;
};

void DecodeDsp(Channel& channel, std::span<const u8> packed, u64 frames, s16* out,
               std::size_t stride) {
    u8 header = 0;
    for (u64 i = 0; i < frames; ++i) {
        const u64 in_frame = i % DspFrameSamples;
        const u8* const frame = packed.data() + i / DspFrameSamples * DspFrameBytes;
        if (in_frame == 0) {
            header = frame[0];
        }
        const u8 both = frame[1 + in_frame / 2];
        const s32 nibble = in_frame % 2 == 0 ? both >> 4 : both & 15;
        const s32 value = (nibble >= 8 ? nibble - 16 : nibble) * (1 << (header & 15));
        const std::size_t predictor = (header >> 4 & 7) * 2;
        const s64 predicted = s64{channel.coefficients[predictor]} * channel.last +
                              s64{channel.coefficients[predictor + 1]} * channel.older;
        const s64 sample = (s64{value} * 2048 + 1024 + predicted) >> 11;
        channel.older = channel.last;
        channel.last = static_cast<s32>(std::clamp<s64>(sample, -32768, 32767));
        *out = static_cast<s16>(channel.last);
        out += stride;
    }
}

void DecodeIma(Channel& channel, std::span<const u8> packed, u64 frames, s16* out,
               std::size_t stride) {
    constexpr std::array<s32, 89> steps{
        7,     8,     9,     10,    11,    12,    13,    14,    16,    17,    19,   21,    23,
        25,    28,    31,    34,    37,    41,    45,    50,    55,    60,    66,   73,    80,
        88,    97,    107,   118,   130,   143,   157,   173,   190,   209,   230,  253,   279,
        307,   337,   371,   408,   449,   494,   544,   598,   658,   724,   796,  876,   963,
        1060,  1166,  1282,  1411,  1552,  1707,  1878,  2066,  2272,  2499,  2749, 3024,  3327,
        3660,  4026,  4428,  4871,  5358,  5894,  6484,  7132,  7845,  8630,  9493, 10442, 11487,
        12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};
    constexpr std::array<s32, 8> changes{-1, -1, -1, -1, 2, 4, 6, 8};
    for (u64 i = 0; i < frames; ++i) {
        const u8 both = packed[static_cast<std::size_t>(i / 2)];
        const u32 nibble = i % 2 == 0 ? both & 15u : both >> 4u;
        const s32 size = static_cast<s32>(nibble & 7);
        const s32 delta = steps[static_cast<std::size_t>(channel.step)] * (size * 2 + 1);
        channel.last = Clamp((channel.last * 8 + (nibble & 8 ? -delta : delta)) >> 3);
        channel.step = std::clamp(channel.step + changes[static_cast<std::size_t>(size)], 0, 88);
        *out = static_cast<s16>(channel.last);
        out += stride;
    }
}

void Decode(Encoding encoding, Channel& channel, std::span<const u8> packed, u64 frames, s16* out,
            std::size_t stride) {
    switch (encoding) {
    case Encoding::PCM8:
        for (std::size_t i = 0; i < frames; ++i) {
            out[i * stride] = static_cast<s16>(static_cast<s8>(packed[i]) * 256);
        }
        break;
    case Encoding::PCM16:
        for (std::size_t i = 0; i < frames; ++i) {
            out[i * stride] = Get<s16>(packed, i * 2);
        }
        break;
    case Encoding::DspAdpcm:
        DecodeDsp(channel, packed, frames, out, stride);
        break;
    case Encoding::ImaAdpcm:
        DecodeIma(channel, packed, frames, out, stride);
        break;
    }
}

/// How many bytes hold so many frames of one channel.
u64 BytesFor(Encoding encoding, u64 frames) {
    switch (encoding) {
    case Encoding::PCM8:
        return frames;
    case Encoding::PCM16:
        return frames * 2;
    case Encoding::DspAdpcm: {
        const u64 rest = frames % DspFrameSamples;
        return frames / DspFrameSamples * DspFrameBytes + (rest == 0 ? 0 : 1 + (rest + 1) / 2);
    }
    case Encoding::ImaAdpcm:
        return (frames + 1) / 2;
    }
    return 0;
}

/// How many frames of one channel so many bytes hold.
u64 FramesIn(Encoding encoding, u64 bytes) {
    switch (encoding) {
    case Encoding::PCM8:
        return bytes;
    case Encoding::PCM16:
        return bytes / 2;
    case Encoding::DspAdpcm: {
        const u64 rest = bytes % DspFrameBytes;
        return bytes / DspFrameBytes * DspFrameSamples + (rest == 0 ? 0 : (rest - 1) * 2);
    }
    case Encoding::ImaAdpcm:
        return bytes * 2;
    }
    return 0;
}

/// Reads what the decoder of a channel starts with. `info` is where the channel is described.
bool ReadAdpcm(std::span<const u8> data, u64 info, Encoding encoding, Channel& channel) {
    if (encoding == Encoding::DspAdpcm) {
        if (Part(data, info, 0x26).size() < 0x26) {
            return false;
        }
        for (std::size_t i = 0; i < channel.coefficients.size(); ++i) {
            channel.coefficients[i] = Get<s16>(data, info + i * 2);
        }
        channel.last = Get<s16>(data, info + 0x22);
        channel.older = Get<s16>(data, info + 0x24);
    } else if (encoding == Encoding::ImaAdpcm) {
        if (Part(data, info, 4).size() < 4) {
            return false;
        }
        channel.last = Get<s16>(data, info);
        channel.step = std::min<s32>(Get<u8>(data, info + 2), 88);
    }
    return true;
}

/// Where the block of a kind starts, 0 if there is none.
u64 FindBlock(std::span<const u8> data, u32 kind) {
    constexpr u32 MaxBlocks = 16;
    const u32 count = std::min<u32>(Get<u16>(data, 0x10), MaxBlocks);
    for (u32 i = 0; i < count; ++i) {
        const u64 reference = 0x14 + u64{i} * 12;
        if (Get<u16>(data, reference) == kind) {
            return Get<u32>(data, reference + 4);
        }
    }
    return 0;
}

std::optional<Sound> DecodeLayout(std::span<const u8> data, Layout& layout, u32 rate, bool looped,
                                  u32 loop_start) {
    if (layout.channels.empty() || rate == 0 || rate > MaxSampleRate) {
        return std::nullopt;
    }
    const std::size_t channels = layout.channels.size();
    Sound sound;
    sound.sample_rate = rate;
    sound.channels = static_cast<u32>(channels);
    sound.samples.reserve(static_cast<std::size_t>(std::min<u64>(
                              layout.frames, FramesIn(layout.encoding, data.size()))) *
                          channels);
    u64 done = 0;
    for (u64 block = 0; done < layout.frames; ++block) {
        const u64 stride =
            block + 1 < layout.block_count ? layout.block_bytes : layout.last_block_bytes;
        u64 frames = std::min<u64>(layout.block_frames, layout.frames - done);
        const u64 bytes = BytesFor(layout.encoding, frames);
        // A file that was cut off is played as far as it goes.
        std::array<std::span<const u8>, 2> packed;
        for (std::size_t i = 0; i < channels; ++i) {
            const u64 position =
                layout.channels[i].start + block * layout.block_bytes * layout.file_channels;
            packed[i] = Part(data, position + i * stride, bytes);
            frames = std::min(frames, FramesIn(layout.encoding, packed[i].size()));
        }
        if (frames == 0) {
            break;
        }
        const std::size_t filled = sound.samples.size();
        sound.samples.resize(filled + static_cast<std::size_t>(frames) * channels);
        for (std::size_t i = 0; i < channels; ++i) {
            Decode(layout.encoding, layout.channels[i], packed[i], frames,
                   sound.samples.data() + filled + i, channels);
        }
        done += frames;
        if (frames < layout.block_frames) {
            break;
        }
    }
    if (done == 0) {
        return std::nullopt;
    }
    sound.looped = looped && loop_start < done;
    sound.loop_start = sound.looped ? loop_start : 0;
    return sound;
}

/// CWAV: each channel in one piece.
std::optional<Sound> DecodeShort(std::span<const u8> data) {
    const u64 info = FindBlock(data, 0x7000);
    const u64 samples = FindBlock(data, 0x7001);
    const u8 encoding = Get<u8>(data, info + 8);
    if (info == 0 || samples == 0 || encoding > static_cast<u8>(Encoding::ImaAdpcm)) {
        return std::nullopt;
    }
    Layout layout;
    layout.encoding = static_cast<Encoding>(encoding);
    layout.frames = Get<u32>(data, info + 0x14);
    layout.block_frames = layout.frames;
    const u64 table = info + 0x1C;
    const u32 count = std::min<u32>(Get<u32>(data, table), 2);
    for (u32 i = 0; i < count; ++i) {
        const u64 entry = table + Get<u32>(data, table + 8 + u64{i} * 8);
        Channel channel;
        channel.start = samples + 8 + Get<u32>(data, entry + 4);
        if (!ReadAdpcm(data, entry + Get<u32>(data, entry + 12), layout.encoding, channel)) {
            return std::nullopt;
        }
        layout.channels.push_back(channel);
    }
    return DecodeLayout(data, layout, Get<u32>(data, info + 0xC), Get<u8>(data, info + 9) != 0,
                        Get<u32>(data, info + 0x10));
}

/// CSTM: blocks that take turns between the channels.
std::optional<Sound> DecodeStream(std::span<const u8> data) {
    const u64 info = FindBlock(data, 0x4000);
    const u64 samples = FindBlock(data, 0x4002);
    if (info == 0 || samples == 0) {
        return std::nullopt;
    }
    const u64 stream = info + 8 + Get<u32>(data, info + 0xC);
    const u64 table = info + 8 + Get<u32>(data, info + 0x1C);
    const u8 encoding = Get<u8>(data, stream);
    if (encoding > static_cast<u8>(Encoding::ImaAdpcm)) {
        return std::nullopt;
    }
    Layout layout;
    layout.encoding = static_cast<Encoding>(encoding);
    layout.file_channels = Get<u8>(data, stream + 2);
    layout.frames = Get<u32>(data, stream + 0xC);
    layout.block_count = Get<u32>(data, stream + 0x10);
    layout.block_bytes = Get<u32>(data, stream + 0x14);
    layout.block_frames = Get<u32>(data, stream + 0x18);
    layout.last_block_bytes = Get<u32>(data, stream + 0x24);
    // Blocks that hold less than they claim would let a small file unpack to gigabytes.
    if (layout.block_frames == 0 ||
        BytesFor(layout.encoding, layout.block_frames) > layout.block_bytes) {
        return std::nullopt;
    }
    const u64 count = std::min<u64>(layout.file_channels, 2);
    for (u64 i = 0; i < count; ++i) {
        const u64 entry = table + Get<u32>(data, table + 8 + i * 8);
        Channel channel;
        channel.start = samples + 8 + Get<u32>(data, stream + 0x34);
        if (!ReadAdpcm(data, entry + Get<u32>(data, entry + 4), layout.encoding, channel)) {
            return std::nullopt;
        }
        layout.channels.push_back(channel);
    }
    return DecodeLayout(data, layout, Get<u32>(data, stream + 4), Get<u8>(data, stream + 1) != 0,
                        Get<u32>(data, stream + 8));
}

} // Anonymous namespace

std::optional<Sound> DecodeWave(std::span<const u8> data) try {
    constexpr u32 ShortMagic = 0x56415743;  // "CWAV"
    constexpr u32 StreamMagic = 0x4D545343; // "CSTM"
    constexpr u16 LittleEndian = 0xFEFF;
    if (Get<u16>(data, 4) != LittleEndian) {
        return std::nullopt;
    }
    switch (Get<u32>(data, 0)) {
    case ShortMagic:
        return DecodeShort(data);
    case StreamMagic:
        return DecodeStream(data);
    default:
        return std::nullopt;
    }
} catch (const std::exception&) {
    // Out of memory
    return std::nullopt;
}

} // namespace Fusion::Launcher
