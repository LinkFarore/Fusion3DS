// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <compare>
#include <cstdlib>
#include <map>
#include <string_view>
#include <utility>
#include <vector>
#include <fmt/format.h>
#include "common/logging/log.h"
#include "fusion/gfx/readbacks.h"
#include "video_core/rasterizer_cache/surface_params.h"

namespace Fusion::Readbacks {

namespace {

using VideoCore::PixelFormat;
using VideoCore::SurfaceParams;

/// So many kinds of readbacks are named in a summary.
constexpr std::size_t MAX_NAMED = 6;

struct Shape {
    u32 width = 0;
    u32 height = 0;
    PixelFormat format = PixelFormat::Invalid;
    bool is_tiled = false;

    auto operator<=>(const Shape&) const = default;
};

/// Readbacks that are counted together.
struct Kind {
    Cause cause = Cause::Memory;
    std::string_view detail; ///< Always a literal
    Shape newest;
    Shape wanted;        ///< Has no width when no picture needs the bytes
    bool is_new = false; ///< Version 0.1.0 did without

    auto operator<=>(const Kind&) const = default;
};

struct Sum {
    u64 count = 0;
    u64 bytes = 0;
    std::chrono::nanoseconds time{};
};

struct State {
    Cause cause = Cause::Memory;
    const SurfaceParams* wanted = nullptr;
    bool is_new = false;
    u32 access_size = 0;
    bool access_is_write = false;

