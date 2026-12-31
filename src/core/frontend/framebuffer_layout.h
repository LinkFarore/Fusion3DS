// Copyright 2016-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#pragma once

#include "common/math_util.h"
#include "common/settings.h"
#include "fusion/screens/pieces.h"
#include "fusion/screens/small_screen.h"

namespace Layout {

/// Orientation of the 3DS displays
enum class DisplayOrientation {
    Landscape,        // Default orientation of the 3DS
    Portrait,         // 3DS rotated 90 degrees counter-clockwise
    LandscapeFlipped, // 3DS rotated 180 degrees counter-clockwise
    PortraitFlipped,  // 3DS rotated 270 degrees counter-clockwise
};

/// Describes the horizontal coordinates for the right eye screen when using Cardboard VR
struct CardboardSettings {
    u32 top_screen_right_eye;
    u32 bottom_screen_right_eye;
    s32 user_x_shift;
};

/// Describes the layout of the window framebuffer (size and top/bottom screen positions)
struct FramebufferLayout {
    u32 width;
    u32 height;
    bool top_screen_enabled;
    bool bottom_screen_enabled;
    Common::Rectangle<u32> top_screen;
    Common::Rectangle<u32> bottom_screen;
    // is_rotated is true when the screen is in landscape mode - not sure why!
    bool is_rotated = true;
    bool additional_screen_enabled = false;
    // top_opacity is currently not used but could be used in the future
    float top_opacity = 1.0f;
    float bottom_opacity = 1.0f;
    bool additional_screen_is_bottom = false;
    Common::Rectangle<u32> additional_screen;
    CardboardSettings cardboard;

    /**
     * Returns the ratio of pixel size of the top screen, compared to the native size of the 3DS
     * screen.
     */
    u32 GetScalingRatio() const;

    /**
     * Check if the given x/y coordinates are within the touchpad specified by the framebuffer
     * layout
     * @param framebuffer_x Framebuffer x-coordinate to check
     * @param framebuffer_y Framebuffer y-coordinate to check
     * @return True if the coordinates are within the touchpad, otherwise false
     */
    bool IsWithinTouchscreen(unsigned framebuffer_x, unsigned framebuffer_y) const;

    static float GetAspectRatioValue(Settings::AspectRatio aspect_ratio);

    Settings::StereoRenderOption render_3d_mode = Settings::values.render_3d.GetValue();

    /// Fusion3DS: the top screen is drawn on top of the bottom one, so it takes the clicks there
    bool top_screen_covers = false;

    /// Fusion3DS: the bottom screen is drawn after the top one, even if the screens are swapped.
    /// Only then the top_opacity counts for a top screen that has nothing behind it.
    bool bottom_screen_is_last = false;

    /// Fusion3DS: drawn over the screens, with which the small one can be moved. Only windows have
    /// them, never screenshots or videos.
    Fusion::SmallScreen::Marks marks{};

    /// Fusion3DS: without the player's look, for pictures that something is cut from
    bool is_plain = false;

    /// Fusion3DS: parts of the screens that are drawn over the picture. They lie in this layout
    /// like its screens, so for the 3D modes with two pictures see DrawingsOf.
    Fusion::Pieces::ShownPieces pieces{};

    /// Fusion3DS: whether something of the screen is to be seen
    [[nodiscard]] bool ShowsTop() const {
        return top_screen_enabled || pieces.Has(true);
    }
    [[nodiscard]] bool ShowsBottom() const {
        return bottom_screen_enabled || pieces.Has(false);
    }

