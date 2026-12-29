// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <array>
#include <atomic>
#include <filesystem>
#include <memory>
#include <random>
#include <string>
#include <thread>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include <fmt/format.h>
#include "common/file_util.h"
#include "common/settings.h"
#include "common/zstd_compression.h"
#include "core/core.h"
#include "core/dumping/backend.h"
#include "core/memory.h"
#include "core/movie.h"
#include "core/savestate.h"
#include "tests/core/test_console.h"
#include "video_core/gpu.h"
#include "video_core/renderer_software/renderer_software.h"

namespace {

using Core::System;
using Status = System::ResultStatus;
namespace Zstd = Common::Compression;

/// The size of what stands before the state in its file, see CSTHeader
constexpr std::size_t HeaderSize = 256;

class Console : public Tests::Console {
public:
    /// Something in the console's memory that belongs to a state
    u32& Mark() {
        return *reinterpret_cast<u32*>(system.Memory().GetPhysicalPointer(Memory::VRAM_PADDR));
    }

    Status Run() {
        Status result = Status::Success;
        for (int i = 0; i < 200 && result == Status::Success; ++i) {
            result = system.RunLoop();
        }
        return result;
    }

    Status Do(System::Signal signal) {
        REQUIRE(system.SendSignal(signal, 1));
        return system.RunLoop();
    }

    std::string StatePath() const {
        const auto& states = FileUtil::GetUserPath(FileUtil::UserPath::StatesDir);
        for (const auto& entry : std::filesystem::directory_iterator{states}) {
            return entry.path().string();
        }
        return {};
    }

    std::vector<u8> ReadState() const {
        std::vector<u8> data(FileUtil::GetSize(StatePath()));
        FileUtil::IOFile{StatePath(), "rb"}.ReadBytes(data.data(), data.size());
        return data;
    }

    void WriteState(const std::vector<u8>& data) const {
        FileUtil::IOFile{StatePath(), "wb"}.WriteBytes(data.data(), data.size());
    }
};

} // Anonymous namespace

TEST_CASE("Save states that cannot be used do no harm", "[core]") {
    Console console;
    auto& system = console.system;

    REQUIRE(console.Run() == Status::Success);
    console.Mark() = 1;
    REQUIRE(console.Do(System::Signal::Save) == Status::Success);
    const auto good = console.ReadState();
    REQUIRE(good.size() > HeaderSize);
    console.Mark() = 2;

    const auto load = [&](const std::vector<u8>& data) {
        console.WriteState(data);
        const auto result = console.Do(System::Signal::Load);
        CHECK(system.IsPoweredOn());
        CHECK(system.GetSaveStateStatus() == System::SaveStateStatus::NONE);
        return result;
    };

    // The game goes on.
    const std::string not_there =
        "There is no save state of this game in this slot, or its file is damaged.";
    const std::string damaged = "This save state is damaged, or it was not saved completely.";
    const auto refused = [&](std::vector<u8> data, const std::string& message) {
        CHECK(load(data) == Status::ErrorSavestate);
        CHECK(system.GetStatusDetails() == message);
        CHECK(console.Mark() == 2);
        CHECK(console.Run() == Status::Success);
    };
    refused({}, not_there);
    refused({good.begin(), good.begin() + 100}, not_there);
    refused({good.begin(), good.begin() + HeaderSize}, damaged);
    refused({good.begin(), good.begin() + HeaderSize + 8}, damaged);
    refused({good.begin(), good.begin() + good.size() / 2}, damaged);
    refused({good.begin(), good.end() - 1}, damaged);
    // A changed bit somewhere in the packed data. Without its checksum most of these still unpack.
    for (std::size_t i = 0; i < 20; ++i) {
        const std::size_t start = HeaderSize + 12;
        const std::size_t place = start + (good.size() - start) * i / 20;
        INFO("a bit of byte " << place);
        auto changed = good;
        changed[place] ^= 1 << (i % 8);
        refused(changed, damaged);
    }
    // A packed block that claims to hold 2^40 bytes
    std::vector<u8> huge{good.begin(), good.begin() + HeaderSize};
    for (const u8 byte : {0x28, 0xB5, 0x2F, 0xFD, 0xE0, 0, 0, 0, 0, 0, 1, 0, 0}) {
        huge.push_back(byte);
    }
    refused(huge, damaged);
    auto other = good;
    other[4] ^= 1; // Another game
    refused(other, not_there);
    other = good;
    other[12] ^= 1; // Another version
    CHECK(load(other) == Status::ErrorSavestateBuildMismatch);
    CHECK(console.Mark() == 2);

    // It needs LLE audio off, and the game goes on with it too.
    Settings::values.audio_emulation = Settings::AudioEmulation::LLE;
    refused(good, Core::LLE_AUDIO_ERROR);
    Settings::values.audio_emulation = Settings::AudioEmulation::HLE;

    // The file is whole, but what is in it is not. The old game is gone by then, so it starts
    // again.
    const auto state =
        Zstd::DecompressDataZSTD({good.data() + HeaderSize, good.size() - HeaderSize});
    REQUIRE(state.size() > 1000);
    for (const std::size_t part : {20, 90, 200, 1000, 40'000, 400'000}) {
        INFO("the first " << part << " parts of a million");
        const auto rest =
            Zstd::CompressDataZSTDDefault(std::span{state}.first(state.size() / 1'000'000 * part));
        std::vector<u8> cut{good.begin(), good.begin() + HeaderSize};
        cut.insert(cut.end(), rest.begin(), rest.end());
        console.Mark() = 2;
        CHECK(load(cut) == Status::ErrorSavestate);
        CHECK(system.GetStatusDetails() == "This save state cannot be used. The game was started "
                                           "again from the beginning.");
        CHECK(console.Mark() == 0);
        CHECK(console.Run() == Status::Success);
    }

    // After all of this, the good one still loads.
    CHECK(load(good) == Status::Success);
    CHECK(console.Mark() == 1);
    CHECK(console.Run() == Status::Success);
}