    std::map<Kind, Sum> sums; ///< Since the last summary
    u64 lone_columns = 0;     ///< The same
    u64 count = 0;            ///< Since the program started
};

State state;

Shape ShapeOf(const SurfaceParams& picture) {
    return {picture.width, picture.height, picture.pixel_format, picture.is_tiled};
}

std::string Describe(const Shape& shape) {
    return fmt::format("{}x{} {} {}", shape.width, shape.height,
                       VideoCore::PixelFormatAsString(shape.format),
                       shape.is_tiled ? "tiled" : "linear");
}

std::string_view NameOf(Cause cause) {
    switch (cause) {
    case Cause::Memory:
        return "memory access";
    case Cause::Vertices:
        return "vertices";
    case Cause::Indices:
        return "indices";
    case Cause::TextureCopySource:
        return "source of a texture copy";
    case Cause::TextureCopyGap:
        return "between the rows of a texture copy";
    case Cause::TextureCopyByCpu:
        return "texture copy done by the CPU";
    case Cause::TransferSource:
        return "source of a display transfer";
    case Cause::TransferByCpu:
        return "display transfer done by the CPU";
    case Cause::ColorTarget:
        return "color target of a draw";
    case Cause::DepthTarget:
        return "depth target of a draw";
    case Cause::Texture:
        return "texture of a draw";
    case Cause::Display:
        return "picture for the display";
    case Cause::Everything:
        return "everything is written back";
    }
    return "unknown";
}

/// Says why the graphics card could not copy from the picture that has the bytes to the one that
/// needs them, in the order in which SurfaceParams::CanSubRect and CanReinterpret decide.
std::string_view Difference(const SurfaceParams& newest, const SurfaceParams& wanted) {
    if (&newest == &wanted) {
        return "its own other parts, to load what is missing";
    }
    if (newest.is_tiled != wanted.is_tiled) {
        return "one is tiled, the other is not";
    }
    if (newest.GetFormatBpp() != wanted.GetFormatBpp()) {
        return "pixels of another size";
    }
    if (newest.stride != wanted.stride) {
        return "rows of another length";
    }
    const u32 distance =
        newest.addr > wanted.addr ? newest.addr - wanted.addr : wanted.addr - newest.addr;
    if (distance % (newest.BytesInPixels(newest.stride) * (newest.is_tiled ? 8 : 1)) != 0) {
        return "one begins inside a row of the other";
    }
    if (newest.pixel_format != wanted.pixel_format) {
        return "no conversion between the formats";
    }
    return "only a part of it overlaps";
}

std::string_view AccessName() {
    if (state.access_size > 8) {
        return state.access_is_write ? "a service or a block copy writes"
                                     : "a service or a block copy reads";
    }
    return state.access_is_write ? "the game's code writes" : "the game's code reads";
}

bool IsSet(const char* variable) {
    const char* value = std::getenv(variable);
    if (!value || std::string_view{value} != "1") {
        return false;
    }
    LOG_INFO(HW_GPU, "{} is set", variable);
    return true;
}

} // Anonymous namespace

Scope::Scope(Cause cause) : outer{std::exchange(state.cause, cause)} {}

Scope::~Scope() {
    state.cause = outer;
}

Wanted::Wanted(const SurfaceParams& picture) {
    state.wanted = &picture;
}

Wanted::~Wanted() {
    state.wanted = nullptr;
    state.is_new = false;
}

void NoteAccess(u32 size, bool is_write) {
    state.access_size = size;
    state.access_is_write = is_write;
}

void Note(const SurfaceParams& newest, u32 size, std::chrono::nanoseconds time) {
    Kind kind{.cause = state.cause, .newest = ShapeOf(newest)};
    if (state.wanted) {
        kind.detail = Difference(newest, *state.wanted);
        kind.wanted = ShapeOf(*state.wanted);
        kind.is_new = state.is_new;
    } else if (state.cause == Cause::Memory) {
        kind.detail = AccessName();
    }
    Sum& sum = state.sums[kind];
    sum.count += 1;
    sum.bytes += size;
    sum.time += time;
    state.count += 1;
}

void NoteStricter() {
    state.is_new = true;
}

void NoteLoneColumn() {
    state.lone_columns += 1;
}

Summary Take(u32 refreshes) {
    const auto sums = std::exchange(state.sums, {});
    const u64 lone_columns = std::exchange(state.lone_columns, 0);
    if (refreshes == 0) {
        return {};
    }
    std::vector<std::pair<Kind, Sum>> kinds{sums.begin(), sums.end()};
    std::ranges::stable_sort(kinds, std::ranges::greater{},
                             [](const auto& kind) { return kind.second.time; });

    const auto per_refresh = [refreshes](u64 value) {
        return static_cast<double>(value) / refreshes;
    };
    const auto add = [&](Summary& summary, const Sum& sum) {
        summary.count += per_refresh(sum.count);
        summary.kibibytes += per_refresh(sum.bytes) / 1024.0;
        summary.milliseconds += per_refresh(sum.time.count()) / 1e6;
    };
    Summary all;
    for (std::size_t i = 0; i < kinds.size(); i++) {
        const auto& [kind, sum] = kinds[i];
        add(all, sum);
        if (i >= MAX_NAMED) {
            continue;
        }
        Summary one;
        add(one, sum);
        all.causes +=
            fmt::format("{}{:.2f} x {}", i == 0 ? "" : "; ", one.count, NameOf(kind.cause));
        if (!kind.detail.empty()) {
            all.causes += fmt::format(", {}", kind.detail);
        }
        if (kind.is_new) {
            all.causes += ", not in 0.1.0";
        }
        all.causes += fmt::format(": {}", Describe(kind.newest));
        if (kind.wanted.width != 0) {
            all.causes += fmt::format(" for {}", Describe(kind.wanted));
        }
        all.causes += fmt::format(", {:.0f} KiB, {:.2f} ms", one.kibibytes, one.milliseconds);
    }
    if (kinds.size() > MAX_NAMED) {
        all.causes += fmt::format("; and {} other kinds", kinds.size() - MAX_NAMED);
    }
    if (lone_columns != 0) {
        all.causes += fmt::format("{}{:.2f} columns were copied without one",
                                  kinds.empty() ? "" : "; ", per_refresh(lone_columns));
    }
    return all;
}

u64 Count() {
    return state.count;
}

Options& GetOptions() {
    static Options options{
        .keeps_columns = !IsSet("FUSION3DS_WHOLE_COPIES"),
        .skips_old_fills = !IsSet("FUSION3DS_WHOLE_COPIES") && !IsSet("FUSION3DS_KEEP_OLD_FILLS"),
    };
    return options;
}

} // namespace Fusion::Readbacks
