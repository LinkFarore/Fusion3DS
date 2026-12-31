// Copyright 2014-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <cmath>
#include <mutex>
#include <utility>
#include "common/settings.h"
#include "core/3ds.h"
#include "core/frontend/emu_window.h"
#include "core/frontend/input.h"

namespace Frontend {
/// We need a global touch state that is shared across the different window instances
static std::weak_ptr<EmuWindow::TouchState> global_touch_state;

GraphicsContext::~GraphicsContext() = default;

class EmuWindow::TouchState : public Input::Factory<Input::TouchDevice>,
                              public std::enable_shared_from_this<TouchState> {
public:
    std::unique_ptr<Input::TouchDevice> Create(const Common::ParamPackage&) override {
        return std::make_unique<Device>(shared_from_this());
    }

    std::mutex mutex;

    bool touch_pressed = false; ///< True if touchpad area is currently pressed, otherwise false
    float touch_x = 0.0f;       ///< Touchpad X-position
    float touch_y = 0.0f;       ///< Touchpad Y-position

    u64 press_count = 0;       ///< Number of touches that have started
    float last_press_x = 0.0f; ///< X-position of the most recent touch before its release
    float last_press_y = 0.0f; ///< Y-position of the most recent touch before its release

private:
    class Device : public Input::TouchDevice {
    public:
        explicit Device(std::weak_ptr<TouchState>&& touch_state) : touch_state(touch_state) {
            // devices are recreated relatively often, including on certain hotkey presses
            // so need to keep the old press_count to avoid phantom presses
            if (auto state = touch_state.lock()) {
                std::scoped_lock guard{state->mutex};
                seen_press_count = state->press_count;
            }
        }
        std::tuple<float, float, bool> GetStatus() const override {
            if (auto state = touch_state.lock()) {
                std::scoped_lock guard{state->mutex};
                // Make sure touch events that are shorter than the read period are also seen.
                if (!state->touch_pressed && seen_press_count != state->press_count) {
                    seen_press_count = state->press_count;
                    return std::make_tuple(state->last_press_x, state->last_press_y, true);
                }
                seen_press_count = state->press_count;
                return std::make_tuple(state->touch_x, state->touch_y, state->touch_pressed);
            }
            return std::make_tuple(0.0f, 0.0f, false);
        }

    private:
        std::weak_ptr<TouchState> touch_state;
        mutable u64 seen_press_count = 0;
    };
};

EmuWindow::EmuWindow() {
    CreateTouchState();
};

EmuWindow::EmuWindow(bool is_secondary_) : is_secondary{is_secondary_} {
    CreateTouchState();
}

EmuWindow::~EmuWindow() = default;

Settings::StereoRenderOption EmuWindow::get3DMode() const {
    Settings::StereoRenderOption render_3d_mode = Settings::values.render_3d.GetValue();
#ifndef ANDROID
    // on desktop, if separate windows and this is the bottom screen, then no stereo
    if (Settings::values.layout_option.GetValue() == Settings::LayoutOption::SeparateWindows &&
        ((!is_secondary && Settings::values.swap_screen.GetValue()) ||
         (is_secondary && !Settings::values.swap_screen.GetValue()))) {
        render_3d_mode = Settings::StereoRenderOption::Off;
    }
#else
    // adjust the StereoRenderOption setting to Off if appropriate on mobile
    Settings::StereoWhichDisplay whichDisplay = Settings::values.render_3d_which_display.GetValue();
    if (whichDisplay == Settings::StereoWhichDisplay::None ||
        whichDisplay == Settings::StereoWhichDisplay::PrimaryOnly && is_secondary ||
        whichDisplay == Settings::StereoWhichDisplay::SecondaryOnly && !is_secondary) {
        render_3d_mode = Settings::StereoRenderOption::Off;
    }
#endif
    return render_3d_mode;
}

std::tuple<unsigned, unsigned> EmuWindow::ClipToTouchScreen(unsigned new_x, unsigned new_y) const {

    Settings::StereoRenderOption render_3d_mode = get3DMode();

    if (new_x >= framebuffer_layout.width / 2) {
        if (render_3d_mode == Settings::StereoRenderOption::SideBySide ||
            render_3d_mode == Settings::StereoRenderOption::SideBySideFull)
            new_x -= framebuffer_layout.width / 2;
        else if (render_3d_mode == Settings::StereoRenderOption::CardboardVR)
            new_x -=
                (framebuffer_layout.width / 2) - (framebuffer_layout.cardboard.user_x_shift * 2);
    }

    if (render_3d_mode == Settings::StereoRenderOption::SideBySide) {
        new_x = std::max(new_x, framebuffer_layout.bottom_screen.left / 2);
        new_x = std::min(new_x, framebuffer_layout.bottom_screen.right / 2 - 1);
    } else {
        new_x = std::max(new_x, framebuffer_layout.bottom_screen.left);
        new_x = std::min(new_x, framebuffer_layout.bottom_screen.right - 1);
    }

    new_y = std::max(new_y, framebuffer_layout.bottom_screen.top);
    new_y = std::min(new_y, framebuffer_layout.bottom_screen.bottom - 1);

    return std::make_tuple(new_x, new_y);
}

void EmuWindow::CreateTouchState() {
    touch_state = global_touch_state.lock();
    if (touch_state) {
        return;
    }
    touch_state = std::make_shared<TouchState>();
    Input::RegisterFactory<Input::TouchDevice>("emu_window", touch_state);
    global_touch_state = touch_state;
}

bool EmuWindow::TouchPressed(unsigned framebuffer_x, unsigned framebuffer_y) {
    const auto [x, y] = framebuffer_layout.FromWindow(static_cast<float>(framebuffer_x),
                                                      static_cast<float>(framebuffer_y));
    touched_screen.reset();
    page_after_touch = 0;
    if (const auto* const piece = framebuffer_layout.pieces.At(x, y)) {
        page_after_touch = piece->next_page;
        if (piece->takes_taps) {
            touched_screen = piece->screen;
            TouchPiece(x, y);
        }
        return true;
    }
    return TouchLowerScreen(framebuffer_x, framebuffer_y);
}

bool EmuWindow::TouchLowerScreen(unsigned framebuffer_x, unsigned framebuffer_y) {
    if (!framebuffer_layout.IsWithinTouchscreen(framebuffer_x, framebuffer_y))
        return false;
    Settings::StereoRenderOption render_3d_mode = get3DMode();

    if (framebuffer_x >= framebuffer_layout.width / 2) {
        if (render_3d_mode == Settings::StereoRenderOption::SideBySide ||
            render_3d_mode == Settings::StereoRenderOption::SideBySideFull)
            framebuffer_x -= framebuffer_layout.width / 2;
        else if (render_3d_mode == Settings::StereoRenderOption::CardboardVR)
            framebuffer_x -=
                (framebuffer_layout.width / 2) - (framebuffer_layout.cardboard.user_x_shift * 2);
    }

    std::scoped_lock guard(touch_state->mutex);

    if (render_3d_mode == Settings::StereoRenderOption::SideBySide) {
        touch_state->touch_x =
            static_cast<float>(framebuffer_x - framebuffer_layout.bottom_screen.left / 2) /
            (framebuffer_layout.bottom_screen.right / 2 -
             framebuffer_layout.bottom_screen.left / 2);
    } else {
        touch_state->touch_x =
            static_cast<float>(framebuffer_x - framebuffer_layout.bottom_screen.left) /
            (framebuffer_layout.bottom_screen.right - framebuffer_layout.bottom_screen.left);
    }
    touch_state->touch_y =
        static_cast<float>(framebuffer_y - framebuffer_layout.bottom_screen.top) /
        (framebuffer_layout.bottom_screen.bottom - framebuffer_layout.bottom_screen.top);

    if (!framebuffer_layout.is_rotated) {
        std::swap(touch_state->touch_x, touch_state->touch_y);
        touch_state->touch_x = 1.f - touch_state->touch_x;
    }

    if (!touch_state->touch_pressed) {
        touch_state->press_count++;
    }
    touch_state->touch_pressed = true;
    return true;
}

void EmuWindow::TouchPiece(float x, float y) {
    // The whole screen at the piece's size, so a finger can also slide off the piece
    const auto& screen = *touched_screen;
    x = std::clamp((x - screen.left) / (screen.right - screen.left), 0.0f, 1.0f);
    y = std::clamp((y - screen.top) / (screen.bottom - screen.top), 0.0f, 1.0f);
    if (!framebuffer_layout.is_rotated) {
        std::swap(x, y);
        x = 1.0f - x;
    }
    std::scoped_lock guard(touch_state->mutex);
    touch_state->touch_x = x;
    touch_state->touch_y = y;
    if (!touch_state->touch_pressed) {
        touch_state->press_count++;
    }
    touch_state->touch_pressed = true;
}

void EmuWindow::TouchReleased() {
    touched_screen.reset();
    {
        std::scoped_lock guard{touch_state->mutex};
        if (touch_state->touch_pressed) {
            touch_state->last_press_x = touch_state->touch_x;
            touch_state->last_press_y = touch_state->touch_y;
        }
        touch_state->touch_pressed = false;
        touch_state->touch_x = 0;
        touch_state->touch_y = 0;
    }
    if (const u32 page = std::exchange(page_after_touch, 0); page != 0) {
        const auto pages = Fusion::Pieces::Parse(Settings::values.screen_pieces.GetValue());
        // Not to a page that needs the screens to be swapped
        if (pages && page <= pages->size() &&
            (*pages)[page - 1].is_lower_big == Settings::values.swap_screen.GetValue()) {
            Fusion::Pieces::ShowPage(page - 1);
            UpdateLayoutAgain();
        }
    }
}

void EmuWindow::TouchMoved(unsigned framebuffer_x, unsigned framebuffer_y) {
    if (!touch_state->touch_pressed)
        return;

    if (touched_screen) {
        const auto [x, y] = framebuffer_layout.FromWindow(static_cast<float>(framebuffer_x),
                                                          static_cast<float>(framebuffer_y));
        TouchPiece(x, y);
        return;
    }
    if (!framebuffer_layout.IsWithinTouchscreen(framebuffer_x, framebuffer_y))
        std::tie(framebuffer_x, framebuffer_y) = ClipToTouchScreen(framebuffer_x, framebuffer_y);

    TouchLowerScreen(framebuffer_x, framebuffer_y);
}

void EmuWindow::UpdateCurrentFramebufferLayout(u32 width, u32 height, bool is_portrait_mode) {
    Layout::FramebufferLayout layout;
    is_portrait = is_portrait_mode;
    const Settings::LayoutOption layout_option = Settings::values.layout_option.GetValue();
    const Settings::StereoRenderOption stereo_option = get3DMode();
    bool render_full_stereo = (stereo_option == Settings::StereoRenderOption::SideBySideFull);
    bool is_bottom = is_secondary;
    if (Settings::values.swap_screen.GetValue())
        is_bottom = !is_bottom;

    const Settings::PortraitLayoutOption portrait_layout_option =
        Settings::values.portrait_layout_option.GetValue();
    const auto min_size = is_portrait_mode
                              ? Layout::GetMinimumSizeFromPortraitLayout()
                              : Layout::GetMinimumSizeFromLayout(
                                    layout_option, Settings::values.upright_screen.GetValue());

    width = std::max(width, min_size.first);
    height = std::max(height, min_size.second);
    if (render_full_stereo) {
        width = width / 2;
    }
    if (is_portrait_mode) {
        switch (portrait_layout_option) {
        case Settings::PortraitLayoutOption::PortraitTopFullWidth:
            layout = Layout::PortraitTopFullFrameLayout(width, height,
                                                        Settings::values.swap_screen.GetValue(),
                                                        Settings::values.upright_screen.GetValue());
            break;
        case Settings::PortraitLayoutOption::PortraitCustomLayout:
            layout = Layout::CustomFrameLayout(
                width, height, Settings::values.swap_screen.GetValue(), is_portrait_mode);
            break;
        case Settings::PortraitLayoutOption::PortraitOriginal:
            layout = Layout::PortraitOriginalLayout(width, height,
                                                    Settings::values.swap_screen.GetValue(),
                                                    Settings::values.upright_screen.GetValue());
            break;
        }
    } else {
        switch (layout_option) {
        case Settings::LayoutOption::CustomLayout:
            layout = Layout::CustomFrameLayout(
                width, height, Settings::values.swap_screen.GetValue(), is_portrait_mode);
            break;
        case Settings::LayoutOption::SingleScreen:
            layout =
                Layout::SingleFrameLayout(width, height, Settings::values.swap_screen.GetValue(),
                                          Settings::values.upright_screen.GetValue());
            break;
        case Settings::LayoutOption::LargeScreen:
            layout =
                Layout::LargeFrameLayout(width, height, Settings::values.swap_screen.GetValue(),
                                         Settings::values.upright_screen.GetValue(),
                                         Settings::values.large_screen_proportion.GetValue(),
                                         Settings::values.small_screen_position.GetValue());
            break;
        case Settings::LayoutOption::Overlay:
            layout = Layout::OverlayLayout(width, height, Settings::values.swap_screen.GetValue(),
                                           Settings::values.upright_screen.GetValue(),
                                           Settings::values.large_screen_proportion.GetValue(),
                                           Settings::values.small_screen_position.GetValue(),
                                           Layout::IsSmallScreenHidden(),
                                           held_place ? *held_place : Layout::SmallScreenPlace());
            break;
        case Settings::LayoutOption::HybridScreen:
            layout =
                Layout::HybridScreenLayout(width, height, Settings::values.swap_screen.GetValue(),
                                           Settings::values.upright_screen.GetValue());
            break;
        case Settings::LayoutOption::SideScreen:
            layout =
                Layout::LargeFrameLayout(width, height, Settings::values.swap_screen.GetValue(),
                                         Settings::values.upright_screen.GetValue(), 1.0f,
                                         Settings::SmallScreenPosition::MiddleRight);
            break;
#ifndef ANDROID
        case Settings::LayoutOption::SeparateWindows:
            layout = Layout::SeparateWindowsLayout(width, height, is_secondary,
                                                   Settings::values.upright_screen.GetValue());
            break;
#endif
        case Settings::LayoutOption::Default:
        default:
            layout =
                Layout::DefaultFrameLayout(width, height, Settings::values.swap_screen.GetValue(),
                                           Settings::values.upright_screen.GetValue());
            break;
        }
    }
#ifdef ANDROID
    if (is_secondary) {
        layout = Layout::AndroidSecondaryLayout(width, height);
    }
#endif

    if (shows_lower_screen_large && CanShowLowerScreenLarge()) {
        layout = Layout::WithLargeBottomScreen(layout);
    }
    if (render_full_stereo) {
        layout.width = width * 2;
    }
    UpdateMinimumWindowSize(min_size);

    if (Settings::values.render_3d.GetValue() == Settings::StereoRenderOption::CardboardVR) {
        layout = Layout::GetCardboardSettings(layout);
    }
    layout.render_3d_mode = stereo_option;
    if (const auto page = is_secondary || is_portrait_mode || layout.bottom_screen_is_last
                              ? std::nullopt
                              : Layout::ShownPage()) {
        layout = Layout::WithPieces(layout, *page, render_full_stereo ? width : layout.width);
    }
    if (shows_handles && CanMoveSmallScreen()) {
        const SmallScreen now = SmallScreenIn(layout.width, layout.height);
        const auto marks = Fusion::SmallScreen::MarksOf(
            now.space, now.place, now.rect, drag ? drag->Side() : std::nullopt, small_screen_scale);
        for (const auto& mark : marks) {
            layout.marks.Add(now.is_upright ? Layout::TurnedToUpright(mark.rect, layout.height)
                                            : mark.rect,
                             mark.color);
        }
    }
    NotifyFramebufferLayoutChanged(layout);
}

void EmuWindow::NotifyFramebufferLayoutChanged(const Layout::FramebufferLayout& layout) {
    const auto parts = [](const Layout::FramebufferLayout& of) {
        return std::tie(of.top_screen_enabled, of.bottom_screen_enabled, of.top_screen,
                        of.bottom_screen, of.is_rotated, of.additional_screen_enabled,
                        of.additional_screen, of.top_opacity, of.bottom_opacity, of.marks,
                        of.bottom_screen_is_last, of.pieces);
    };
    std::scoped_lock lock{layout_mutex};
    if (framebuffer_layout.width == layout.width && framebuffer_layout.height == layout.height &&
        parts(framebuffer_layout) != parts(layout)) {
        layout_changed = true;
    }
    framebuffer_layout = layout;
}

void EmuWindow::UpdateLayoutAgain() {
    UpdateCurrentFramebufferLayout(framebuffer_layout.width, framebuffer_layout.height,
                                   is_portrait);
}

bool EmuWindow::CanShowLowerScreenLarge() const {
#ifndef ANDROID // there is no such layout
    if (Settings::values.layout_option.GetValue() == Settings::LayoutOption::SeparateWindows) {
        return false;
    }
#endif
    return !is_secondary && Settings::GetWorkingGraphicsAPI() != Settings::GraphicsAPI::Software &&
           Settings::values.render_3d.GetValue() != Settings::StereoRenderOption::CardboardVR;
}

void EmuWindow::ShowLowerScreenLarge(bool shows) {
    if (shows_lower_screen_large == shows) {
        return;
    }
    DropSmallScreen();
    shows_lower_screen_large = shows;
    const auto before = framebuffer_layout.bottom_screen;
    UpdateLayoutAgain();
    if (framebuffer_layout.bottom_screen != before) {
        TouchReleased();
    }
}

bool EmuWindow::CanMoveSmallScreen() const {
    if (is_secondary || is_portrait || shows_lower_screen_large ||
        Settings::values.layout_option.GetValue() != Settings::LayoutOption::Overlay ||
        Layout::IsSmallScreenHidden() ||
        Settings::GetWorkingGraphicsAPI() == Settings::GraphicsAPI::Software) {
        return false;
    }
    // These show every screen twice
    const auto mode = get3DMode();
    return mode != Settings::StereoRenderOption::SideBySide &&
           mode != Settings::StereoRenderOption::SideBySideFull &&
           mode != Settings::StereoRenderOption::CardboardVR;
}

std::pair<s32, s32> EmuWindow::SmallScreen::ToSpace(s32 x, s32 y) const {
    return is_upright ? std::pair{static_cast<s32>(space.width) - 1 - y, x} : std::pair{x, y};
}

EmuWindow::SmallScreen EmuWindow::SmallScreenIn(u32 width, u32 height) const {
    const bool is_swapped = Settings::values.swap_screen.GetValue();
    const bool is_upright = Settings::values.upright_screen.GetValue();
    SmallScreen now{
        .space = Layout::OverlaySpace(width, height, is_swapped, is_upright),
        .place = held_place ? *held_place : Layout::SmallScreenPlace(),
        .rect = {},
        .is_upright = is_upright,
    };
    const auto layout =
        Layout::OverlayLayout(now.space.width, now.space.height, is_swapped, false,
                              Settings::values.large_screen_proportion.GetValue(),
                              Settings::values.small_screen_position.GetValue(), false, now.place);
    now.rect = is_swapped ? layout.top_screen : layout.bottom_screen;
    return now;
}

bool EmuWindow::IsNearSmallScreen(s32 x, s32 y) const {
    if (!CanMoveSmallScreen()) {
        return false;
    }
    const SmallScreen now = CurrentSmallScreen();
    const auto handles =
        Fusion::SmallScreen::HandlesOf(now.space, now.place, now.rect, small_screen_scale);
    const auto [at_x, at_y] = now.ToSpace(x, y);
    return Fusion::SmallScreen::IsNear(handles, now.rect, at_x, at_y, small_screen_scale,
                                       !Settings::values.swap_screen.GetValue(), shows_handles);
}

void EmuWindow::ShowSmallScreenHandles(bool shows) {
    if (shows_handles != shows) {
        shows_handles = shows;
        UpdateLayoutAgain();
    }
}

Fusion::SmallScreen::Grip EmuWindow::SmallScreenGripAt(s32 x, s32 y) const {
    if (!shows_handles || !CanMoveSmallScreen()) {
        return Fusion::SmallScreen::Grip::None;
    }
    const SmallScreen now = CurrentSmallScreen();
    const auto [at_x, at_y] = now.ToSpace(x, y);
    return Fusion::SmallScreen::HandlesOf(now.space, now.place, now.rect, small_screen_scale)
        .At(at_x, at_y, small_screen_scale);
}

bool EmuWindow::HoldSmallScreen(s32 x, s32 y, bool is_whole) {
    using Fusion::SmallScreen::Grip;
    if (!shows_handles || !CanMoveSmallScreen()) {
        return false;
    }
    const SmallScreen now = CurrentSmallScreen();
    const auto [at_x, at_y] = now.ToSpace(x, y);
    auto grip = SmallScreenGripAt(x, y);
    if (grip == Grip::None && is_whole && at_x >= static_cast<s32>(now.rect.left) &&
        at_x < static_cast<s32>(now.rect.right) && at_y >= static_cast<s32>(now.rect.top) &&
        at_y < static_cast<s32>(now.rect.bottom)) {
        grip = Grip::Move;
    }
    if (grip == Grip::None) {
        return false;
    }
    drag.emplace(now.space, now.place, now.rect, grip, at_x, at_y, small_screen_scale);
    return true;
}

void EmuWindow::DragSmallScreen(s32 x, s32 y) {
    if (!drag) {
        return;
    }
    if (!CanMoveSmallScreen()) { // A key can change the layout meanwhile
        DropSmallScreen();
        return;
    }
    const auto [at_x, at_y] = CurrentSmallScreen().ToSpace(x, y);
    const auto place = drag->To(at_x, at_y);
    if (drag->HasMoved()) {
        held_place = place;
        UpdateLayoutAgain();
    }
}

std::optional<Fusion::SmallScreen::Place> EmuWindow::ReleaseSmallScreen() {
    std::optional<Fusion::SmallScreen::Place> place;
    if (drag && drag->HasMoved()) {
        place = drag->End();
    }
    drag.reset();
    held_place.reset();
    return place;
}

void EmuWindow::DropSmallScreen() {
    if (drag) {
        drag.reset();
        held_place.reset();
        UpdateLayoutAgain();
    }
}

Fusion::SmallScreen::Place EmuWindow::SmallScreenPlaceFor(
    Fusion::SmallScreen::Place::Kind kind) const {
    using Kind = Fusion::SmallScreen::Place::Kind;
    const SmallScreen now = CurrentSmallScreen();
    Fusion::SmallScreen::Place place;
    if (kind == now.place.kind) {
        place = now.place;
    } else if (kind == Kind::Free) {
        place = Fusion::SmallScreen::PlaceOf(now.space, now.rect);
    } else if (kind != Kind::Usual) {
        place = Fusion::SmallScreen::Beside(now.space, kind);
    }
    place.opacity = now.place.opacity;
    return place;
}

void EmuWindow::UpdateMinimumWindowSize(std::pair<unsigned, unsigned> min_size) {
    WindowConfig new_config = config;
    new_config.min_client_area_size = min_size;
    SetConfig(new_config);
    ProcessConfigurationChanges();
}

} // namespace Frontend
