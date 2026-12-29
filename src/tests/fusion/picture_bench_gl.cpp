// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include "tests/fusion/picture_bench_window.h"

#ifdef ENABLE_OPENGL

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <thread>
#include <utility>
#include <glad/glad.h>
#include "common/dynamic_library.h"
#include "core/core.h"
#include "video_core/gpu.h"
#include "video_core/renderer_base.h"
#ifdef _WIN32
#include "tests/fusion/picture_bench_win.h"
#endif

namespace Fusion::Bench {

namespace {

// The few parts of EGL that make a context without a window. The library is opened by hand, so
// that the tests also build and start where there is none.
using EGLHandle = void*;
constexpr s32 EGL_TRUE_ = 1;
constexpr s32 EGL_NONE_ = 0x3038;
constexpr s32 EGL_SURFACE_TYPE_ = 0x3033;
constexpr s32 EGL_PBUFFER_BIT_ = 0x0001;
constexpr s32 EGL_RENDERABLE_TYPE_ = 0x3040;
constexpr s32 EGL_OPENGL_BIT_ = 0x0008;
constexpr s32 EGL_OPENGL_ES3_BIT_ = 0x0040;
constexpr s32 EGL_RED_SIZE_ = 0x3024;
constexpr s32 EGL_GREEN_SIZE_ = 0x3023;
constexpr s32 EGL_BLUE_SIZE_ = 0x3022;
constexpr s32 EGL_WIDTH_ = 0x3057;
constexpr s32 EGL_HEIGHT_ = 0x3056;
constexpr s32 EGL_MAJOR_ = 0x3098;
constexpr s32 EGL_MINOR_ = 0x30FB;
constexpr s32 EGL_PROFILE_ = 0x30FD;
constexpr s32 EGL_CORE_PROFILE_BIT_ = 0x0001;
constexpr u32 EGL_OPENGL_ES_API_ = 0x30A0;
constexpr u32 EGL_OPENGL_API_ = 0x30A2;
constexpr u32 EGL_PLATFORM_SURFACELESS_MESA_ = 0x31DD;

struct Egl {
#ifndef _WIN32
    Common::DynamicLibrary library;
#endif
    void* (*GetProcAddress)(const char*){};
    EGLHandle (*GetPlatformDisplay)(u32, void*, const std::intptr_t*){};
    u32 (*Initialize)(EGLHandle, s32*, s32*){};
    u32 (*BindAPI)(u32){};
    u32 (*ChooseConfig)(EGLHandle, const s32*, EGLHandle*, s32, s32*){};
    EGLHandle (*CreateContext)(EGLHandle, EGLHandle, EGLHandle, const s32*){};
    EGLHandle (*CreatePbufferSurface)(EGLHandle, EGLHandle, const s32*){};
    u32 (*MakeCurrent)(EGLHandle, EGLHandle, EGLHandle, EGLHandle){};
    u32 (*DestroyContext)(EGLHandle, EGLHandle){};
    u32 (*DestroySurface)(EGLHandle, EGLHandle){};

    bool Open() {
#ifdef _WIN32
        const auto look_up = &FindEglFunction;
#else
        if (!library.Load("libEGL.so.1")) {
            return false;
        }
        const auto look_up = [this](const char* name) { return library.GetSymbol<void*>(name); };
#endif
        const auto find = [&look_up](auto& function, const char* name) {
            function = reinterpret_cast<std::decay_t<decltype(function)>>(look_up(name));
            return function != nullptr;
        };
        return find(GetProcAddress, "eglGetProcAddress") &&
               find(GetPlatformDisplay, "eglGetPlatformDisplay") &&
               find(Initialize, "eglInitialize") && find(BindAPI, "eglBindAPI") &&
               find(ChooseConfig, "eglChooseConfig") && find(CreateContext, "eglCreateContext") &&
               find(CreatePbufferSurface, "eglCreatePbufferSurface") &&
               find(MakeCurrent, "eglMakeCurrent") && find(DestroyContext, "eglDestroyContext") &&
               find(DestroySurface, "eglDestroySurface");
    }
};

/// A context and the picture that stands in for its window
class Context final : public Frontend::GraphicsContext {
public:
    Context(Egl& egl_, EGLHandle display_, EGLHandle config, bool gles_, EGLHandle shared, u32 size)
        : egl{egl_}, display{display_}, gles{gles_} {
        egl.BindAPI(gles ? EGL_OPENGL_ES_API_ : EGL_OPENGL_API_);
        const std::array surface_attributes{EGL_WIDTH_, static_cast<s32>(size), EGL_HEIGHT_,
                                            static_cast<s32>(size), EGL_NONE_};
        surface = egl.CreatePbufferSurface(display, config, surface_attributes.data());
        const std::array desktop{EGL_MAJOR_, 4, EGL_MINOR_, 3, EGL_PROFILE_, EGL_CORE_PROFILE_BIT_,
                                 EGL_NONE_};
        const std::array mobile{EGL_MAJOR_, 3, EGL_MINOR_, 2, EGL_NONE_};
        context = egl.CreateContext(display, config, shared, gles ? mobile.data() : desktop.data());
    }
    ~Context() override {
        if (context) {
            egl.DestroyContext(display, context);
        }
        if (surface) {
            egl.DestroySurface(display, surface);
        }
    }

