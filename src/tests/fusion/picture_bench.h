// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <array>
#include <chrono>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include "common/common_types.h"
#include "common/vector_math.h"
#include "core/frontend/framebuffer_layout.h"

namespace Core {
class System;
}

namespace Frontend {
class EmuWindow;
}

/// Draws a made-up picture through the real renderers, without a game and without a window on a
/// screen, and gives back what they drew. The console runs a few words of code of our own that
/// only wait, or it plays a program that is given to it. Needs a driver for Vulkan or OpenGL, which
/// may be one that draws on the processor.
///
/// Two ways to get a picture:
/// - Capture asks for a screenshot. It is drawn by the same functions as a window's picture
///   (DrawScreens and everything below it), with any layout.
/// - Window reads what arrived in the window itself, after the renderer copied its picture there.
///   There is no monitor, so what a compositor does with it afterwards is left out.
namespace Fusion::Bench {

enum class Api {
    Vulkan,
    OpenGL,
    OpenGLES,
};

const char* NameOf(Api api);

/// Red, green and blue from the top left corner, row by row
struct Picture {
    u32 width = 0;
    u32 height = 0;
    std::vector<u8> pixels;

    [[nodiscard]] Common::Vec3<u8> At(u32 x, u32 y) const {
        const u8* const pixel = &pixels[(static_cast<std::size_t>(y) * width + x) * 3];
        return {pixel[0], pixel[1], pixel[2]};
    }

    bool operator==(const Picture&) const = default;

    /// Writes a PNG file and says whether that worked
    bool Save(const std::string& path) const;
};

/// A triangle of a made-up picture, in the console's pixels from the top left of a screen
struct Triangle {
    struct Corner {
        float x;
        float y;
        Common::Vec3f color;
    };
    std::array<Corner, 3> corners;
};

using Drawing = std::vector<Triangle>;

/// A drawing with what the looks have to deal with: smooth colors, grays, thin lines, single
/// pixels, a disc. width is that of the screen, shift moves some of it like the other eye sees it.
Drawing MakeDrawing(u32 width, float shift = 0.0f);

/// A program that the console plays, and the buttons that are pressed meanwhile, as a script (see
/// Fusion::Headless::ScriptedInput). Each time it is played the same way.
struct PlayedProgram {
    std::string path;
    std::string buttons;
};

/// One console with one renderer. Only one can be there at a time. All settings that it changes,
/// and those that ResetSettings names, are again as they were once it is gone.
class Bench {
public:
    /// Gives nothing and the reason if there is no driver for it. As long as present_thread is off,
    /// Vulkan has every picture in the window when a refresh is over. Players have it on. With a
    /// program to play, nothing is drawn by hand. Throws std::runtime_error if it does not start.
    static std::unique_ptr<Bench> Create(Api api, std::string& problem, bool present_thread = false,
                                         const PlayedProgram* played = nullptr);
    ~Bench();

    [[nodiscard]] Core::System& System();

    /// Lets the renderer notice settings that changed, like the program does after its window
    /// for the settings closed.
    void ApplySettings();
    /// Has the console make its renderer anew. The window stays.
    void RecreateRenderer();
    /// Gives all settings about the layout, the colors, the look and the effects their defaults.
    void ResetSettings();

    /// Has the graphics card draw the pictures of the left eye, the right eye and the lower
    /// screen at this internal resolution, and shows them from then on.
    void Show(const Drawing& left, const Drawing& right, const Drawing& bottom, u32 resolution);
    /// Shows MakeDrawing on all of them.
    void ShowDrawing(u32 resolution);

    /// Draws something that no screen shows, with a cube map as its texture. What it needs stays
    /// set in the driver until the next drawing.
    void DrawWithCube();

    /// Fills both screens with a color, as games do when they switch a screen off.
    void Fill(bool top, bool bottom, const Common::Vec3<u8>& color);

    /// Gives the window this size and the layout that the settings ask for.
    void Resize(u32 width, u32 height);
    [[nodiscard]] Layout::FramebufferLayout WindowLayout() const;
    /// For what players do with the mouse in the window
    [[nodiscard]] Frontend::EmuWindow& EmuWindow();
    /// Shows a cross where the stylus points, or none.
    void SetCursor(bool visible, float x = 0.0f, float y = 0.0f);

    /// Has the renderer show a picture, as at the end of each of the console's refreshes. A program
    /// plays on until then. Throws std::runtime_error if it stops.
    void Refresh();
    /// How many refreshes there were since the start
    [[nodiscard]] u64 Refreshes() const;
    /// Refreshes until there were so many. PlayTo(239) and Capture give the picture of refresh 240.
    void PlayTo(u64 refresh);

    /// Refreshes and gives back a screenshot with that layout. While the game is paused, there is
    /// no refresh, and the last picture is drawn again.
    Picture Capture(const Layout::FramebufferLayout& layout, bool is_paused = false);
    /// What the window shows. Also for another thread.
    Picture Window();
    /// How many pictures arrived in the window so far. Also for another thread.
    [[nodiscard]] u64 WindowCount();
    /// Has the window take that long until it gives back one of its images. Only for Vulkan.
    void SetTimeForImage(std::chrono::milliseconds time);
    /// How often the window's images were made, and whether the newest wait for the monitor. Only
    /// for Vulkan.
    [[nodiscard]] std::pair<u32, bool> TimesMade();

    /// Refreshes with a video being recorded and gives back its picture, as a video keeps it. Only
    /// for OpenGL.
    Picture Video(const Layout::FramebufferLayout& layout);

    /// From then on the driver makes no new programs of shaders, like one that cannot compile them.
    void RefusePrograms(bool refuse);

    /// The log so far
    [[nodiscard]] std::string Log() const;

    class Impl;

private:
    explicit Bench(std::unique_ptr<Impl> impl);

    std::unique_ptr<Impl> impl;
};

/// Only the upper or only the lower screen, scale times as large as the console's. With upright,
/// the console is held by its side, as when is_rotated is off.
Layout::FramebufferLayout WholeScreen(bool bottom, u32 width, u32 height, bool upright = false);

} // namespace Fusion::Bench
