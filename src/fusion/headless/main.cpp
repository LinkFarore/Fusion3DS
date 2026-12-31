// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

// Plays a game without a window for a set number of frames and reports what happened. Tests use it
// to compare the hybrid CPU with Azahar's own CPU backends, in pictures and in speed.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>
#include <fmt/format.h>
#include <lodepng.h>
#include "common/fast_cores.h"
#include "common/file_util.h"
#include "common/logging/backend.h"
#include "common/logging/filter.h"
#include "common/settings.h"
#include "common/string_util.h"
#include "core/core.h"
#include "core/core_timing.h"
#include "core/frontend/applets/default_applets.h"
#include "core/frontend/emu_window.h"
#include "core/frontend/image_interface.h"
#include "core/hle/kernel/kernel.h"
#include "core/hle/service/service.h"
#include "core/loader/loader.h"
#include "core/perf_stats.h"
#include "fusion/cpu/recomp_store.h"
#include "fusion/gfx/scene.h"
#include "fusion/headless/headless_input.h"
#ifdef HAVE_FASTINTERP
#include "fusion/cpu/arm_recomp.h"
#endif
#include "video_core/gpu.h"
#include "video_core/renderer_software/renderer_software.h"

#ifdef _WIN32
// Last, its macros get in the way of the headers above
#include <windows.h>

#include <shellapi.h>
#endif

namespace {

using Clock = std::chrono::steady_clock;

struct Options {
    std::string rom;
    std::string cpu = "recompiled";
    std::string library;
    std::string user = "fusion-headless/";
    std::string input;
    std::string pictures;
    std::string report;
    std::string hints;
    std::string log = "*:Warning";
    std::set<u64> picture_frames;
    u64 frames = 600;
    u64 hash_every = 60;
    bool old_3ds = false;
    u64 state_at = 0;
    u64 change_at = 0;
    bool no_drawing = false;
    std::set<u64> between;
};

constexpr const char* Usage =
    "fusion_headless [options] <game>\n"
    "  --cpu recompiled|jit|interpreter   what runs the game's code (recompiled)\n"
    "  --library <file>                   recompiled code to use instead of the installed one\n"
    "  --frames <n>                       screen refreshes to run (600)\n"
    "  --hash-every <n>                   record a picture hash this often (60)\n"
    "  --input <file>                     a script of buttons to press\n"
    "  --pictures <folder>                where to write pictures\n"
    "  --picture-at <n>[,<n>...]          refreshes to write pictures of\n"
    "  --report <file>                    write the results here as JSON\n"
    "  --hints <file>                     write the addresses that had no recompiled code\n"
    "  --user <folder>                    saves and system files (fusion-headless/)\n"
    "  --old-3ds                          emulate an original 3DS\n"
    "  --state-at <n>                     save a state then, and at the end load it and play the\n"
    "                                     same refreshes again\n"
    "  --change-at <n>                    with --cpu jit, change over to recompiled code then\n"
    "  --between <n>[,<n>...]             write three pictures in a row from then on, and one made "
    "up\n"
    "                                     from the first and the last, to compare with the second\n"
    "  --no-drawing                       draw only what the pictures need, to measure the CPU\n"
    "  --log <filter>                     Azahar's log filter (*:Warning)\n";

bool ParseOptions(int argc, char** argv, Options& options) {
    for (int i = 1; i < argc; ++i) {
        const std::string name = argv[i];
        if (name == "--old-3ds") {
            options.old_3ds = true;
            continue;
        }
        if (name == "--no-drawing") {
            options.no_drawing = true;
            continue;
        }
        if (!name.starts_with("--")) {
            options.rom = name;
            continue;
        }
        if (i + 1 >= argc) {
            return false;
        }
        const std::string value = argv[++i];
        const std::map<std::string, std::string*> texts{
            {"--cpu", &options.cpu},           {"--library", &options.library},
            {"--user", &options.user},         {"--input", &options.input},
            {"--pictures", &options.pictures}, {"--report", &options.report},
            {"--hints", &options.hints},       {"--log", &options.log},
        };
        if (const auto text = texts.find(name); text != texts.end()) {
            *text->second = value;
        } else if (name == "--frames") {
            options.frames = std::strtoull(value.c_str(), nullptr, 10);
        } else if (name == "--between") {
            for (const char* at = value.c_str(); *at != '\0';) {
                char* end = nullptr;
                options.between.insert(std::strtoull(at, &end, 10));
                at = *end == ',' ? end + 1 : end + std::strlen(end);
            }
        } else if (name == "--state-at") {
            options.state_at = std::strtoull(value.c_str(), nullptr, 10);
        } else if (name == "--change-at") {
            options.change_at = std::strtoull(value.c_str(), nullptr, 10);
        } else if (name == "--hash-every") {
            options.hash_every = std::strtoull(value.c_str(), nullptr, 10);
        } else if (name == "--picture-at") {
            for (const char* at = value.c_str(); *at != '\0';) {
                char* end;
                options.picture_frames.insert(std::strtoull(at, &end, 10));
                if (end == at) {
                    return false;
                }
                at = *end == ',' ? end + 1 : end;
            }
        } else {
            return false;
        }
    }
    return !options.rom.empty() &&
           (options.cpu == "recompiled" || options.cpu == "jit" || options.cpu == "interpreter");
}

class HeadlessWindow final : public Frontend::EmuWindow {
public:
    HeadlessWindow() {
        window_info.type = Frontend::WindowSystemType::Headless;
        UpdateCurrentFramebufferLayout(Core::kScreenTopWidth,
                                       Core::kScreenTopHeight + Core::kScreenBottomHeight);
    }
    ~HeadlessWindow() override = default;