    bool IsGood() const {
        return context && surface;
    }
    bool IsGLES() override {
        return gles;
    }
    void MakeCurrent() override {
        egl.BindAPI(gles ? EGL_OPENGL_ES_API_ : EGL_OPENGL_API_);
        egl.MakeCurrent(display, surface, surface, context);
    }
    void DoneCurrent() override {
        egl.BindAPI(gles ? EGL_OPENGL_ES_API_ : EGL_OPENGL_API_);
        egl.MakeCurrent(display, nullptr, nullptr, nullptr);
    }

    EGLHandle context{};

private:
    Egl& egl;
    EGLHandle display;
    EGLHandle surface{};
    bool gles;
};

/// Counts the pictures on their way to the window.
class CountingMailbox final : public Frontend::TextureMailbox {
public:
    explicit CountingMailbox(std::unique_ptr<Frontend::TextureMailbox> inner_)
        : inner{std::move(inner_)} {}

    void ReloadRenderFrame(Frontend::Frame* frame, u32 width, u32 height) override {
        inner->ReloadRenderFrame(frame, width, height);
    }
    void ReloadPresentFrame(Frontend::Frame* frame, u32 width, u32 height) override {
        inner->ReloadPresentFrame(frame, width, height);
    }
    Frontend::Frame* GetRenderFrame() override {
        return inner->GetRenderFrame();
    }
    void ReleaseRenderFrame(Frontend::Frame* frame) override {
        inner->ReleaseRenderFrame(frame);
        ++count;
    }
    Frontend::Frame* TryGetPresentFrame(int timeout_ms) override {
        return inner->TryGetPresentFrame(timeout_ms);
    }

    std::atomic<u64> count{};

private:
    std::unique_ptr<Frontend::TextureMailbox> inner;
};

PFNGLGETPROGRAMIVPROC get_program{};

void APIENTRY NothingLinked(GLuint program, GLenum name, GLint* value) {
    get_program(program, name, value);
    if (name == GL_LINK_STATUS) {
        *value = GL_FALSE;
    }
}

/// Stands between the thread that records videos and the driver, and keeps a copy of a picture.
struct VideoReader {
    std::mutex mutex;
    Picture picture;
    int count = 0;
    PFNGLREADPIXELSPROC read{};

    static void APIENTRY Read(GLint x, GLint y, GLsizei width, GLsizei height, GLenum format,
                              GLenum type, void* pixels);
};

VideoReader video;

void VideoReader::Read(GLint x, GLint y, GLsizei width, GLsizei height, GLenum format, GLenum type,
                       void* pixels) {
    // The renderer reads into a buffer of the driver.
    GLint buffer = 0;
    glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &buffer);
    std::vector<u8> bytes(static_cast<std::size_t>(width) * height * 4);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    video.read(x, y, width, height, format, type, bytes.data());
    glBindBuffer(GL_PIXEL_PACK_BUFFER, static_cast<GLuint>(buffer));
    video.read(x, y, width, height, format, type, pixels);

    std::scoped_lock lock{video.mutex};
    ++video.count;
    video.picture = {static_cast<u32>(width), static_cast<u32>(height), {}};
    for (std::size_t i = 0; i < bytes.size(); i += 4) {
        video.picture.pixels.insert(video.picture.pixels.end(),
                                    {bytes[i + 2], bytes[i + 1], bytes[i]});
    }
}

class OpenGLWindow final : public BenchWindow {
public:
    explicit OpenGLWindow(bool gles_) : gles{gles_} {
        // Any size will do, but until there is one the renderer draws with what is in memory.
        UpdateCurrentFramebufferLayout(16, 16);
    }

