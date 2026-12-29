// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

// Lives like a game with a texture pack, on the real Vulkan renderer and without a game: a first
// run dumps the textures, a second one shows them, recolored, as a pack. The Khronos validation
// layer says which of the orders to the graphics card are wrong. The environment can set another
// game with LIFE_SEED, and its length with LIFE_FRAMES:
//     LIFE_SEED=7 LIFE_FRAMES=60 tests "A game with a texture pack*"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <optional>
#include <random>
#include <string>
#include <utility>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <fmt/format.h>
#include <lodepng.h>
#include "common/file_util.h"
#include "common/scope_exit.h"
#include "common/settings.h"
#include "core/core.h"
#include "core/memory.h"
#include "tests/fusion/picture_bench.h"
#include "video_core/custom_textures/custom_tex_manager.h"
#include "video_core/gpu.h"
#include "video_core/pica/output_vertex.h"
#include "video_core/pica/pica_core.h"
#include "video_core/rasterizer_interface.h"
#include "video_core/renderer_base.h"

namespace {

using Pica::FramebufferRegs;
using Pica::TexturingRegs;
using TextureFormat = TexturingRegs::TextureFormat;
using TextureType = TexturingRegs::TextureConfig::TextureType;

u32 Env(const char* name, u32 fallback) {
    const char* const text = std::getenv(name);
    return text ? static_cast<u32>(std::strtoul(text, nullptr, 0)) : fallback;
}

// The textures are in slots, which the game uses again and again
constexpr PAddr SLOTS_AT = 0x24000000;
constexpr u32 SLOT_SIZE = 0x60000;
constexpr u32 SLOTS = 96;
constexpr PAddr TARGETS_AT = 0x27000000;
constexpr u32 TARGET_SIZE = 0x80000;
constexpr u32 TARGETS = 10;
constexpr u32 TEXTURES = 240;

u32 BitsOf(TextureFormat format) {
    switch (format) {
    case TextureFormat::ETC1:
        return 4;
    case TextureFormat::ETC1A4:
        return 8;
    default:
        return TexturingRegs::NibblesPerPixel(format) * 4;
    }
}

struct Texture {
    u32 slot;
    u32 width;
    u32 height;
    u32 levels;
    TextureFormat format;
    u32 content; ///< Nothing but zeros for 0
    bool is_cube;

    u32 LevelBytes(u32 level) const {
        return (width >> level) * (height >> level) * BitsOf(format) / 8;
    }
    u32 Bytes() const {
        u32 bytes = 0;
        for (u32 level = 0; level < levels; level++) {
            bytes += LevelBytes(level);
        }
        return bytes;
    }
    PAddr At(u32 face = 0) const {
        return SLOTS_AT + slot * SLOT_SIZE + face * Bytes();
    }
};

struct Target {
    PAddr color;
    PAddr depth;
    u32 width;
    u32 height;
    FramebufferRegs::ColorFormat color_format;
    FramebufferRegs::DepthFormat depth_format;
    u32 ColorBytes() const {
        return width * height * FramebufferRegs::BytesPerColorPixel(color_format);
    }
    u32 DepthBytes() const {
        return width * height * FramebufferRegs::BytesPerDepthPixel(depth_format);
    }
};

class Game {
public:
    explicit Game(Fusion::Bench::Bench& bench_, u32 seed) : bench{bench_}, random{seed} {
        MakeThings();
    }

    void Run(u32 frames) {
        for (u32 frame = 0; frame < frames; frame++) {
            Frame(frame);
            bench.Refresh();
        }
    }

private:
    u32 Roll(u32 end) {
        return random() % end;
    }
    template <typename T, std::size_t N>
    T OneOf(const std::array<T, N>& all) {
        return all[Roll(N)];
    }

    void MakeThings();
    void Frame(u32 frame);
    void Load(const Texture& texture, bool is_new = false);
    void Write(PAddr at, u32 bytes, u32 content);
    void Draw(const Target& target);
    void Fill(PAddr at, u32 bytes, u32 value, u32 bits);
    void Transfer(const Target& from, PAddr to, bool linear, FramebufferRegs::ColorFormat format,
                  u32 width, u32 height);
    void CopyColumn();
    void Disturb();
    void SetTexture(TexturingRegs::TextureConfig& config, const Texture& texture, u32 levels);