TEST_CASE("A save that fails leaves the old state", "[core]") {
    Console console;
    auto& system = console.system;
    REQUIRE(console.Run() == Status::Success);

    // Nothing is in the slot, and nothing can be written there.
    const std::string failed = "The save state could not be written. The drive may be full.";
    const auto& states = FileUtil::GetUserPath(FileUtil::UserPath::StatesDir);
    std::filesystem::remove_all(states);
    FileUtil::CreateEmptyFile(states.substr(0, states.size() - 1));
    CHECK(console.Do(System::Signal::Save) == Status::ErrorSavestate);
    CHECK(system.GetStatusDetails() == failed);
    std::filesystem::remove(states.substr(0, states.size() - 1));

    console.Mark() = 1;
    REQUIRE(console.Do(System::Signal::Save) == Status::Success);
    const std::string path = console.StatePath();
    const auto good = console.ReadState();
    REQUIRE(good.size() > HeaderSize);
    CHECK_FALSE(std::filesystem::exists(path + ".new"));

    // The new file cannot be made.
    console.Mark() = 2;
    std::filesystem::create_directory(path + ".new");
    CHECK(console.Do(System::Signal::Save) == Status::ErrorSavestate);
    CHECK(system.GetStatusDetails() == failed + " The older one in this slot is still there.");
    CHECK(console.Run() == Status::Success);
    CHECK(console.Mark() == 2);
    std::filesystem::remove(path + ".new");
    CHECK((console.ReadState() == good));

    CHECK(console.Do(System::Signal::Load) == Status::Success);
    CHECK(console.Mark() == 1);
    CHECK(console.Run() == Status::Success);
}

TEST_CASE("The speed after a save state was loaded", "[core]") {
    using namespace std::chrono_literals;

    Console console;
    auto& system = console.system;
    REQUIRE(console.Run() == Status::Success);
    const auto saved_at = system.CoreTiming().GetGlobalTimeUs();
    REQUIRE(console.Do(System::Signal::Save) == Status::Success);
    while (system.CoreTiming().GetGlobalTimeUs() < saved_at + 3s) {
        REQUIRE(console.Run() == Status::Success);
    }
    static_cast<void>(system.GetAndResetPerfStats());

    // The clock goes back by three seconds, but the game never runs backwards.
    REQUIRE(console.Do(System::Signal::Load) == Status::Success);
    REQUIRE(console.Run() == Status::Success);
    REQUIRE(system.CoreTiming().GetGlobalTimeUs() < saved_at + 2s);
    CHECK(system.GetAndResetPerfStats().emulation_speed > 0.0);
}

