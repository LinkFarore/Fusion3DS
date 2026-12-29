// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <future>
#include <utility>
#include <windows.h>
#include "tests/fusion/picture_bench_win.h"

namespace Fusion::Bench {

namespace {

LRESULT CALLBACK Answer(HWND window, UINT message, WPARAM w, LPARAM l) {
    if (message == WM_DESTROY) {
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(window, message, w, l);
}

HWND MakeWindow() {
    constexpr const wchar_t* class_name = L"Fusion3DS picture bench";
    // It stays until the program ends, and asking for it again does nothing.
    WNDCLASSW info{};
    info.lpfnWndProc = &Answer;
    info.hInstance = GetModuleHandleW(nullptr);
    info.lpszClassName = class_name;
    RegisterClassW(&info);
    // Without a frame it may be larger than the monitor. Nothing ever makes it visible.
    return CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, class_name, L"", WS_POPUP, 0, 0, 64,
                           64, nullptr, nullptr, info.hInstance, nullptr);
}

} // Anonymous namespace

HiddenWindow::HiddenWindow() {
    std::promise<HWND> promise;
    auto made = promise.get_future();
    thread = std::thread{[promise = std::move(promise)]() mutable {
        const HWND window = MakeWindow();
        promise.set_value(window);
        if (!window) {
            return;
        }
        MSG message;
        while (GetMessageW(&message, nullptr, 0, 0) > 0) {
            DispatchMessageW(&message);
        }
    }};
    handle = made.get();
}

HiddenWindow::~HiddenWindow() {
    if (handle) {
        PostMessageW(static_cast<HWND>(handle), WM_CLOSE, 0, 0);
    }
    thread.join();
}

void HiddenWindow::Resize(u32 width, u32 height) {
    SetWindowPos(static_cast<HWND>(handle), nullptr, 0, 0, static_cast<int>(width),
                 static_cast<int>(height), SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}

} // namespace Fusion::Bench