    Fusion::Bench::Bench& bench;
    std::mt19937 random;
    std::vector<Texture> textures;
    std::vector<u32> scene;
    std::vector<Target> targets;
    std::map<u32, u32> in_slot; ///< The number of the texture in a slot plus 1, or 0
    std::optional<u32> changed; ///< The next draw is with this texture
    u32 columns = 0;            ///< How many were copied
};

void Game::MakeThings() {
    for (u32 i = 0; i < TEXTURES; i++) {
        Texture texture{};
        texture.slot = Roll(SLOTS);
        texture.format = static_cast<TextureFormat>(Roll(14));
        texture.is_cube = Roll(8) == 0;
        if (texture.is_cube) {
            texture.width = texture.height = 8u << Roll(4);
        } else {
            texture.width = 8u << Roll(6);
            texture.height = Roll(3) ? texture.width : 8u << Roll(6);
        }
        const u32 smallest = std::min(texture.width, texture.height);
        // The smallest level has 8 pixels
        texture.levels = Roll(3) ? 1 + Roll(std::bit_width(smallest / 8)) : 1;
        texture.content = Roll(12) == 0 ? 0 : 1 + i;
        if (texture.Bytes() * (texture.is_cube ? 6 : 1) > SLOT_SIZE) {
            continue;
        }
        textures.push_back(texture);
    }
    for (u32 i = 0; i < TARGETS; i++) {
        Target target{};
        target.color = TARGETS_AT + i * 2 * TARGET_SIZE;
        target.depth = target.color + TARGET_SIZE;
        target.color_format = static_cast<FramebufferRegs::ColorFormat>(Roll(5));
        target.depth_format =
            OneOf(std::array{FramebufferRegs::DepthFormat::D16, FramebufferRegs::DepthFormat::D24,
                             FramebufferRegs::DepthFormat::D24S8});
        if (i < 3) {
            target.width = 240;
            target.height = i == 2 ? 320 : 400;
        } else {
            target.width = 16u << Roll(5);
            target.height = Roll(2) ? target.width : 16u << Roll(5);
            if (i >= TARGETS / 2) {
                // The game draws a texture, and uses its place for others too
                target.color = SLOTS_AT + Roll(SLOTS) * SLOT_SIZE;
                if (Roll(3) == 0) {
                    target.depth = SLOTS_AT + Roll(SLOTS) * SLOT_SIZE;
                }
                Texture texture{};
                texture.slot = (target.color - SLOTS_AT) / SLOT_SIZE;
                texture.width = target.width;
                texture.height = target.height;
                texture.levels = 1;
                texture.format = static_cast<TextureFormat>(target.color_format);
                texture.content = Roll(2) ? 0 : 1000 + i;
                textures.push_back(texture);
            }
        }
        targets.push_back(target);
    }
}

void Game::Write(PAddr at, u32 bytes, u32 content) {
    auto& system = bench.System();
    system.GPU().Renderer().Rasterizer()->InvalidateRegion(at, bytes);
    u8* const data = system.Memory().GetPhysicalPointer(at);
    if (content == 0) {
        std::memset(data, 0, bytes);
        return;
    }
    std::mt19937 noise{content * 7919 + bytes};
    for (u32 i = 0; i + 4 <= bytes; i += 4) {
        const u32 value = noise();
        std::memcpy(data + i, &value, 4);
    }
}

void Game::Load(const Texture& texture, bool is_new) {
    if (is_new) {
        // The memory was given back, and all of it is another thing now
        bench.System().GPU().Renderer().Rasterizer()->InvalidateRegion(texture.At(), SLOT_SIZE);
    }
    for (u32 face = 0; face < (texture.is_cube ? 6u : 1u); face++) {
        u32 at = texture.At(face);
        for (u32 level = 0; level < texture.levels; level++) {
            const u32 bytes = texture.LevelBytes(level);
            Write(at, bytes, texture.content ? texture.content * 64 + face * 8 + level : 0);
            at += bytes;
        }
    }
}

void Game::Fill(PAddr at, u32 bytes, u32 value, u32 bits) {
    Pica::MemoryFillConfig fill{};
    fill.address_start = at / 8;
    fill.address_end = (at + bytes) / 8;
    fill.value_32bit = value;
    fill.fill_24bit.Assign(bits == 24);
    fill.fill_32bit.Assign(bits == 32);
    bench.System().GPU().ReplayFill(fill);
}

void Game::Transfer(const Target& from, PAddr to, bool linear, FramebufferRegs::ColorFormat format,
                    u32 width, u32 height) {
    Pica::DisplayTransferConfig transfer;
    std::memset(static_cast<void*>(&transfer), 0, sizeof(transfer));
    transfer.input_address = from.color / 8;
    transfer.output_address = to / 8;
    transfer.input_width.Assign(from.width);
    transfer.input_height.Assign(from.height);
    transfer.output_width.Assign(width);
    transfer.output_height.Assign(height);
    transfer.input_format.Assign(static_cast<Pica::PixelFormat>(from.color_format));
    transfer.output_format.Assign(static_cast<Pica::PixelFormat>(format));
    transfer.dont_swizzle.Assign(!linear);
    bench.System().GPU().ReplayTransfer(transfer);
}

/// Copies columns or a whole picture from one place to another as they are
void Game::CopyColumn() {
    std::vector<const Texture*> all;
    for (const auto& [slot, texture] : in_slot) {
        if (texture && !textures[texture - 1].is_cube && textures[texture - 1].levels == 1) {
            all.push_back(&textures[texture - 1]);
        }
    }
    if (all.size() < 2) {
        return;
    }
    const Texture& from = *all[Roll(all.size())];
    const Texture& to = *all[Roll(all.size())];
    // Of tiles, in bytes
    const u32 from_row = from.width * BitsOf(from.format);
    const u32 to_row = to.width * BitsOf(to.format);
    if (&from == &to || from.format != to.format) {
        return;
    }
    Pica::DisplayTransferConfig copy;
    std::memset(static_cast<void*>(&copy), 0, sizeof(copy));
    copy.is_texture_copy.Assign(1);
    copy.input_address = from.At() / 8;
    copy.output_address = to.At() / 8;
    if (from.width == to.width && from.height == to.height && Roll(2)) {
        copy.texture_copy.size = from.LevelBytes(0);
    } else if (from.width >= 16 && to_row >= from_row) {
        const u32 column = from_row / 2;
        const u32 rows = std::min(from.height, to.height) / 8;
        copy.texture_copy.size = column * rows;
        copy.output_address = (to.At() + columns++ % (to_row / column) * column) / 8;
        copy.texture_copy.input_width.Assign(column / 16);
        copy.texture_copy.input_gap.Assign((from_row - column) / 16);
        copy.texture_copy.output_width.Assign(column / 16);
        copy.texture_copy.output_gap.Assign((to_row - column) / 16);
    } else {
        return;
    }
    bench.System().GPU().ReplayTransfer(copy);
}

void Game::SetTexture(TexturingRegs::TextureConfig& config, const Texture& texture, u32 levels) {
    config.width.Assign(texture.width);
    config.height.Assign(texture.height);
    config.address.Assign(texture.At() / 8);
    config.mag_filter.Assign(TexturingRegs::TextureConfig::Linear);
    config.min_filter.Assign(TexturingRegs::TextureConfig::Linear);
    config.mip_filter.Assign(TexturingRegs::TextureConfig::Linear);
    config.wrap_s.Assign(static_cast<TexturingRegs::TextureConfig::WrapMode>(Roll(4)));
    config.wrap_t.Assign(static_cast<TexturingRegs::TextureConfig::WrapMode>(Roll(4)));
    config.lod.max_level.Assign(levels - 1);
}

void Game::Draw(const Target& target) {
    auto& gpu = bench.System().GPU();
    auto& pica = gpu.PicaCore();
    auto& regs = pica.regs.internal;
    std::memset(&regs.framebuffer, 0, sizeof(regs.framebuffer));
    std::memset(&regs.rasterizer, 0, sizeof(regs.rasterizer));
    std::memset(&regs.texturing, 0, sizeof(regs.texturing));
    auto& frame = regs.framebuffer.framebuffer;
    frame.color_buffer_address.Assign(target.color / 8);
    frame.depth_buffer_address.Assign(target.depth / 8);
    frame.allow_color_write.Assign(0xF);
    frame.color_format.Assign(target.color_format);
    frame.depth_format.Assign(target.depth_format);
    frame.width.Assign(target.width);
    frame.height.Assign(target.height - 1);
    auto& merger = regs.framebuffer.output_merger;
    merger.alphablend_enable.Assign(1);
    merger.alpha_blending.factor_source_rgb.Assign(FramebufferRegs::BlendFactor::One);
    merger.alpha_blending.factor_source_a.Assign(FramebufferRegs::BlendFactor::One);
    merger.red_enable.Assign(1);
    merger.green_enable.Assign(1);
    merger.blue_enable.Assign(1);
    merger.alpha_enable.Assign(1);
    const bool is_shadow =
        target.color_format == FramebufferRegs::ColorFormat::RGBA8 && Roll(8) == 0;
    if (is_shadow) {
        merger.fragment_operation_mode.Assign(FramebufferRegs::FragmentOperationMode::Shadow);
    } else if (Roll(3)) {
        frame.allow_depth_stencil_write.Assign(3);
        merger.depth_test_enable.Assign(1);
        merger.depth_test_func.Assign(FramebufferRegs::CompareFunc::Always);
        merger.depth_write_enable.Assign(Roll(2));
    }
    const auto f24 = [](float value) { return Pica::f24::FromFloat32(value); };
    const auto bits = [](float value) {
        const u32 raw = std::bit_cast<u32>(value);
        return (raw >> 31) << 23 | (((raw >> 23) & 0xFF) - 127 + 63) << 16 | (raw & 0x7FFFFF) >> 7;
    };
    regs.rasterizer.viewport_size_x.Assign(bits(target.width / 2.0f));
    regs.rasterizer.viewport_size_y.Assign(bits(target.height / 2.0f));
    regs.rasterizer.viewport_depth_range.Assign(bits(-1.0f));
    regs.lighting.disable.Assign(1);

    auto& texturing = regs.texturing;
    using Tev = TexturingRegs::TevStageConfig;
    const auto stage = [](Tev& tev, Tev::Source source) {
        tev.color_source1.Assign(Tev::Source::Previous);
        tev.color_source2.Assign(source);
        tev.alpha_source1.Assign(Tev::Source::Previous);
        tev.alpha_source2.Assign(source);
        tev.color_op.Assign(Tev::Operation::Add);
        tev.alpha_op.Assign(Tev::Operation::Add);
    };
    for (Tev* tev : {&texturing.tev_stage0, &texturing.tev_stage1, &texturing.tev_stage2,
                     &texturing.tev_stage3, &texturing.tev_stage4, &texturing.tev_stage5}) {
        tev->color_source1.Assign(Tev::Source::Previous);
        tev->alpha_source1.Assign(Tev::Source::Previous);
    }
    texturing.tev_stage0.color_source1.Assign(Tev::Source::PrimaryColor);
    texturing.tev_stage0.alpha_source1.Assign(Tev::Source::PrimaryColor);
    const u32 units = Roll(4);
    for (u32 unit = 0; unit < units; unit++) {
        const u32 any = scene[Roll(scene.size())];
        const Texture* texture = &textures[std::exchange(changed, {}).value_or(any)];
        while (texture->is_cube && unit != 0) {
            texture = &textures[scene[Roll(scene.size())]];
        }
        // What another texture has put there goes
        const u32 index = static_cast<u32>(texture - textures.data());
        if (in_slot[texture->slot] != index + 1) {
            in_slot[texture->slot] = index + 1;
            Load(*texture, true);
        }
        const u32 levels = Roll(8) == 0 ? 1 + Roll(texture->levels) : texture->levels;
        if (unit == 0) {
            texturing.main_config.texture0_enable.Assign(1);
            SetTexture(texturing.texture0, *texture, levels);
            texturing.texture0_format.Assign(texture->format);
            if (texture->is_cube) {
                texturing.texture0.type.Assign(TextureType::TextureCube);
                for (u32 face = 1; face < 6; face++) {
                    texturing.cube_address[face - 1].Assign(texture->At(face) / 8 & 0x3FFFFF);
                }
            } else if (texture->format == TextureFormat::RGBA8 && Roll(4) == 0) {
                texturing.texture0.type.Assign(TextureType::Shadow2D);
                texturing.texture0.mag_filter.Assign(TexturingRegs::TextureConfig::Nearest);
                texturing.texture0.min_filter.Assign(TexturingRegs::TextureConfig::Nearest);
                texturing.texture0.mip_filter.Assign(TexturingRegs::TextureConfig::Nearest);
            }
            stage(texturing.tev_stage1, Tev::Source::Texture0);
        } else if (unit == 1) {
            texturing.main_config.texture1_enable.Assign(1);
            SetTexture(texturing.texture1, *texture, levels);
            texturing.texture1_format.Assign(texture->format);
            stage(texturing.tev_stage2, Tev::Source::Texture1);
        } else {
            texturing.main_config.texture2_enable.Assign(1);
            SetTexture(texturing.texture2, *texture, levels);
            texturing.texture2_format.Assign(texture->format);
            stage(texturing.tev_stage3, Tev::Source::Texture2);
        }
    }
    pica.dirty_regs.SetAllDirty();

    auto* const rasterizer = gpu.Renderer().Rasterizer();
    std::array<Pica::OutputVertex, 3> vertices;
    std::memset(static_cast<void*>(vertices.data()), 0, sizeof(vertices));
    for (std::size_t i = 0; i < vertices.size(); ++i) {
        const float x = -1.0f + 2.0f * Roll(256) / 255.0f;
        const float y = -1.0f + 2.0f * Roll(256) / 255.0f;
        vertices[i].pos = {f24(x), f24(y), f24(-0.5f), f24(1.0f)};
        vertices[i].quat.w = f24(1.0f);
        vertices[i].color = {f24(0.5f), f24(0.25f), f24(0.1f * i), f24(1.0f)};
        vertices[i].tc0 = {f24(x), f24(y)};
        vertices[i].tc1 = {f24(y), f24(x)};
        vertices[i].tc2 = {f24(x), f24(-y)};
    }
    rasterizer->AddTriangle(vertices[0], vertices[1], vertices[2]);
    rasterizer->DrawTriangles();
}

/// Something that games do between two draws
void Game::Disturb() {
    const Texture& texture = textures[scene[Roll(scene.size())]];
    const u32 now = in_slot[texture.slot];
    if (now == 0) {
        return;
    }
    const Texture& there = textures[now - 1];
    changed = now - 1;
    switch (Roll(7)) {
    case 0: // The same once more
        Load(there);
        break;
    case 1: { // One level of it once more
        const u32 level = Roll(there.levels);
        u32 at = there.At();
        for (u32 i = 0; i < level; i++) {
            at += there.LevelBytes(i);
        }
        Write(at, there.LevelBytes(level), there.content ? there.content * 64 + level : 0);
        break;
    }
    case 2: { // The largest is another one now
        Write(there.At(), there.LevelBytes(0), 5000 + Roll(8));
        break;
    }
    case 3: { // Some rows
        const u32 rows = there.height / 8;
        const u32 row = there.LevelBytes(0) / rows;
        Write(there.At() + Roll(rows) * row, row, 6000);
        break;
    }
    case 4: { // A few bytes, as the program does it
        const PAddr at = there.At() + Roll(there.LevelBytes(0) / 4) * 4;
        bench.System().GPU().Renderer().Rasterizer()->FlushAndInvalidateRegion(at, 4);
        break;
    }
    case 5: // Read by the program
        bench.System().GPU().Renderer().Rasterizer()->FlushRegion(there.At(), there.Bytes());
        break;
    default: // Filled
        Fill(there.At(), Common::AlignDown(there.LevelBytes(0), 16), Roll(2) ? 0 : 0xFF00FF00,
             OneOf(std::array{16u, 24u, 32u}));
        break;
    }
}

void Game::Frame(u32 frame) {
    if (frame % 12 == 0 || scene.empty()) {
        scene.clear();
        const u32 count = 20 + Roll(60);
        for (u32 i = 0; i < count; i++) {
            scene.push_back(Roll(textures.size()));
        }
        // One that is no cube map
        scene.push_back(textures.size() - 1);
    }
    const u32 passes = 1 + Roll(3);
    for (u32 pass = 0; pass < passes; pass++) {
        const Target target = targets[Roll(targets.size())];
        for (const PAddr at : {target.color, target.depth}) {
            if (at >= SLOTS_AT && at < SLOTS_AT + SLOTS * SLOT_SIZE) {
                in_slot[(at - SLOTS_AT) / SLOT_SIZE] = 0;
            }
        }
        if (Roll(3)) {
            Fill(target.color, target.ColorBytes(), Roll(2) ? 0 : 0x80808080,
                 FramebufferRegs::BytesPerColorPixel(target.color_format) * 8);
            Fill(target.depth, target.DepthBytes(), 0,
                 FramebufferRegs::BytesPerDepthPixel(target.depth_format) * 8);
        }
        const u32 draws = 4 + Roll(20);
        for (u32 draw = 0; draw < draws; draw++) {
            Draw(target);
            if (Roll(4) == 0) {
                Disturb();
            }
            if (Roll(12) == 0) {
                CopyColumn();
            }
        }
        if (Roll(2)) {
            // Into a screen, or into a texture
            Transfer(target, TARGETS_AT + 2 * TARGETS * TARGET_SIZE, true, target.color_format,
                     target.width, target.height);
        } else {
            const u32 index = Roll(textures.size());
            const Texture& texture = textures[index];
            if (texture.format <= TextureFormat::RGBA4 && texture.levels == 1 &&
                texture.width <= target.width && texture.height <= target.height &&
                !texture.is_cube && texture.width >= 64 && texture.height >= 16) {
                if (in_slot[texture.slot] != index + 1) {
                    in_slot[texture.slot] = index + 1;
                    Load(texture, true);
                }
                Transfer(target, texture.At(), false,
                         static_cast<FramebufferRegs::ColorFormat>(texture.format), texture.width,
                         texture.height);
            }
        }
    }
}

/// What a pack does with the sizes of the game's pictures
enum class Sizes { Same, Twice, Mixed };

/// Swaps the colors of all pictures. Returns how many there are.
u32 MakePack(const std::filesystem::path& from, const std::filesystem::path& to, Sizes sizes) {
    std::filesystem::create_directories(to);
    u32 number = 0;
    for (const auto& entry : std::filesystem::directory_iterator{from}) {
        const auto name = entry.path().filename();
        if (entry.path().extension() != ".png") {
            std::filesystem::copy_file(entry.path(), to / name);
            continue;
        }
        std::vector<u8> pixels;
        u32 width = 0;
        u32 height = 0;
        REQUIRE(lodepng::decode(pixels, width, height, entry.path().string()) == 0);
        for (std::size_t i = 0; i < pixels.size(); i += 4) {
            std::swap(pixels[i], pixels[i + 2]);
            pixels[i + 1] = 255 - pixels[i + 1];
        }
        const u32 way = sizes == Sizes::Mixed ? number % 3 : static_cast<u32>(sizes);
        if (way == 1) {
            std::vector<u8> larger(pixels.size() * 4);
            for (u32 y = 0; y < height * 2; y++) {
                for (u32 x = 0; x < width * 2; x++) {
                    std::memcpy(&larger[(y * width * 2 + x) * 4],
                                &pixels[(y / 2 * width + x / 2) * 4], 4);
                }
            }
            pixels = std::move(larger);
            width *= 2;
            height *= 2;
        } else if (way == 2) {
            // So small that it hides what the game draws with it
            pixels.resize(4);
            width = height = 1;
        }
        number++;
        REQUIRE(lodepng::encode((to / name).string(), pixels, width, height) == 0);
    }
    return number;
}

enum class Loading { AtOnce, Preloaded, Later };

struct Way {
    u32 seed;
    Loading loading;
    u16 scale;
    Settings::TextureFilter filter;
    Sizes sizes;
};

/// Runs the game and returns what the validation layer said about it.
std::string Live(const Way& way, u32 frames, bool has_pack) {
    auto& values = Settings::values;
    values.dump_textures = !has_pack;
    values.custom_textures = has_pack;
    values.async_custom_loading = way.loading == Loading::Later;
    values.texture_filter = way.filter;
    values.renderer_debug = true;
    values.instant_debug_log = true;
    SCOPE_EXIT({
        values.dump_textures = false;
        values.custom_textures = false;
        values.async_custom_loading = true;
        values.resolution_factor = 1;
        values.texture_filter = Settings::TextureFilter::NoFilter;
        values.renderer_debug = false;
        values.instant_debug_log = false;
    });
    std::string problem;
    const auto bench = Fusion::Bench::Bench::Create(Fusion::Bench::Api::Vulkan, problem);
    INFO(problem);
    REQUIRE(bench);
    if (bench->Log().rfind("VK_LAYER_KHRONOS_validation is not available") != std::string::npos) {
        SKIP("the validation layer is not installed");
    }
    // It still has what was said about the ways before
    const std::size_t log_before = bench->Log().size();
    if (has_pack && way.loading == Loading::Preloaded) {
        const std::atomic_bool stop{};
        bench->System().CustomTexManager().PreloadTextures(stop, {});
    }
    bench->ShowDrawing(way.scale);
    Game{*bench, way.seed}.Run(frames);

    const std::string log = bench->Log();
    std::string said;
    for (std::size_t at = log_before; (at = log.find("VUID-", at)) != std::string::npos;) {
        const std::size_t end = log.find('\n', at);
        said += log.substr(at, end - at) + '\n';
        at = end;
    }
    return said;
}

TEST_CASE("A game with a texture pack tells the graphics card nothing wrong", "[.driver]") {
    using Filter = Settings::TextureFilter;
    // At once and at the internal resolution 3 is how Mario Kart 7 lost the graphics card
    Way way = GENERATE(Way{1, Loading::AtOnce, 3, Filter::NoFilter, Sizes::Same},
                       Way{2, Loading::Preloaded, 3, Filter::NoFilter, Sizes::Twice},
                       Way{3, Loading::Later, 1, Filter::NoFilter, Sizes::Mixed},
                       Way{4, Loading::AtOnce, 1, Filter::NoFilter, Sizes::Mixed},
                       Way{5, Loading::Later, 3, Filter::Anime4K, Sizes::Same},
                       Way{6, Loading::AtOnce, 2, Filter::xBRZ, Sizes::Twice});
    way.seed = Env("LIFE_SEED", way.seed);
    const u32 frames = Env("LIFE_FRAMES", 20);
    CAPTURE(way.seed, way.loading, way.scale, way.filter, way.sizes);

    const std::filesystem::path user =
        std::filesystem::temp_directory_path() / "fusion3ds-picture-bench";
    std::filesystem::remove_all(user / "dump");
    std::filesystem::remove_all(user / "load");
    const std::string without = Live(way, frames, false);
    CHECK(without == "");

    const std::filesystem::directory_iterator dumped{user / "dump/textures"};
    REQUIRE(dumped != std::filesystem::directory_iterator{});
    const std::filesystem::path from = dumped->path();
    CHECK(MakePack(from, user / "load/textures" / from.filename(), way.sizes) > 50);
    const std::string with = Live(way, frames, true);
    CHECK(with == "");
    std::filesystem::remove_all(user / "dump");
    std::filesystem::remove_all(user / "load");
}

} // Anonymous namespace