TEST_CASE("A window can look at the console while save states are loaded", "[core]") {
    Console console;
    auto& system = console.system;
    REQUIRE(console.Run() == Status::Success);
    console.Mark() = 1;
    REQUIRE(console.Do(System::Signal::Save) == Status::Success);

    // As the desktop's window does it with the Software renderer, only far more often
    std::atomic_int looks{};
    std::jthread window{[&](std::stop_token stop) {
        while (!stop.stop_requested()) {
            system.GetAndResetPerfStats();
            system.ApplySettings();
            if (const auto powered_on = system.KeepPoweredOn()) {
                const auto& renderer =
                    static_cast<SwRenderer::RendererSoftware&>(system.GPU().Renderer());
                const auto lock = renderer.LockScreens();
                for (u32 id = 0; id < 3; ++id) {
                    const auto& screen = renderer.Screen(static_cast<VideoCore::ScreenId>(id));
                    looks += screen.pixels.size() == screen.width * screen.height * 4;
                }
            }
            std::this_thread::yield();
        }
    }};
    for (int i = 0; i < 10; ++i) {
        console.Mark() = 2;
        REQUIRE(console.Do(System::Signal::Load) == Status::Success);
        REQUIRE(console.Mark() == 1);
        REQUIRE(console.Run() == Status::Success);
    }
    window.request_stop();
    window.join();
    CHECK(looks > 0);

    // Nothing is held once it is off.
    system.Shutdown();
    CHECK_FALSE(system.KeepPoweredOn());
}

TEST_CASE("A screenshot waits for a save state that is being loaded", "[core]") {
    Console console;
    auto& system = console.system;
    REQUIRE(console.Run() == Status::Success);
    REQUIRE(console.Do(System::Signal::Save) == Status::Success);

    // The Software renderer does not take it, so it still waits afterwards.
    u32 pixel = 0;
    const Layout::FramebufferLayout layout{.width = 1, .height = 1};
    system.GPU().Renderer().RequestScreenshot(&pixel, [&pixel](bool) { pixel = 1; }, layout);
    REQUIRE(console.Do(System::Signal::Load) == Status::Success);
    const auto& settings = system.GPU().Renderer().Settings();
    REQUIRE(settings.screenshot_requested);
    CHECK(settings.screenshot_bits == &pixel);
    CHECK(settings.screenshot_framebuffer_layout.width == 1);
    settings.screenshot_complete_callback(false);
    CHECK(pixel == 1);
}

TEST_CASE("A save state that was made while a movie played can be loaded", "[core]") {
    Console console;
    auto& movie = console.system.Movie();
    const std::string file = console.folder + "movie.ctm";

    // The console asks for the buttons by itself.
    movie.StartRecording(file, "");
    for (int i = 0; i < 3; ++i) {
        REQUIRE(console.Run() == Status::Success);
    }
    movie.SaveMovie();
    movie.Shutdown();

    movie.SetReadOnly(true);
    movie.StartPlayback(file);
    REQUIRE(console.Run() == Status::Success);
    REQUIRE(movie.GetPlayMode() == Core::Movie::PlayMode::Playing);
    const u64 made_at = movie.GetCurrentInputIndex();
    REQUIRE(made_at > 0);
    REQUIRE(console.Do(System::Signal::Save) == Status::Success);
    REQUIRE(console.Run() == Status::Success);
    REQUIRE(movie.GetCurrentInputIndex() > made_at);

    // It goes on where the state was made.
    REQUIRE(console.Do(System::Signal::Load) == Status::Success);
    CHECK(movie.GetPlayMode() == Core::Movie::PlayMode::Playing);
    CHECK(movie.GetCurrentInputIndex() == made_at);
    CHECK(console.Run() == Status::Success);
    CHECK(movie.GetCurrentInputIndex() > made_at);
}

TEST_CASE("A save state can be loaded while a video is recorded", "[core]") {
    // Like the real one, it asks the renderer to clean up at the end.
    struct Video final : VideoDumper::NullBackend {
        bool IsDumping() const override {
            return dumping;
        }
        void StopDumping() override {
            dumping = false;
            System::GetInstance().GPU().Renderer().CleanupVideoDumping();
        }
        bool dumping = true;
    };

    Console console;
    REQUIRE(console.Run() == Status::Success);
    REQUIRE(console.Do(System::Signal::Save) == Status::Success);
    const auto video = std::make_shared<Video>();
    console.system.RegisterVideoDumper(video);
    CHECK(console.Do(System::Signal::Load) == Status::Success);
    CHECK_FALSE(video->IsDumping());
    CHECK(console.Run() == Status::Success);
    console.system.RegisterVideoDumper(nullptr);
}