    void PollEvents() override {}
};

struct FrameHash {
    u64 frame;
    u64 top;
    u64 bottom;
};

u64 HashPixels(const std::vector<u8>& pixels) {
    u64 hash = 0xCBF29CE484222325ULL;
    for (const u8 value : pixels) {
        hash = (hash ^ value) * 0x100000001B3ULL;
    }
    return hash;
}

void WritePicture(const Options& options, u64 frame, const char* name,
                  const SwRenderer::ScreenInfo& screen) {
    // The renderer stores each column as a row. PNG viewers expect rows.
    const std::string path =
        fmt::format("{}/{}-{:06}-{}.png", options.pictures, options.cpu, frame, name);
    std::vector<u8> pixels = screen.pixels;
    for (std::size_t i = 3; i < pixels.size(); i += 4) {
        pixels[i] = 255;
    }
    if (pixels.empty() || lodepng::encode(path, pixels, screen.height, screen.width) != 0) {
        fmt::print(stderr, "could not write {}\n", path);
    }
}

double Difference(const Fusion::Scene::Picture& a, const Fusion::Scene::Picture& b) {
    double sum = 0;
    for (std::size_t i = 0; i < a.pixels.size(); ++i) {
        const double difference = static_cast<double>(a.pixels[i]) - b.pixels[i];
        sum += difference * difference;
    }
    return std::sqrt(sum / static_cast<double>(a.pixels.size()));
}

/// Leaves out every second picture and draws it from the ones around it, at some points of a run.
class BetweenCheck {
public:
    BetweenCheck(const Options& options_, VideoCore::GPU& gpu) : options{options_}, recorder{gpu} {
        recorder.SetFrameHandler([this](auto frame) { OnFrame(std::move(frame)); });
    }

    void Start(u64 frame) {
        started_at = frame;
        kept.clear();
        active = true;
    }

    /// Whether pictures are needed soon, or right now.
    bool NeedsDrawing(u64 frame) const {
        // A check starts with complete pictures only when what they build on was drawn too.
        constexpr u64 DrawnBefore = 10;
        const auto next = options.between.lower_bound(frame);
        return active || (next != options.between.end() && *next <= frame + DrawnBefore);
    }

    const std::string& Report() const {
        return report;
    }

private:
    struct Kept {
        std::shared_ptr<const Fusion::Scene::Frame> frame;
        Fusion::Scene::Picture picture;
    };

    void OnFrame(std::shared_ptr<const Fusion::Scene::Frame> frame) {
        if (!active) {
            return;
        }
        kept.push_back({frame, recorder.ReadPicture(*frame)});
        if (kept.size() < 3) {
            return;
        }
        active = false;
        const Kept& first = kept[0];
        const Kept& middle = kept[1];
        const Kept& last = kept[2];
        if (first.picture.pixels.size() != last.picture.pixels.size() ||
            first.picture.pixels.size() != middle.picture.pixels.size()) {
            return;
        }
        const auto start = Clock::now();
        const auto matches = recorder.Match(*first.frame, *last.frame);
        const double match_ms =
            std::chrono::duration<double, std::milli>(Clock::now() - start).count();
        recorder.DrawBetween(*first.frame, *last.frame, matches, matches.cut ? 1.0f : 0.5f);
        const auto made = recorder.ReadPicture(*last.frame);
        recorder.DrawBetween(*first.frame, *last.frame, matches, 1.0f);
        const auto again = recorder.ReadPicture(*last.frame);
        Write("1-first", first.picture);
        Write("2-middle", middle.picture);
        Write("3-last", last.picture);
        Write("made", made);
        report += fmt::format(
            "{}\n    {{\"at\": {}, \"draws\": [{}, {}, {}], \"matched\": {}, \"matched_loosely\": "
            "{}, \"reordered\": {}, \"jumps\": {}, \"cut\": {}, \"match_ms\": {:.2f}, "
            "\"made_to_middle\": {:.2f}, \"first_to_middle\": {:.2f}, \"last_to_middle\": {:.2f}, "
            "\"drawn_again\": {:.2f}, \"builds_on_earlier\": {}}}",
            report.empty() ? "" : ",", started_at, first.frame->draws.size(),
            middle.frame->draws.size(), last.frame->draws.size(), matches.exact, matches.loose,
            matches.reordered.size(), matches.jumps, matches.cut, match_ms,
            Difference(made, middle.picture), Difference(first.picture, middle.picture),
            Difference(last.picture, middle.picture), Difference(again, last.picture),
            !Fusion::Scene::StepsToRepeat(*last.frame));
    }