    bool Open(std::string& problem) {
        if (!egl.Open()) {
            problem = "there is no libEGL";
            return false;
        }
        display = egl.GetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA_, nullptr, nullptr);
        if (!display || egl.Initialize(display, nullptr, nullptr) != EGL_TRUE_) {
            problem = "EGL has no display that works without a window";
            return false;
        }
        const std::array wanted{EGL_SURFACE_TYPE_,
                                EGL_PBUFFER_BIT_,
                                EGL_RENDERABLE_TYPE_,
                                gles ? EGL_OPENGL_ES3_BIT_ : EGL_OPENGL_BIT_,
                                EGL_RED_SIZE_,
                                8,
                                EGL_GREEN_SIZE_,
                                8,
                                EGL_BLUE_SIZE_,
                                8,
                                EGL_NONE_};
        s32 found = 0;
        if (egl.ChooseConfig(display, wanted.data(), &config, 1, &found) != EGL_TRUE_ ||
            found == 0) {
            problem = "EGL offers no suitable picture format";
            return false;
        }
        drawing = MakeContext(nullptr, 16);
        presenting = MakeContext(drawing->context, LargestWindow);
        if (!drawing->IsGood() || !presenting->IsGood()) {
            problem = gles ? "no context for OpenGL ES 3.2" : "no context for OpenGL 4.3";
            return false;
        }
        const Scoped scoped{*drawing};
        // glad keeps what an earlier test with desktop OpenGL had, and its functions are gone
        GLAD_GL_ARB_buffer_storage = 0;
        GLAD_GL_ARB_clear_texture = 0;
        const auto load = gles ? gladLoadGLES2Loader : gladLoadGLLoader;
        if (!load(egl.GetProcAddress)) {
            problem = "the OpenGL functions did not load";
            return false;
        }
        return true;
    }

    bool IsGLES() override {
        return gles;
    }
    void MakeCurrent() override {
        drawing->MakeCurrent();
        is_current = true;
    }
    void DoneCurrent() override {
        is_current = false;
        drawing->DoneCurrent();
    }
    std::unique_ptr<GraphicsContext> CreateSharedContext() const override {
        return const_cast<OpenGLWindow*>(this)->MakeContext(drawing->context, 16);
    }

    void Watch(Core::System&) override {
        auto counting = std::make_unique<CountingMailbox>(std::move(mailbox));
        counter = counting.get();
        mailbox = std::move(counting);
    }
    void StopWatching() override {
        counter = nullptr;
    }
    void RefusePrograms(bool refuse) override {
        if (refuse) {
            get_program = std::exchange(glad_glGetProgramiv, &NothingLinked);
        } else {
            glad_glGetProgramiv = get_program;
        }
    }

    Picture Read(Core::System& system) override {
        // Like in the program, the window is drawn with a context of its own.
        const bool give_back = is_current;
        presenting->MakeCurrent();
        const auto& layout = GetFramebufferLayout();
        glClearColor(1.0f, 0.0f, 1.0f, 1.0f);
        system.GPU().Renderer().TryPresent(100, false);
        std::vector<u8> bytes(static_cast<std::size_t>(layout.width) * layout.height * 4);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glReadPixels(0, 0, layout.width, layout.height, GL_RGBA, GL_UNSIGNED_BYTE, bytes.data());
        presenting->DoneCurrent();
        if (give_back) {
            drawing->MakeCurrent();
        }

        Picture picture{layout.width, layout.height, {}};
        picture.pixels.reserve(static_cast<std::size_t>(layout.width) * layout.height * 3);
        for (u32 y = layout.height; y-- > 0;) {
            const u8* row = &bytes[static_cast<std::size_t>(y) * layout.width * 4];
            for (u32 x = 0; x < layout.width; ++x, row += 4) {
                picture.pixels.insert(picture.pixels.end(), row, row + 3);
            }
        }
        return picture;
    }
    Picture ReadVideo(const std::function<void()>& refresh) override {
        video.count = 0;
        video.read = std::exchange(glad_glReadPixels, &VideoReader::Read);
        // The first one may be left over from the video before.
        for (int i = 0; i < 100; ++i) {
            refresh();
            std::this_thread::sleep_for(std::chrono::milliseconds{20});
            std::scoped_lock lock{video.mutex};
            if (video.count >= 3) {
                break;
            }
        }
        glad_glReadPixels = video.read;
        std::scoped_lock lock{video.mutex};
        return std::move(video.picture);
    }
    u64 Count() override {
        return counter ? counter->count.load() : 0;
    }

private:
    std::unique_ptr<Context> MakeContext(EGLHandle shared, u32 size) {
        return std::make_unique<Context>(egl, display, config, gles, shared, size);
    }

    bool gles;
    static thread_local bool is_current;
    Egl egl;
    EGLHandle display{};
    EGLHandle config{};
    std::unique_ptr<Context> drawing;
    std::unique_ptr<Context> presenting;
    CountingMailbox* counter{};
};

thread_local bool OpenGLWindow::is_current = false;

} // Anonymous namespace

std::unique_ptr<BenchWindow> MakeOpenGLWindow(bool gles, std::string& problem) {
    auto window = std::make_unique<OpenGLWindow>(gles);
    if (!window->Open(problem)) {
        return nullptr;
    }
    return window;
}

} // namespace Fusion::Bench

#else

namespace Fusion::Bench {

std::unique_ptr<BenchWindow> MakeOpenGLWindow(bool, std::string& problem) {
    problem = "this build has no OpenGL";
    return nullptr;
}

} // namespace Fusion::Bench

#endif
