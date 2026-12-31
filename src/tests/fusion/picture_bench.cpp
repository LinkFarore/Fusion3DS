// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <functional>
#include <numbers>
#include <span>
#include <sstream>
#include <stdexcept>
#include <unordered_map>
#include <utility>
#include <vector>
#include <fmt/format.h>
#include <lodepng.h>
#include "common/file_util.h"
#include "common/logging/backend.h"
#include "common/logging/filter.h"
#include "common/settings.h"
#include "core/core.h"
#include "core/dumping/backend.h"
#include "core/frontend/applets/default_applets.h"
#include "core/frontend/image_interface.h"
#include "core/hle/service/service.h"
#include "core/memory.h"
#include "fusion/gfx/rounder.h"
#include "fusion/headless/headless_input.h"
#include "tests/fusion/picture_bench.h"
#include "tests/fusion/picture_bench_window.h"
#include "video_core/gpu.h"
#include "video_core/pica/output_vertex.h"
#include "video_core/pica/pica_core.h"
#include "video_core/rasterizer_interface.h"
#include "video_core/renderer_base.h"

#ifndef ENABLE_FFMPEG
// The rest of the program only has these if it can record videos.
VideoDumper::Backend::~Backend() = default;
VideoDumper::NullBackend::~NullBackend() = default;
#endif

namespace Fusion::Bench {

namespace {

/// The console holds its screens turned: a row of memory is a column of the picture, from the
/// bottom to the top.
constexpr u32 ScreenHeight = 240;
constexpr u32 TopWidth = 400;
constexpr u32 BottomWidth = 320;

/// Where the pictures are in the console's video memory
constexpr PAddr DrawnAt = Memory::VRAM_PADDR;
constexpr PAddr LeftAt = Memory::VRAM_PADDR + 0x100000;
constexpr PAddr RightAt = Memory::VRAM_PADDR + 0x180000;
constexpr PAddr BottomAt = Memory::VRAM_PADDR + 0x200000;
constexpr PAddr UnseenAt = Memory::VRAM_PADDR + 0x280000;
constexpr PAddr CubeAt = Memory::VRAM_PADDR + 0x300000;

/// Puts settings back as they were. The log is written by a thread of its own that reads settings,
/// so they get their old values one by one instead of being made anew.
class KeptSettings {
public:
    template <typename... Setting>
    void Keep(Setting&... settings) {
        (put_back.emplace_back([&settings, before = settings.GetValue()] { settings = before; }),
         ...);
    }
    template <typename Setting, typename Value>
    void Change(Setting& setting, const Value& value) {
        Keep(setting);
        setting = value;
    }