    void Write(const char* name, const Fusion::Scene::Picture& picture) const {
        if (!options.pictures.empty()) {
            lodepng::encode(
                fmt::format("{}/between-{:06}-{}.png", options.pictures, started_at, name),
                picture.pixels, picture.width, picture.height);
        }
    }

    const Options& options;
    Fusion::Scene::Recorder recorder;
    std::vector<Kept> kept;
    std::string report;
    u64 started_at = 0;
    bool active = false;
};

} // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
    // The arguments main gets are in the system's code page, which cannot spell every file name.
    std::vector<std::string> arguments;
    std::vector<char*> argument_pointers;
    if (int count = 0; LPWSTR* wide = CommandLineToArgvW(GetCommandLineW(), &count)) {
        for (int i = 0; i < count; ++i) {
            arguments.push_back(Common::UTF16ToUTF8(wide[i]));
        }
        LocalFree(wide);
        for (std::string& argument : arguments) {
            argument_pointers.push_back(argument.data());
        }
        argc = count;
        argv = argument_pointers.data();
    }
#endif
    Options options;
    if (!ParseOptions(argc, argv, options)) {
        fmt::print(stderr, "{}", Usage);
        return 2;
    }
    Common::UseFastCores(true);
    if (!options.user.ends_with('/')) {
        options.user += '/';
    }
#ifdef _WIN32
    std::ranges::replace(options.user, '\\', '/');
