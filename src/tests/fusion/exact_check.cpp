// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

// Tells for each graphics card of this computer whether it puts the corners of a game exactly where
// the processor puts them. Run it with `tests "[.exact]" -s`.

#include <catch2/catch_test_macros.hpp>

#ifdef ENABLE_VULKAN

#include <chrono>
#include <iostream>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <fmt/format.h>
#include "core/frontend/emu_window.h"
#include "video_core/renderer_vulkan/vk_exact_check.h"
#include "video_core/renderer_vulkan/vk_instance.h"

namespace {

class Window final : public Frontend::EmuWindow {
public:
    Window() {
        window_info.type = Frontend::WindowSystemType::Headless;
        UpdateCurrentFramebufferLayout(400, 480);
    }
    void PollEvents() override {}
};

} // Anonymous namespace

TEST_CASE("The graphics card has the same positions as the processor", "[.exact]") {
    Window window;
    u32 count = 0;
    try {
        count = static_cast<u32>(Vulkan::Instance{}.GetPhysicalDevices().size());
    } catch (const std::exception& error) {
        std::cout << "No Vulkan here: " << error.what() << std::endl;
        return;
    }
    std::cout << fmt::format("{} graphics cards with Vulkan\n", count);

    u32 answers = 0;
    for (u32 index = 0; index < count; ++index) {
        std::optional<Vulkan::Instance> instance;
        try {
            instance.emplace(window, index);
            if (!instance->GetDevice()) {
                throw std::runtime_error{"a feature is missing"};
            }
        } catch (const std::exception& error) {
            std::cout << fmt::format("\nCard {}: not one for this program: {}\n", index,
                                     error.what());
            continue;
        }
        std::cout << fmt::format("\nCard {}: {}, driver {} {}\n", index, instance->GetModelName(),
                                 vk::to_string(instance->GetDriverID()),
                                 instance->GetDriverVersionName());
        std::mutex mutex;
        const auto start = std::chrono::steady_clock::now();
        const Vulkan::ExactCheck check = Vulkan::CheckExactPositions(*instance, mutex);
        const auto time = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - start);
        std::cout << fmt::format(
            "ANSWER: {}. {} of {} differ, in {} ms.\n{}",
            !check.problem.empty() ? "it could not be checked"
            : check.Passed()       ? "the card and the processor give the same positions"
                                   : "the card gives OTHER positions than the processor",
            check.Different(), check.Compared(), time.count(), check.Describe());

        const Vulkan::ExactCheck today = Vulkan::CheckExactPositions(*instance, mutex, false);
        std::cout << fmt::format("With the shaders that games have now, {} of {} differ:\n{}",
                                 today.Different(), today.Compared(), today.Describe())
                  << std::flush;
        CHECK(check.problem == "");
        // Once more, with other pipelines of the same shaders
        CHECK(Vulkan::CheckExactPositions(*instance, mutex).Different() == check.Different());
        CHECK(check.Passed());
        ++answers;
    }
    CHECK(answers != 0);
}

#endif