    /// Fusion3DS: the pixel of the screens that is drawn at this one of the window. In the 3D modes
    /// with two pictures it is the one of the left eye.
    [[nodiscard]] std::pair<float, float> FromWindow(float x, float y) const;
};

/**
 * Method to create a rotated copy of a framebuffer layout, used to rotate to upright mode
 */
FramebufferLayout reverseLayout(FramebufferLayout layout);

/**
 * Factory method for constructing a default FramebufferLayout with screens on top of one another
 * @param width Window framebuffer width in pixels
 * @param height Window framebuffer height in pixels
 * @param is_swapped if true, the bottom screen will be displayed above the top screen
 * @param upright if true, the screens will be rotated 90 degrees anti-clockwise
 * @return Newly created FramebufferLayout object with default screen regions initialized
 */
FramebufferLayout DefaultFrameLayout(u32 width, u32 height, bool is_swapped, bool upright);

/**
 * Factory method for constructing the mobile Full Width (Default) layout
 * Two screens at top, full width (so different heights)
 * @param width Window framebuffer width in pixels
 * @param height Window framebuffer height in pixels
 * @param is_swapped if true, the bottom screen will be displayed above the top screen
 * @return Newly created FramebufferLayout object with mobile portrait screen regions initialized
 */
FramebufferLayout PortraitTopFullFrameLayout(u32 width, u32 height, bool is_swapped,
                                             bool upright = false);

/**
 * Factory method for constructing the mobile Original layout
 * Two screens at top, equal heights
 * @param width Window framebuffer width in pixels
 * @param height Window framebuffer height in pixels
 * @param is_swapped if true, the bottom screen will be displayed above the top screen
 * @return Newly created FramebufferLayout object with mobile portrait screen regions initialized
 */
FramebufferLayout PortraitOriginalLayout(u32 width, u32 height, bool is_swapped,
                                         bool upright = false);

/**
 * Factory method for constructing a FramebufferLayout with only the top or bottom screen
 * @param width Window framebuffer width in pixels
 * @param height Window framebuffer height in pixels
 * @param is_swapped if true, the bottom screen will be displayed (and the top won't be displayed)
 * @param upright if true, the screens will be rotated 90 degrees anti-clockwise
 * @return Newly created FramebufferLayout object with default screen regions initialized
 */
FramebufferLayout SingleFrameLayout(u32 width, u32 height, bool is_swapped, bool upright);

/**
 * Factory method for constructing a Frame with differently sized top and bottom windows
 * @param width Window framebuffer width in pixels
 * @param height Window framebuffer height in pixels
 * @param is_swapped if true, the bottom screen will be the large display
 * @param upright if true, the screens will be rotated 90 degrees anti-clockwise
 * @param scale_factor The ratio between the large screen with respect to the smaller screen
 * @param vertical_alignment The vertical alignment of the smaller screen relative to the larger
 * screen
 * @return Newly created FramebufferLayout object with default screen regions initialized
 */
FramebufferLayout LargeFrameLayout(u32 width, u32 height, bool is_swapped, bool upright,
                                   float scale_factor,
                                   Settings::SmallScreenPosition small_screen_position);
/**
 * Fusion3DS: Factory method for a FramebufferLayout with one screen as large as the window allows
 * and the other one small on top of it, near an edge
 * @param width Window framebuffer width in pixels
 * @param height Window framebuffer height in pixels
 * @param is_swapped if true, the top screen will be the small one
 * @param upright if true, the screens will be rotated 90 degrees anti-clockwise
 * @param scale_factor how many times lower than the window the small screen is
 * @param position where the small screen goes
 * @param hidden if true, the small screen is not shown
 * @param place where the player has put the small screen. It counts instead of the position and the
 * scale factor, unless it is the usual one.
 * @return Newly created FramebufferLayout object
 */
FramebufferLayout OverlayLayout(u32 width, u32 height, bool is_swapped, bool upright,
                                float scale_factor, Settings::SmallScreenPosition position,
                                bool hidden, const Fusion::SmallScreen::Place& place = {});

/// Fusion3DS: where the setting puts the small screen of the Overlay layout
Fusion::SmallScreen::Place SmallScreenPlace();

/// Fusion3DS: both screens and a window of this size, for Fusion::SmallScreen. If the console is
/// held by its side, the width and the height change places.
Fusion::SmallScreen::Space OverlaySpace(u32 width, u32 height, bool is_swapped, bool upright);

/// Fusion3DS: the page of the setting screen_pieces that the Overlay layout shows now, if any
std::optional<Fusion::Pieces::Page> ShownPage();

/// Goes on to the next page for the screen that is the big one now. The layout has to be made anew
/// afterwards. Returns whether there is another one.
bool ShowNextPage();

/// Fusion3DS: whether the Overlay layout leaves the small screen out
bool IsSmallScreenHidden();

/// Fusion3DS: a finished Overlay layout with the pieces of that page. If two pictures lie beside
/// each other, `width` is that of one of them.
FramebufferLayout WithPieces(FramebufferLayout layout, const Fusion::Pieces::Page& page, u32 width);

/// Fusion3DS: what a renderer does for one of the pieces, for each eye: the whole screen, of which
/// only the clip may be seen
struct PieceDrawing {
    Common::Rectangle<float> screen;
    Common::Rectangle<u32> clip;
    bool is_right_eye = false;
};
struct PieceDrawings {
    std::array<PieceDrawing, 2> drawings;
    u32 count = 1;
};
PieceDrawings DrawingsOf(const FramebufferLayout& layout, const Fusion::Pieces::Shown& piece);

/// Fusion3DS: turns a rectangle of such a space into one of a layout that reverseLayout has turned
Common::Rectangle<u32> TurnedToUpright(const Common::Rectangle<u32>& rect, u32 layout_height);

/// Fusion3DS: the layout with the whole bottom screen large in the middle and the top screen darker
/// behind it. A layout that shows the bottom screen as large already stays as it is.
FramebufferLayout WithLargeBottomScreen(FramebufferLayout layout);

/**
 * Factory method for constructing a frame with 2.5 times bigger top screen on the right,
 * and 1x top and bottom screen on the left
 * @param width Window framebuffer width in pixels
 * @param height Window framebuffer height in pixels
 * @param is_swapped if true, the bottom screen will be the large display
 * @param upright if true, the screens will be rotated 90 degrees anti-clockwise
 * @param scale_factor determines the proportion of large to small. Must be >= 1
 * @param small_screen_position determines where the small screen appears relative to the large
 * screen
 * @return Newly created FramebufferLayout object with default screen regions initialized
 */
FramebufferLayout HybridScreenLayout(u32 width, u32 height, bool swapped, bool upright);

/**
 * Factory method for constructing a Frame with the Top screen and bottom
 * screen on separate windows
 * @param width Window framebuffer width in pixels
 * @param height Window framebuffer height in pixels
 * @param is_secondary if true, the bottom screen will be enabled instead of the top screen
 * @return Newly created FramebufferLayout object with default screen regions initialized
 */
FramebufferLayout SeparateWindowsLayout(u32 width, u32 height, bool is_secondary, bool upright);

/**
 * Method for constructing the secondary layout for Android, based on
 * the appropriate setting.
 * @param width Window framebuffer width in pixels
 * @param height Window framebuffer height in pixels
 */
FramebufferLayout AndroidSecondaryLayout(u32 width, u32 height);

/**
 * Factory method for constructing a custom FramebufferLayout
 * @param width Window framebuffer width in pixels
 * @param height Window framebuffer height in pixels
 * @return Newly created FramebufferLayout object with default screen regions initialized
 */
FramebufferLayout CustomFrameLayout(u32 width, u32 height, bool is_swapped,
                                    bool is_portrait_mode = false);

/**
 * Convenience method to get frame layout by resolution scale
 * Read from the current settings to determine which layout to use.
 * @param res_scale resolution scale factor
 * @param is_portrait_mode defaults to false
 * @param keeps_scale Fusion3DS: whether the scale is also kept if the look that is shown has a
 * pattern that needs more
 */
FramebufferLayout FrameLayoutFromResolutionScale(u32 res_scale, bool is_secondary = false,
                                                 bool is_portrait_mode = false,
                                                 bool keeps_scale = false);

/**
 * Convenience method for transforming a frame layout when using Cardboard VR
 * @param layout frame layout to transform
 * @return layout transformed with the user cardboard settings
 */
FramebufferLayout GetCardboardSettings(const FramebufferLayout& layout);

std::pair<unsigned, unsigned> GetMinimumSizeFromLayout(Settings::LayoutOption layout,
                                                       bool upright_screen);

std::pair<unsigned, unsigned> GetMinimumSizeFromPortraitLayout();

} // namespace Layout