#endif
    // SetUserPath falls back to the player's own folder, which tests must not touch.
    if (!FileUtil::CreateFullPath(options.user) || !FileUtil::IsDirectory(options.user)) {
        fmt::print(stderr, "could not make the folder {}\n", options.user);
        return 2;
    }
    FileUtil::SetUserPath(options.user);
    Common::Log::Initialize();
    Common::Log::Filter filter;
    filter.ParseFilterString(options.log);
    Common::Log::SetGlobalFilter(filter);
    Common::Log::Start();

    // Everything that could make two runs differ is fixed.
    Settings::values.use_cpu_jit = options.cpu != "interpreter";
    Settings::values.use_fastinterp = true;
    Settings::values.is_new_3ds = !options.old_3ds;
    Settings::values.graphics_api = Settings::GraphicsAPI::Software;
    Settings::values.use_shader_jit = true;
    SwRenderer::RasterizerSoftware::skip_drawing = options.no_drawing;
    Settings::values.frame_limit = 0;
    Settings::values.audio_emulation = Settings::AudioEmulation::HLE;
    Settings::values.output_type = AudioCore::SinkType::Null;
    Settings::values.input_type = AudioCore::InputType::Null;
    Settings::values.enable_audio_stretching = false;
    Settings::values.deterministic_async_operations = true;
    Settings::values.async_fs_operations = false;
    Settings::values.lle_applets = false;
    Settings::values.init_clock = Settings::InitClock::FixedTime;
    Settings::values.init_ticks_type = Settings::InitTicks::Fixed;
    Settings::values.init_ticks_override = 0;
    for (const auto& service_module : Service::service_module_map) {
        Settings::values.lle_modules.emplace(service_module.name, false);
    }
    Fusion::Recomp::SetEnabled(options.cpu == "recompiled");
    Fusion::Recomp::SetLibraryOverride(options.library);
    Fusion::Headless::ScriptedInput::Install();
    if (!options.input.empty()) {
        if (const auto problem = Fusion::Headless::ScriptedInput::Load(options.input);
            !problem.empty()) {
            fmt::print(stderr, "{}: {}\n", options.input, problem);
            return 2;
        }
    }

    if (!options.pictures.empty()) {
        FileUtil::CreateFullPath(options.pictures + "/");
    }

    auto& system = Core::System::GetInstance();
    Frontend::RegisterDefaultApplets(system);
    system.RegisterImageInterface(std::make_shared<Frontend::ImageInterface>());
    system.ApplySettings();

    HeadlessWindow window;
    if (const auto result = system.Load(window, options.rom);
        result != Core::System::ResultStatus::Success) {
        fmt::print(stderr, "the game did not load, error {} {}\n", static_cast<int>(result),
                   system.GetStatusDetails());
        return 1;
    }
    system.RegisterCoreLoopThreadId();

    // Loading a state makes a new renderer, which counts from its own start.
    const auto* renderer =
        &static_cast<const SwRenderer::RendererSoftware&>(system.GPU().Renderer());
    u64 first_frame = 0;
    std::vector<u8> state;
    std::size_t state_bytes = 0;
    u64 state_frame = 0;
    std::vector<FrameHash> hashes_from_state;
    bool replaying = false;
    std::vector<FrameHash> hashes;
    std::string problem;
    u64 frame = 0;
    std::optional<BetweenCheck> between;
    if (!options.between.empty()) {
        between.emplace(options, system.GPU());
    }
    double time_cpu = 0;
    double time_svc = 0;
    double time_gpu = 0;
    constexpr u64 StatsInterval = 30;
    // A picture shows what the game drew some refreshes before, over several of them.
    constexpr u64 DrawnBeforePicture = 6;
    const auto start = Clock::now();
    while (frame < options.frames || (!state.empty() && !replaying)) {
        if (frame >= options.frames) {
            replaying = true;
            if (!system.LoadStateBuffer(std::move(state))) {
                problem = "the state did not load";
                break;
            }
            renderer = &static_cast<const SwRenderer::RendererSoftware&>(system.GPU().Renderer());
            frame = state_frame;
            first_frame = frame - renderer->GetCurrentFrame();
            Fusion::Headless::ScriptedInput::SetFrame(frame);
        }
        const auto result = system.RunLoop();
        if (result != Core::System::ResultStatus::Success) {
            problem = fmt::format("stopped with status {} {}", static_cast<int>(result),
                                  system.GetStatusDetails());
            break;
        }
        const u64 now = first_frame + renderer->GetCurrentFrame();
        if (now == frame) {
            continue;
        }
        frame = now;
        if (options.no_drawing) {
            const auto picture = options.picture_frames.lower_bound(frame);
            SwRenderer::RasterizerSoftware::skip_drawing =
                (picture == options.picture_frames.end() ||
                 *picture > frame + DrawnBeforePicture) &&
                !(between && between->NeedsDrawing(frame));
        }
        Fusion::Headless::ScriptedInput::SetFrame(frame);
        if (options.change_at != 0 && frame == options.change_at) {
            Fusion::Recomp::SetEnabled(true);
            u64 title_id{};
            system.GetAppLoader().ReadProgramId(title_id);
            system.UseNewRecompiledCode(title_id);
        }
        if (options.between.contains(frame)) {
            between->Start(frame);
        }
        const auto& top = renderer->Screen(VideoCore::ScreenId::TopLeft);
        const auto& bottom = renderer->Screen(VideoCore::ScreenId::Bottom);
        if (options.hash_every != 0 && frame % options.hash_every == 0) {
            (replaying ? hashes_from_state : hashes)
                .push_back({frame, HashPixels(top.pixels), HashPixels(bottom.pixels)});
        }
        if (!options.pictures.empty() && options.picture_frames.contains(frame)) {
            WritePicture(options, frame, "top", top);
            WritePicture(options, frame, "bottom", bottom);
        }
        // Like the frontends, wait for services that are working on another thread.
        if (options.state_at != 0 && state_frame == 0 && frame >= options.state_at &&
            !system.Kernel().AreAsyncOperationsPending()) {
            state_frame = frame;
            state = system.SaveStateBuffer();
            state_bytes = state.size();
        }
        if (frame % StatsInterval == 0) {
            const auto stats = system.GetAndResetPerfStats();
            time_cpu += stats.time_remaining * StatsInterval;
            time_svc += (stats.time_hle_svc + stats.time_hle_ipc) * StatsInterval;
            time_gpu += (stats.time_gpu + stats.time_swap) * StatsInterval;
        }
    }
    const double seconds = std::chrono::duration<double>(Clock::now() - start).count();

    std::string report = "{\n";
    report += fmt::format("  \"cpu\": \"{}\",\n  \"frames\": {},\n  \"seconds\": {:.3f},\n",
                          options.cpu, frame, seconds);
    report += fmt::format("  \"game_frames\": {},\n", system.perf_stats->GetGameFrameCount());
    report +=
        fmt::format("  \"code_seconds\": {:.3f},\n", system.perf_stats->GetCodeExecutionTime());
    report += fmt::format("  \"other_seconds\": {:.3f},\n  \"kernel_seconds\": {:.3f},\n"
                          "  \"gpu_seconds\": {:.3f},\n",
                          time_cpu, time_svc, time_gpu);
    for (u32 i = 0; i < system.GetNumCores(); ++i) {
        report +=
            fmt::format("  \"core{}_ticks\": {},\n", i, system.GetCore(i).GetTimer().GetTicks());
    }