    KeptSettings() = default;
    KeptSettings(const KeptSettings&) = delete;
    KeptSettings& operator=(const KeptSettings&) = delete;
    ~KeptSettings() {
        for (auto put = put_back.rbegin(); put != put_back.rend(); ++put) {
            (*put)();
        }
        Settings::values.lle_modules = lle_modules;
        Settings::values.current_input_profile = input;
        Rounder::most_time = most_time;
    }

private:
    std::vector<std::function<void()>> put_back;
    const std::unordered_map<std::string, bool> lle_modules = Settings::values.lle_modules;
    const Settings::InputProfile input = Settings::values.current_input_profile;
    const float most_time = Rounder::most_time;
};

/// Calls use with all settings that ResetSettings gives their defaults
template <typename Use>
void ForPictureSettings(const Use& use) {
    auto& values = Settings::values;
    use(values.layout_option, values.swap_screen, values.hide_overlay, values.upright_screen,
        values.large_screen_proportion, values.small_screen_position, values.small_screen_place,
        values.screen_pieces, values.screen_gap, values.custom_second_layer_opacity, values.bg_red,
        values.bg_green, values.bg_blue, values.render_3d, values.swap_eyes_3d,
        values.mono_render_option, values.filter_mode, values.pp_shader_name,
        values.anaglyph_shader_name, values.widescreen, values.use_skip_duplicate_frames,
        values.screen_look, values.smooth_motion, values.smooth_models, values.ambient_occlusion,
        values.rim_light, values.sun_shadows, values.sun_direction, values.sun_height,
        values.sun_darkness, values.lighter_effects);
}

/// A program for the console that sleeps for ever: mov r1, #0; ldr r0, =100 ms; svc 0x0A; b.
constexpr std::array<u32, 5> Program = {0xE59F0008, 0xE3A01000, 0xEF00000A, 0xEAFFFFFB, 0x05F5E100};

struct ProgramHeader {
    u32 magic = 0x58534433; // 3DSX
    u16 header_size = 44;
    u16 relocation_header_size = 8;
    u32 format_version = 0;
    u32 flags = 0;
    u32 code_size = sizeof(Program);
    std::array<u32, 6> nothing_else{};
    std::array<u32, 6> relocations{};
};
static_assert(sizeof(ProgramHeader) == 44 + 3 * 8);

Common::Vec3f Gray(float value) {
    return Common::Vec3f::AssignToAll(value);
}

void AddRectangle(Drawing& drawing, float x, float y, float w, float h,
                  const std::array<Common::Vec3f, 4>& colors) {
    const Triangle::Corner a{x, y, colors[0]};
    const Triangle::Corner b{x + w, y, colors[1]};
    const Triangle::Corner c{x, y + h, colors[2]};
    const Triangle::Corner d{x + w, y + h, colors[3]};
    drawing.push_back({{a, b, c}});
    drawing.push_back({{b, d, c}});
}

void AddRectangle(Drawing& drawing, float x, float y, float w, float h,
                  const Common::Vec3f& color) {
    AddRectangle(drawing, x, y, w, h, {color, color, color, color});
}

} // Anonymous namespace

const char* NameOf(Api api) {
    switch (api) {
    case Api::Vulkan:
        return "Vulkan";
    case Api::OpenGL:
        return "OpenGL";
    default:
        return "OpenGL ES";
    }
}

bool Picture::Save(const std::string& path) const {
    return lodepng::encode(path, pixels, width, height, LCT_RGB) == 0;
}

Drawing MakeDrawing(u32 screen_width, float shift) {
    const float w = static_cast<float>(screen_width);
    Drawing drawing;
    // A sky and a meadow
    AddRectangle(drawing, 0, 0, w, 130,
                 {Common::Vec3f{0.16f, 0.36f, 0.78f}, Common::Vec3f{0.10f, 0.22f, 0.62f},
                  Common::Vec3f{0.86f, 0.93f, 1.0f}, Common::Vec3f{0.98f, 0.80f, 0.62f}});
    AddRectangle(drawing, 0, 130, w, 110,
                 {Common::Vec3f{0.52f, 0.76f, 0.30f}, Common::Vec3f{0.36f, 0.62f, 0.22f},
                  Common::Vec3f{0.10f, 0.30f, 0.10f}, Common::Vec3f{0.05f, 0.18f, 0.09f}});
    // Hills that end in long slanted edges
    drawing.push_back({{{{20 + shift, 130, {0.30f, 0.46f, 0.36f}},
                         {110 + shift, 62, {0.66f, 0.78f, 0.72f}},
                         {210 + shift, 130, {0.22f, 0.40f, 0.34f}}}}});
    // A disc with a bright and a dark side
    constexpr int Corners = 40;
    const float cx = w - 92 + shift * 2;
    constexpr float cy = 98;
    for (int i = 0; i < Corners; ++i) {
        const auto corner = [&](int at) {
            const float angle = 2 * std::numbers::pi_v<float> * at / Corners;
            const float light = 0.5f - 0.5f * std::sin(angle);
            return Triangle::Corner{cx + 44 * std::cos(angle),
                                    cy + 44 * std::sin(angle),
                                    {0.45f + 0.55f * light, 0.05f + 0.50f * light, 0.05f}};
        };
        drawing.push_back(
            {{Triangle::Corner{cx - 10, cy - 14, {1.0f, 0.85f, 0.45f}}, corner(i), corner(i + 1)}});
    }
    // Eight plain colors and eight grays
    for (int i = 0; i < 8; ++i) {
        const Common::Vec3f color{i & 1 ? 1.0f : 0.0f, i & 2 ? 1.0f : 0.0f, i & 4 ? 1.0f : 0.0f};
        AddRectangle(drawing, 16.0f + i * 14, 148, 14, 16, color);
        AddRectangle(drawing, 16.0f + i * 14, 164, 14, 16, Gray(i / 7.0f));
    }
    // From black to white without a step
    AddRectangle(drawing, 16, 184, 112, 8, {Gray(0), Gray(1), Gray(0), Gray(1)});
    // Lines one and two pixels wide, single pixels and a checkerboard, as in writing and icons
    AddRectangle(drawing, 150, 148, 76, 44, Gray(0.95f));
    for (int i = 0; i < 9; ++i) {
        AddRectangle(drawing, 154.0f + i * 4, 152, i % 3 == 0 ? 2.0f : 1.0f, 16, Gray(0.05f));
        AddRectangle(drawing, 194, 152.0f + i * 2, 28, 1, {0.1f, 0.1f, 0.6f});
    }
    for (int y = 0; y < 8; ++y) {
        for (int x = 0; x < 16; ++x) {
            if ((x + y) % 2 == 0) {
                AddRectangle(drawing, 154.0f + x, 176.0f + y, 1, 1, {0.8f, 0.0f, 0.1f});
            }
            if ((x * 5 + y * 3) % 7 == 0) {
                AddRectangle(drawing, 180.0f + x, 176.0f + y, 1, 1, Gray(0.0f));
            }
        }
    }
    // A mark in each corner, so that a picture that is turned or cut off stands out
    AddRectangle(drawing, 0, 0, 6, 6, {1, 0, 0});
    AddRectangle(drawing, w - 6, 0, 6, 6, {0, 1, 0});
    AddRectangle(drawing, 0, 234, 6, 6, {0, 0, 1});
    AddRectangle(drawing, w - 6, 234, 6, 6, {1, 1, 0});
    return drawing;
}

Layout::FramebufferLayout WholeScreen(bool bottom, u32 width, u32 height, bool upright) {
    const Common::Rectangle<u32> all{0, 0, width, height};
    Layout::FramebufferLayout layout{
        .width = width,
        .height = height,
        .top_screen_enabled = !bottom,
        .bottom_screen_enabled = bottom,
        .top_screen = all,
        .bottom_screen = all,
        .is_rotated = !upright,
    };
    layout.render_3d_mode = Settings::StereoRenderOption::Off;
    return layout;
}

class Bench::Impl {
public:
    KeptSettings kept; ///< First, so that all else is gone before it puts the settings back
    Core::System& system = Core::System::GetInstance();
    std::unique_ptr<BenchWindow> window;
    std::string folder;
    std::unique_ptr<Frontend::GraphicsContext::Scoped> current;
    bool plays = false; ///< The console plays a program that was given to it.

