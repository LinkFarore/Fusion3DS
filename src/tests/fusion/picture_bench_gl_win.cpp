// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <array>
#include <cstdint>
#include <string_view>
#include <type_traits>
#include <utility>
#include <windows.h>
#include "common/common_types.h"
#include "tests/fusion/picture_bench_win.h"

namespace Fusion::Bench {

namespace {

// Of EGL
constexpr s32 EGL_NONE_ = 0x3038;
constexpr s32 EGL_HEIGHT_ = 0x3056;
constexpr s32 EGL_WIDTH_ = 0x3057;
constexpr s32 EGL_MAJOR_ = 0x3098;
constexpr s32 EGL_MINOR_ = 0x30FB;
constexpr u32 EGL_OPENGL_ES_API_ = 0x30A0;
constexpr u32 EGL_OPENGL_API_ = 0x30A2;

// Of WGL's extensions, which Windows has no header for
constexpr int WGL_DRAW_TO_WINDOW_ = 0x2001;
constexpr int WGL_ACCELERATION_ = 0x2003;
constexpr int WGL_SUPPORT_OPENGL_ = 0x2010;
constexpr int WGL_PIXEL_TYPE_ = 0x2013;
constexpr int WGL_RED_BITS_ = 0x2015;
constexpr int WGL_GREEN_BITS_ = 0x2017;
constexpr int WGL_BLUE_BITS_ = 0x2019;
constexpr int WGL_FULL_ACCELERATION_ = 0x2027;
constexpr int WGL_TYPE_RGBA_ = 0x202B;
constexpr int WGL_DRAW_TO_PBUFFER_ = 0x202D;
constexpr int WGL_CONTEXT_MAJOR_ = 0x2091;
constexpr int WGL_CONTEXT_MINOR_ = 0x2092;
constexpr int WGL_CONTEXT_PROFILE_MASK_ = 0x9126;
constexpr int WGL_CORE_PROFILE_BIT_ = 0x0001;
constexpr int WGL_ES_PROFILE_BIT_ = 0x0004;

/// A picture that a context can draw into without a window
struct Pbuffer {
    void* handle;
    HDC dc;
};

/// What the driver gives. It stays until the program ends.
struct Wgl {
    BOOL(WINAPI* ChoosePixelFormats)(HDC, const int*, const FLOAT*, UINT, int*, UINT*) {};
    BOOL(WINAPI* GetPixelFormatValues)(HDC, int, int, UINT, const int*, int*) {};
    HGLRC(WINAPI* CreateContext)(HDC, HGLRC, const int*) {};
    void*(WINAPI* CreatePbuffer)(HDC, int, int, int, const int*){};
    HDC(WINAPI* GetPbufferDC)(void*) {};
    int(WINAPI* ReleasePbufferDC)(void*, HDC){};
    BOOL(WINAPI* DestroyPbuffer)(void*) {};

    /// Of a window that is not shown and that nothing is drawn into. All pictures and contexts have
    /// its pixel format.
    HDC dc{};
    int format{};
    bool is_good = false;

    Wgl() {
        is_good = FindFunctions() && ChooseFormat();
    }

    /// The driver only tells its functions to a thread with a context, and a window keeps its first
    /// pixel format. So this needs a window of its own.
    bool FindFunctions() {
        const HWND window = MakeWindow();
        const HDC first = GetDC(window);
        PIXELFORMATDESCRIPTOR wanted{};
        wanted.nSize = sizeof(wanted);
        wanted.nVersion = 1;
        wanted.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
        wanted.iPixelType = PFD_TYPE_RGBA;
        wanted.cColorBits = 24;
        bool found = false;
        if (SetPixelFormat(first, ::ChoosePixelFormat(first, &wanted), &wanted)) {
            const HGLRC context = wglCreateContext(first);
            if (context && wglMakeCurrent(first, context)) {
                const auto find = [](auto& function, const char* name) {
                    function = reinterpret_cast<std::decay_t<decltype(function)>>(
                        reinterpret_cast<void*>(wglGetProcAddress(name)));
                    return function != nullptr;
                };
                found = find(ChoosePixelFormats, "wglChoosePixelFormatARB") &&
                        find(GetPixelFormatValues, "wglGetPixelFormatAttribivARB") &&
                        find(CreateContext, "wglCreateContextAttribsARB") &&
                        find(CreatePbuffer, "wglCreatePbufferARB") &&
                        find(GetPbufferDC, "wglGetPbufferDCARB") &&
                        find(ReleasePbufferDC, "wglReleasePbufferDCARB") &&
                        find(DestroyPbuffer, "wglDestroyPbufferARB");
                wglMakeCurrent(nullptr, nullptr);
            }
            wglDeleteContext(context);
        }
        ReleaseDC(window, first);
        DestroyWindow(window);
        return found;
    }

    bool ChooseFormat() {
        dc = GetDC(MakeWindow());
        constexpr std::array wanted{WGL_DRAW_TO_WINDOW_,
                                    1,
                                    WGL_DRAW_TO_PBUFFER_,
                                    1,
                                    WGL_SUPPORT_OPENGL_,
                                    1,
                                    WGL_ACCELERATION_,
                                    WGL_FULL_ACCELERATION_,
                                    WGL_PIXEL_TYPE_,
                                    WGL_TYPE_RGBA_,
                                    WGL_RED_BITS_,
                                    8,
                                    WGL_GREEN_BITS_,
                                    8,
                                    WGL_BLUE_BITS_,
                                    8,
                                    0};
        std::array<int, 64> formats{};
        UINT count = 0;
        if (!ChoosePixelFormats(dc, wanted.data(), nullptr, static_cast<UINT>(formats.size()),
                                formats.data(), &count)) {
            return false;
        }
        // Formats with more bits than wanted are among them.
        constexpr std::array names{WGL_RED_BITS_, WGL_GREEN_BITS_, WGL_BLUE_BITS_};
        for (UINT i = 0; i < count && i < formats.size(); ++i) {
            std::array<int, 3> bits{};
            if (GetPixelFormatValues(dc, formats[i], 0, static_cast<UINT>(names.size()),
                                     names.data(), bits.data()) &&
                bits == std::array{8, 8, 8}) {
                format = formats[i];
                PIXELFORMATDESCRIPTOR description{};
                DescribePixelFormat(dc, format, sizeof(description), &description);
                return SetPixelFormat(dc, format, &description);
            }
        }
        return false;
    }

