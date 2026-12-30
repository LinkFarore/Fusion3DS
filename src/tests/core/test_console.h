// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <array>
#include <filesystem>
#include <memory>
#include <random>
#include <span>
#include <string>
#include <system_error>
#include <catch2/catch_test_macros.hpp>
#include <fmt/format.h>
#include "common/file_util.h"
#include "common/settings.h"
#include "core/3ds.h"
#include "core/core.h"
#include "core/frontend/applets/default_applets.h"
#include "core/frontend/emu_window.h"
#include "core/frontend/image_interface.h"
#include "core/hle/service/service.h"
#include "core/movie.h"

/// What tests need that run a whole console
namespace Tests {

class NoWindow final : public Frontend::EmuWindow {
public:
    NoWindow() {
        UpdateCurrentFramebufferLayout(Core::kScreenTopWidth,
                                       Core::kScreenTopHeight + Core::kScreenBottomHeight);
    }
    void PollEvents() override {}
};

/// All folders of the user lie in a temporary one, so that nothing of the player's own is touched.
class OwnFolders {
public:
    OwnFolders() {
        for (std::size_t i = 0; i < Paths.size(); ++i) {
            before[i] = FileUtil::GetUserPath(Paths[i]);
        }
        FileUtil::CreateFullPath(folder);
        FileUtil::UpdateUserPath(FileUtil::UserPath::UserDir, folder);
        for (std::size_t i = 0; i < Paths.size(); ++i) {
            const std::string path = folder + std::to_string(i) + "/";
            FileUtil::CreateFullPath(path);
            FileUtil::UpdateUserPath(Paths[i], path);
        }
    }
    ~OwnFolders() {
        FileUtil::SetUserPath();
        for (std::size_t i = 0; i < Paths.size(); ++i) {
            // One that is not there cannot be set. No other test finds anything in it anyway.
            FileUtil::UpdateUserPath(Paths[i], before[i]);
        }
        std::error_code error;
        std::filesystem::remove_all(folder, error);
    }

    OwnFolders(const OwnFolders&) = delete;
    OwnFolders& operator=(const OwnFolders&) = delete;

    /// Several tests may run at the same time, each in a program of its own.
    const std::string folder = (std::filesystem::temp_directory_path() /
                                fmt::format("fusion3ds_tests_{}/", std::random_device{}()))
                                   .generic_string();

private:
    static constexpr std::array Paths{
        FileUtil::UserPath::CacheDir,  FileUtil::UserPath::CheatsDir,
        FileUtil::UserPath::ConfigDir, FileUtil::UserPath::DumpDir,
        FileUtil::UserPath::LoadDir,   FileUtil::UserPath::NANDDir,
        FileUtil::UserPath::SDMCDir,   FileUtil::UserPath::ShaderDir,
        FileUtil::UserPath::StatesDir, FileUtil::UserPath::SysDataDir,
    };
    std::array<std::string, Paths.size()> before;
};

/// mov r1, #0; ldr r0, =100 ms; svc 0x0A; b
inline constexpr std::array<u32, 5> ProgramThatSleeps{0xE59F0008, 0xE3A01000, 0xEF00000A,
                                                      0xEAFFFFFB, 0x05F5E100};

/// A console with the Software renderer, which works everywhere, and a program without pictures.
class Console : public OwnFolders {
public:
    explicit Console(std::span<const u32> code = ProgramThatSleeps, bool has_jit = false) {
        auto& values = Settings::values;
        values.graphics_api = Settings::GraphicsAPI::Software;
        values.use_cpu_jit = has_jit;
        values.frame_limit = 0;
        values.output_type = AudioCore::SinkType::Null;
        values.input_type = AudioCore::InputType::Null;
        values.async_fs_operations = false;
        for (const auto& service_module : Service::service_module_map) {
            values.lle_modules.emplace(service_module.name, false);
        }
        Frontend::RegisterDefaultApplets(system);
        system.RegisterImageInterface(std::make_shared<Frontend::ImageInterface>());

        const std::string program = folder + "program.3dsx";
        std::array<u32, 17> header{0x58534433, 0x0008002C};
        header[4] = static_cast<u32>(code.size_bytes());
        {
            FileUtil::IOFile file{program, "wb"};
            file.WriteArray(header.data(), header.size());
            file.WriteArray(code.data(), code.size());
        }
        REQUIRE(system.Load(window, program) == Core::System::ResultStatus::Success);
        system.RegisterCoreLoopThreadId();
    }
    ~Console() {
        system.Shutdown();
        system.Movie().Shutdown();
        auto& values = Settings::values;
        values.graphics_api = values.graphics_api.GetDefault();
        values.use_cpu_jit = values.use_cpu_jit.GetDefault();
        values.frame_limit = values.frame_limit.GetDefault();
        values.audio_emulation = values.audio_emulation.GetDefault();
    }

    Core::System& system = Core::System::GetInstance();
    NoWindow window;
};

} // namespace Tests