    void Draw(const Drawing& drawing, PAddr output, u32 length, bool with_cube = false);
};

namespace {

void SetSettings(KeptSettings& kept, Api api, bool present_thread, bool plays) {
    auto& values = Settings::values;
    ForPictureSettings([&](auto&... settings) { kept.Keep(settings...); });
    kept.Keep(values.resolution_factor);
    kept.Change(values.graphics_api,
                api == Api::Vulkan ? Settings::GraphicsAPI::Vulkan : Settings::GraphicsAPI::OpenGL);
    kept.Change(values.use_gles, api == Api::OpenGLES);
    kept.Change(values.use_disk_shader_cache, false);
    kept.Change(values.use_cpu_jit, plays);
    kept.Change(values.frame_limit, 0);
    kept.Change(values.async_presentation, present_thread);
    kept.Change(values.output_type, AudioCore::SinkType::Null);
    kept.Change(values.input_type, AudioCore::InputType::Null);
    kept.Change(values.async_fs_operations, false);
    kept.Change(values.init_clock, Settings::InitClock::FixedTime);
    if (plays) {
        // Nothing may depend on chance or on how fast this machine is.
        kept.Change(values.init_ticks_type, Settings::InitTicks::Fixed);
        kept.Change(values.init_ticks_override, 0);
        kept.Change(values.deterministic_async_operations, true);
        kept.Change(values.async_shader_compilation, false);
        kept.Change(values.lle_applets, false);
        kept.Change(values.audio_emulation, Settings::AudioEmulation::HLE);
        kept.Change(values.layout_option, Settings::LayoutOption::SingleScreen);
    }
    for (const auto& service_module : Service::service_module_map) {
        values.lle_modules.emplace(service_module.name, false);
    }
}

} // Anonymous namespace

std::unique_ptr<Bench> Bench::Create(Api api, std::string& problem, bool present_thread,
                                     const PlayedProgram* played) {
    auto impl = std::make_unique<Impl>();
    impl->window = api == Api::Vulkan ? MakeVulkanWindow(problem)
                                      : MakeOpenGLWindow(api == Api::OpenGLES, problem);
    if (!impl->window) {
        return nullptr;
    }
    // Nothing of the player's own is touched.
    impl->folder = (std::filesystem::temp_directory_path() / "fusion3ds-picture-bench/").string();
    if (!FileUtil::CreateFullPath(impl->folder) || !FileUtil::IsDirectory(impl->folder)) {
        problem = "could not make the folder " + impl->folder;
        return nullptr;
    }
    FileUtil::SetUserPath(impl->folder);
    static const bool logging = [] {
        Common::Log::Initialize();
        Common::Log::Filter filter;
        filter.ParseFilterString("*:Info");
        Common::Log::SetGlobalFilter(filter);
        Common::Log::Start();
        return true;
    }();
    static_cast<void>(logging);

    impl->plays = played != nullptr;
    const std::string program = played ? played->path : impl->folder + "waits.3dsx";
    if (!played) {
        FileUtil::IOFile file{program, "wb"};
        const ProgramHeader header{};
        file.WriteObject(header);
        file.WriteArray(Program.data(), Program.size());
    }

    SetSettings(impl->kept, api, present_thread, impl->plays);
    if (played) {
        Headless::ScriptedInput::Install();
        std::istringstream buttons{played->buttons};
        if (const auto wrong = Headless::ScriptedInput::Read(buttons); !wrong.empty()) {
            throw std::runtime_error("the buttons to press: " + wrong);
        }
        Headless::ScriptedInput::SetFrame(0);
    }
    auto& system = impl->system;
    Frontend::RegisterDefaultApplets(system);
    system.RegisterImageInterface(std::make_shared<Frontend::ImageInterface>());
    system.ApplySettings();
    impl->current = std::make_unique<Frontend::GraphicsContext::Scoped>(*impl->window);
    if (const auto result = system.Load(*impl->window, program);
        result != Core::System::ResultStatus::Success) {
        problem = fmt::format("the console did not start, error {} {}", static_cast<int>(result),
                              system.GetStatusDetails());
        if (played) {
            throw std::runtime_error(problem);
        }
        return nullptr;
    }
    system.RegisterCoreLoopThreadId();
    system.GPU().Renderer().Rasterizer()->LoadDefaultDiskResources(false, {});
    impl->window->Watch(system);
    return std::unique_ptr<Bench>(new Bench{std::move(impl)});
}

Bench::Bench(std::unique_ptr<Impl> impl_) : impl{std::move(impl_)} {
    if (!impl->plays) {
        ShowDrawing(1);
    }
}

Bench::~Bench() {
    ResetSettings();
    impl->window->StopWatching();
    impl->system.Shutdown();
    // Its pictures belong to the context, which is still there.
    impl->window->mailbox.reset();
}

Core::System& Bench::System() {
    return impl->system;
}

void Bench::ApplySettings() {
    impl->system.ApplySettings();
}

void Bench::RecreateRenderer() {
    const auto layout = WindowLayout();
    // It has functions of the driver, which is loaded anew.
    impl->window->StopWatching();
    impl->system.GPU().RecreateRenderer(*impl->window, nullptr);
    impl->window->Watch(impl->system);
    Resize(layout.width, layout.height);
}

void Bench::ResetSettings() {
    ForPictureSettings([](auto&... settings) { ((settings = settings.GetDefault()), ...); });
    SetCursor(false);
    ApplySettings();
}

void Bench::Impl::Draw(const Drawing& drawing, PAddr output, u32 length, bool with_cube) {
    auto& gpu = system.GPU();
    auto& pica = gpu.PicaCore();
    auto& regs = pica.regs.internal;
    const auto keep = std::make_unique<Pica::PicaCore::Regs>(pica.regs);

    std::memset(&regs.framebuffer, 0, sizeof(regs.framebuffer));
    std::memset(&regs.rasterizer, 0, sizeof(regs.rasterizer));
    std::memset(&regs.texturing, 0, sizeof(regs.texturing));
    auto& target = regs.framebuffer.framebuffer;
    target.color_buffer_address.Assign(DrawnAt / 8);
    target.allow_color_write.Assign(0xF);
    target.width.Assign(ScreenHeight);
    target.height.Assign(length - 1);
    auto& merger = regs.framebuffer.output_merger;
    merger.alphablend_enable.Assign(1);
    merger.alpha_blending.factor_source_rgb.Assign(Pica::FramebufferRegs::BlendFactor::One);
    merger.alpha_blending.factor_source_a.Assign(Pica::FramebufferRegs::BlendFactor::One);
    merger.red_enable.Assign(1);
    merger.green_enable.Assign(1);
    merger.blue_enable.Assign(1);
    merger.alpha_enable.Assign(1);
    const auto f24 = [](float value) { return Pica::f24::FromFloat32(value); };
    // As the console's own kind of numbers, with 7 bits for the exponent and 16 behind the point
    const auto bits = [](float value) {
        const u32 raw = std::bit_cast<u32>(value);
        return (raw >> 31) << 23 | (((raw >> 23) & 0xFF) - 127 + 63) << 16 | (raw & 0x7FFFFF) >> 7;
    };
    regs.rasterizer.viewport_size_x.Assign(bits(ScreenHeight / 2.0f));
    regs.rasterizer.viewport_size_y.Assign(bits(length / 2.0f));
    regs.rasterizer.viewport_depth_range.Assign(bits(-1.0f));
    regs.lighting.disable.Assign(1);
    if (with_cube) {
        constexpr u32 FaceSize = 64;
        auto& texturing = regs.texturing;
        texturing.main_config.texture0_enable.Assign(1);
        texturing.texture0.type.Assign(Pica::TexturingRegs::TextureConfig::TextureCube);
        texturing.texture0.width.Assign(FaceSize);
        texturing.texture0.height.Assign(FaceSize);
        texturing.texture0_format.Assign(Pica::TexturingRegs::TextureFormat::RGBA8);
        texturing.texture0.address.Assign(CubeAt / 8);
        for (u32 face = 1; face < 6; ++face) {
            // The upper bits are those of the first face.
            const u32 address = (CubeAt + face * FaceSize * FaceSize * 4) / 8;
            texturing.cube_address[face - 1].Assign(address & 0x3FFFFF);
        }
    }
    pica.dirty_regs.SetAllDirty();

    auto* const rasterizer = gpu.Renderer().Rasterizer();
    for (const Triangle& triangle : drawing) {
        std::array<Pica::OutputVertex, 3> vertices;
        std::memset(static_cast<void*>(vertices.data()), 0, sizeof(vertices));
        for (std::size_t i = 0; i < vertices.size(); ++i) {
            const auto& corner = triangle.corners[i];
            vertices[i].pos = {f24(1.0f - corner.y / (ScreenHeight / 2.0f)),
                               f24(corner.x / (length / 2.0f) - 1.0f), f24(-0.5f), f24(1.0f)};
            vertices[i].quat.w = f24(1.0f);
            vertices[i].color = {f24(corner.color.x), f24(corner.color.y), f24(corner.color.z),
                                 f24(1.0f)};
        }
        rasterizer->AddTriangle(vertices[0], vertices[1], vertices[2]);
    }
    rasterizer->DrawTriangles();

    Pica::DisplayTransferConfig transfer;
    std::memset(static_cast<void*>(&transfer), 0, sizeof(transfer));
    transfer.input_address = DrawnAt / 8;
    transfer.output_address = output / 8;
    transfer.input_width.Assign(ScreenHeight);
    transfer.input_height.Assign(length);
    transfer.output_width.Assign(ScreenHeight);
    transfer.output_height.Assign(length);
    transfer.input_format.Assign(Pica::PixelFormat::RGBA8);
    transfer.output_format.Assign(Pica::PixelFormat::RGB8);
    gpu.ReplayTransfer(transfer);

    pica.regs = *keep;
    pica.dirty_regs.SetAllDirty();
}

void Bench::Show(const Drawing& left, const Drawing& right, const Drawing& bottom, u32 resolution) {
    if (Settings::values.resolution_factor.GetValue() != resolution) {
        Settings::values.resolution_factor = resolution;
        // The rasterizer takes it over at the end of a refresh.
        Refresh();
    }
    impl->Draw(left, LeftAt, TopWidth);
    impl->Draw(right, RightAt, TopWidth);
    impl->Draw(bottom, BottomAt, BottomWidth);

    auto& pica = impl->system.GPU().PicaCore();
    pica.regs_lcd.color_fill_top.is_enabled.Assign(0);
    pica.regs_lcd.color_fill_bottom.is_enabled.Assign(0);
    for (const bool is_bottom : {false, true}) {
        auto& screen = pica.regs.framebuffer_config[is_bottom ? 1 : 0];
        screen.width.Assign(ScreenHeight);
        screen.height.Assign(is_bottom ? BottomWidth : TopWidth);
        screen.stride = ScreenHeight * 3;
        screen.color_format.Assign(Pica::PixelFormat::RGB8);
        screen.active_fb = 0;
        screen.address_left1 = screen.address_left2 = is_bottom ? BottomAt : LeftAt;
        screen.address_right1 = screen.address_right2 = is_bottom ? 0 : RightAt;
    }
}

void Bench::ShowDrawing(u32 resolution) {
    Show(MakeDrawing(TopWidth), MakeDrawing(TopWidth, 5.0f), MakeDrawing(BottomWidth), resolution);
}

void Bench::DrawWithCube() {
    impl->Draw({{{{{0, 0, Gray(1)}, {80, 0, Gray(1)}, {0, 48, Gray(1)}}}}}, UnseenAt, TopWidth,
               true);
}

void Bench::Fill(bool top, bool bottom, const Common::Vec3<u8>& color) {
    auto& lcd = impl->system.GPU().PicaCore().regs_lcd;
    for (auto* fill :
         {top ? &lcd.color_fill_top : nullptr, bottom ? &lcd.color_fill_bottom : nullptr}) {
        if (fill) {
            fill->color_r.Assign(color.r());
            fill->color_g.Assign(color.g());
            fill->color_b.Assign(color.b());
            fill->is_enabled.Assign(1);
        }
    }
}

void Bench::Resize(u32 width, u32 height) {
    impl->window->SetSize(std::min(width, LargestWindow), std::min(height, LargestWindow));
}

Frontend::EmuWindow& Bench::EmuWindow() {
    return *impl->window;
}

Layout::FramebufferLayout Bench::WindowLayout() const {
    return impl->window->GetFramebufferLayout();
}

void Bench::SetCursor(bool visible, float x, float y) {
    impl->window->cursor = {visible, x, y};
}

void Bench::Refresh() {
    if (!impl->plays) {
        impl->system.GPU().Renderer().SwapBuffers();
        return;
    }
    const u64 before = Refreshes();
    Headless::ScriptedInput::SetFrame(before);
    while (Refreshes() == before) {
        if (const auto result = impl->system.RunLoop();
            result != Core::System::ResultStatus::Success) {
            throw std::runtime_error(fmt::format("the program stopped after {} refreshes, {} {}",
                                                 before, static_cast<int>(result),
                                                 impl->system.GetStatusDetails()));
        }
    }
}

u64 Bench::Refreshes() const {
    return impl->system.GPU().Renderer().GetCurrentFrame();
}

void Bench::PlayTo(u64 refresh) {
    while (Refreshes() < refresh) {
        Refresh();
    }
}

Picture Bench::Capture(const Layout::FramebufferLayout& layout, bool is_paused) {
    std::vector<u8> bytes(static_cast<std::size_t>(layout.width) * layout.height * 4);
    bool done = false;
    bool upside_down = false;
    impl->system.GPU().Renderer().RequestScreenshot(
        bytes.data(),
        [&](bool invert_y) {
            done = true;
            upside_down = invert_y;
        },
        layout);
    if (is_paused) {
        impl->system.GPU().Renderer().Redraw();
    } else {
        Refresh();
    }
    Picture picture;
    if (!done) {
        return picture;
    }
    picture.width = layout.width;
    picture.height = layout.height;
    picture.pixels.resize(static_cast<std::size_t>(layout.width) * layout.height * 3);
    for (u32 y = 0; y < layout.height; ++y) {
        const u8* from = &bytes[static_cast<std::size_t>(upside_down ? layout.height - 1 - y : y) *
                                layout.width * 4];
        u8* to = &picture.pixels[static_cast<std::size_t>(y) * layout.width * 3];
        for (u32 x = 0; x < layout.width; ++x, from += 4, to += 3) {
            to[0] = from[2];
            to[1] = from[1];
            to[2] = from[0];
        }
    }
    return picture;
}

Picture Bench::Window() {
    return impl->window->Read(impl->system);
}

u64 Bench::WindowCount() {
    return impl->window->Count();
}

void Bench::SetTimeForImage(std::chrono::milliseconds time) {
    impl->window->SetTimeForImage(time);
}

std::pair<u32, bool> Bench::TimesMade() {
    return impl->window->TimesMade();
}

Picture Bench::Video(const Layout::FramebufferLayout& layout) {
    /// Records nothing, but says that it does
    class Recorder final : public VideoDumper::NullBackend {
    public:
        explicit Recorder(const Layout::FramebufferLayout& layout_) : layout{layout_} {}
        bool IsDumping() const override {
            return true;
        }
        Layout::FramebufferLayout GetLayout() const override {
            return layout;
        }

    private:
        Layout::FramebufferLayout layout;
    };
    auto& renderer = impl->system.GPU().Renderer();
    impl->system.RegisterVideoDumper(std::make_shared<Recorder>(layout));
    renderer.PrepareVideoDumping();
    Picture picture = impl->window->ReadVideo([this] { Refresh(); });
    renderer.CleanupVideoDumping();
    impl->system.RegisterVideoDumper(nullptr);
    return picture;
}

void Bench::RefusePrograms(bool refuse) {
    impl->window->RefusePrograms(refuse);
}

std::string Bench::Log() const {
    std::string text;
    FileUtil::ReadFileToString(true, impl->folder + "log/fusion3ds_log.txt", text);
    return text;
}

} // namespace Fusion::Bench