    static HWND MakeWindow() {
        // Windows of this kind cannot be shown, and no other program finds them.
        return CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 1, 1, HWND_MESSAGE, nullptr,
                               GetModuleHandleW(nullptr), nullptr);
    }
};

Wgl& Driver() {
    static Wgl driver;
    return driver;
}

thread_local u32 current_api = EGL_OPENGL_ES_API_;

/// Finds a value in a list of names and values.
s32 ValueOf(const s32* list, s32 name, s32 otherwise) {
    for (; list && *list != EGL_NONE_; list += 2) {
        if (*list == name) {
            return list[1];
        }
    }
    return otherwise;
}

void* GetFunction(const char* name) {
    const auto function = reinterpret_cast<void*>(wglGetProcAddress(name));
    // Some drivers give a small number for a function that they do not have, and all of them give
    // nothing for those of OpenGL 1.1, which are in Windows' own library.
    const auto number = reinterpret_cast<std::intptr_t>(function);
    if (number >= -1 && number <= 3) {
        return reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"opengl32.dll"), name));
    }
    return function;
}

void* GetPlatformDisplay(u32, void*, const std::intptr_t*) {
    return Driver().is_good ? &Driver() : nullptr;
}

u32 Initialize(void*, s32*, s32*) {
    return Driver().is_good;
}

u32 BindAPI(u32 api) {
    current_api = api;
    return api == EGL_OPENGL_API_ || api == EGL_OPENGL_ES_API_;
}

u32 ChooseConfig(void*, const s32*, void** configs, s32 size, s32* count) {
    *count = size > 0 ? 1 : 0;
    if (size > 0) {
        configs[0] = &Driver().format;
    }
    return 1;
}

void* CreateContext(void*, void*, void* shared, const s32* list) {
    const std::array attributes{
        WGL_CONTEXT_MAJOR_,
        ValueOf(list, EGL_MAJOR_, 1),
        WGL_CONTEXT_MINOR_,
        ValueOf(list, EGL_MINOR_, 0),
        WGL_CONTEXT_PROFILE_MASK_,
        current_api == EGL_OPENGL_ES_API_ ? WGL_ES_PROFILE_BIT_ : WGL_CORE_PROFILE_BIT_,
        0,
    };
    return Driver().CreateContext(Driver().dc, static_cast<HGLRC>(shared), attributes.data());
}

void* CreatePbufferSurface(void*, void*, const s32* list) {
    constexpr int nothing_else = 0;
    void* const handle =
        Driver().CreatePbuffer(Driver().dc, Driver().format, ValueOf(list, EGL_WIDTH_, 1),
                               ValueOf(list, EGL_HEIGHT_, 1), &nothing_else);
    if (!handle) {
        return nullptr;
    }
    return new Pbuffer{handle, Driver().GetPbufferDC(handle)};
}

u32 MakeCurrent(void*, void* drawn, void*, void* context) {
    if (!context) {
        return wglMakeCurrent(nullptr, nullptr);
    }
    return wglMakeCurrent(drawn ? static_cast<Pbuffer*>(drawn)->dc : Driver().dc,
                          static_cast<HGLRC>(context));
}

u32 DestroyContext(void*, void* context) {
    return wglDeleteContext(static_cast<HGLRC>(context));
}

u32 DestroySurface(void*, void* surface) {
    auto* const pbuffer = static_cast<Pbuffer*>(surface);
    Driver().ReleasePbufferDC(pbuffer->handle, pbuffer->dc);
    const BOOL gone = Driver().DestroyPbuffer(pbuffer->handle);
    delete pbuffer;
    return gone;
}

} // Anonymous namespace

void* FindEglFunction(const char* name) {
    static const std::array<std::pair<std::string_view, void*>, 10> functions{{
        {"eglGetProcAddress", reinterpret_cast<void*>(&GetFunction)},
        {"eglGetPlatformDisplay", reinterpret_cast<void*>(&GetPlatformDisplay)},
        {"eglInitialize", reinterpret_cast<void*>(&Initialize)},
        {"eglBindAPI", reinterpret_cast<void*>(&BindAPI)},
        {"eglChooseConfig", reinterpret_cast<void*>(&ChooseConfig)},
        {"eglCreateContext", reinterpret_cast<void*>(&CreateContext)},
        {"eglCreatePbufferSurface", reinterpret_cast<void*>(&CreatePbufferSurface)},
        {"eglMakeCurrent", reinterpret_cast<void*>(&MakeCurrent)},
        {"eglDestroyContext", reinterpret_cast<void*>(&DestroyContext)},
        {"eglDestroySurface", reinterpret_cast<void*>(&DestroySurface)},
    }};
    for (const auto& [known, function] : functions) {
        if (known == name) {
            return function;
        }
    }
    return nullptr;
}

} // namespace Fusion::Bench
