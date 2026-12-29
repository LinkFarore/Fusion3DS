// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <thread>
#include "common/common_types.h"

/// What the picture bench needs in place of Linux's drivers without a window
namespace Fusion::Bench {

/// A window for a surface of Vulkan. It is never shown.
class HiddenWindow {
public:
    HiddenWindow();
    ~HiddenWindow();

    HiddenWindow(const HiddenWindow&) = delete;
    HiddenWindow& operator=(const HiddenWindow&) = delete;

    /// Its HWND, or nothing if Windows gave none
    [[nodiscard]] void* Handle() const {
        return handle;
    }
    /// Gives the part without a frame this size.
    void Resize(u32 width, u32 height);

private:
    void* handle{};
    /// Answers the messages for the window. A driver may wait for that.
    std::thread thread;
};

/// Looks up a function of EGL by its name. The few that the tests need are made of WGL here, as
/// drivers for Windows come without EGL. Gives nothing for all others.
void* FindEglFunction(const char* name);

} // namespace Fusion::Bench
