// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <chrono>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include "core/frontend/emu_window.h"
#include "tests/fusion/picture_bench.h"

namespace Core {
class System;
}

namespace Fusion::Bench {

/// What a renderer of the picture bench takes for its window. Nothing of it is on a screen.
class BenchWindow : public Frontend::EmuWindow {
public:
    void PollEvents() override {}
    CursorInfo GetCursorInfo() const override {
        return cursor;
    }

    /// Gives the window this size, or a larger one if the layout needs it.
    virtual void SetSize(u32 width, u32 height) {
        UpdateCurrentFramebufferLayout(width, height);
    }

    /// Called once the renderer is there, and before it goes.
    virtual void Watch(Core::System& system) = 0;
    virtual void StopWatching() = 0;

    /// What arrived in the window, and how many pictures did so far
    virtual Picture Read(Core::System& system) = 0;
    virtual u64 Count() = 0;
    /// See Bench::SetTimeForImage
    virtual void SetTimeForImage(std::chrono::milliseconds time) {}
    /// See Bench::TimesMade
    virtual std::pair<u32, bool> TimesMade() {
        return {};
    }

    /// Gives back a picture that is read for a video, while refresh is called again and
    /// again.
    virtual Picture ReadVideo(const std::function<void()>& refresh) {
        return {};
    }

    /// See Bench::RefusePrograms
    virtual void RefusePrograms(bool refuse) = 0;

    CursorInfo cursor;
};

/// Both give nothing and the reason if there is no driver.
std::unique_ptr<BenchWindow> MakeVulkanWindow(std::string& problem);
std::unique_ptr<BenchWindow> MakeOpenGLWindow(bool gles, std::string& problem);

/// The size of the largest window
constexpr u32 LargestWindow = 2400;

} // namespace Fusion::Bench