#ifdef HAVE_FASTINTERP
    std::map<u32, u64> missed;
    std::map<u32, u64> missed_ticks;
    Fusion::Recomp::Statistics total;
    for (u32 i = 0; i < system.GetNumCores(); ++i) {
        const auto* core = dynamic_cast<const Fusion::Recomp::ARM_Recomp*>(&system.GetCore(i));
        if (!core) {
            continue;
        }
        const auto& statistics = core->GetStatistics();
        total.recompiled_ticks += statistics.recompiled_ticks;
        total.interpreted_ticks += statistics.interpreted_ticks;
        total.recompiled_runs += statistics.recompiled_runs;
        total.interpreted_blocks += statistics.interpreted_blocks;
        total.single_instructions += statistics.single_instructions;
        total.svcs_in_place += statistics.svcs_in_place;
        total.svcs_stopped += statistics.svcs_stopped;
        for (const auto& [address, count] : core->GetMissedAddresses()) {
            missed[address] += count;
        }
        for (const auto& [address, ticks] : core->GetMissedTicks()) {
            missed_ticks[address] += ticks;
        }
    }
    if (total.recompiled_ticks != 0) {
        report += fmt::format(
            "  \"recompiled_ticks\": {},\n  \"interpreted_ticks\": {},\n"
            "  \"recompiled_runs\": {},\n  \"interpreted_blocks\": {},\n"
            "  \"single_instructions\": {},\n  \"svcs_in_place\": {},\n  \"svcs_stopped\": {},\n"
            "  \"missed_addresses\": {},\n",
            total.recompiled_ticks, total.interpreted_ticks, total.recompiled_runs,
            total.interpreted_blocks, total.single_instructions, total.svcs_in_place,
            total.svcs_stopped, missed.size());
        // Where the interpreter took over for longest
        std::vector<std::pair<u32, u64>> worst{missed_ticks.begin(), missed_ticks.end()};
        std::ranges::sort(worst, std::ranges::greater{}, &std::pair<u32, u64>::second);
        worst.resize(std::min<std::size_t>(worst.size(), 20));
        report += "  \"most_interpreted\": [";
        for (std::size_t i = 0; i < worst.size(); ++i) {
            report += fmt::format("{}[\"{:08X}\", {}]", i == 0 ? "" : ", ", worst[i].first,
                                  worst[i].second);
        }
        report += "],\n";
    }
    if (!options.hints.empty()) {
        std::ofstream file{options.hints};
        for (const auto& [address, count] : missed) {
            file << fmt::format("{:08X}\n", address);
        }
    }
#endif
    if (between) {
        report += fmt::format("  \"between\": [{}\n  ],\n", between->Report());
    }
    report += "  \"hashes\": [";
    for (std::size_t i = 0; i < hashes.size(); ++i) {
        report += fmt::format("{}\n    [{}, \"{:016x}\", \"{:016x}\"]", i == 0 ? "" : ",",
                              hashes[i].frame, hashes[i].top, hashes[i].bottom);
    }
    report += "\n  ],\n";
    if (replaying) {
        std::size_t same = 0;
        for (const auto& again : hashes_from_state) {
            same += std::ranges::any_of(hashes, [&again](const FrameHash& hash) {
                return hash.frame == again.frame && hash.top == again.top &&
                       hash.bottom == again.bottom;
            });
        }
        report += fmt::format(
            "  \"state_frame\": {},\n  \"state_bytes\": {},\n  \"pictures_from_state\": {},\n"
            "  \"same_from_state\": {},\n",
            state_frame, state_bytes, hashes_from_state.size(), same);
    }
    report += fmt::format("  \"problem\": \"{}\"\n}}\n", problem);
    if (options.report.empty()) {
        fmt::print("{}", report);
    } else {
        std::ofstream{options.report} << report;
    }

    between.reset();
    system.Shutdown();
    Common::Log::Stop();
    return problem.empty() ? 0 : 1;
}
