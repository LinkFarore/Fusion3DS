// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <atomic>
#include <charconv>
#include <cmath>
#include <functional>
#include <mutex>
#include <optional>
#include <utility>
#include "common/settings.h"
#include "core/frontend/framebuffer_layout.h"
#include "fusion/gfx/screen_look.h"

namespace Fusion::Look {

namespace {

constexpr bool TablesFit() {
    for (std::size_t i = 0; i < Sliders.size(); ++i) {
        const SliderInfo& info = Sliders[i];
        if (info.slider != static_cast<Slider>(i) || info.start < info.min ||
            info.start > info.max) {
            return false;
        }
        for (const ReadyLook& ready : ReadyLooks) {
            if (ready.look.values[i] < info.min || ready.look.values[i] > info.max) {
                return false;
            }
        }
    }
    return ReadyLooks[0].look == ScreenLook{};
}
static_assert(TablesFit(), "The tables do not go with their enums or limits");

/// Letters, digits and what a value can have in it. Everything else separates words, so that a look
/// can also be pasted with quotes or in several lines.
constexpr bool IsPartOfWord(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '=' ||
           c == '-' || c == '.' || c == '_';
}

std::string Lower(std::string_view text) {
    std::string lower{text};
    for (char& c : lower) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return lower;
}

/// "pattern = lcd" is one word, too.
std::string WithoutSpacesAtEquals(std::string_view text) {
    std::string tidy;
    tidy.reserve(text.size());
    for (const char c : text) {
        const bool is_space = c == ' ' || c == '\t';
        if (is_space && !tidy.empty() && tidy.back() == '=') {
            continue;
        }
        if (c == '=') {
            tidy.erase(tidy.find_last_not_of(" \t") + 1);
        }
        tidy += c;
    }
    return tidy;
}

template <std::size_t N>
std::optional<std::size_t> Find(const std::array<Choice, N>& choices, std::string_view name) {
    for (std::size_t i = 0; i < N; ++i) {
        if (name == choices[i].name) {
            return i;
        }
    }
    return std::nullopt;
}

/// Returns whether the word means something.
bool ReadWord(ScreenLook& look, std::string_view word) {
    const std::size_t equals = word.find('=');
    if (equals == std::string_view::npos) {
        return word == "off";
    }
    const std::string_view name = word.substr(0, equals);
    const std::string_view value = word.substr(equals + 1);
    if (name == "pattern") {
        const auto index = Find(Patterns, value);
        if (index) {
            look.pattern = static_cast<Pattern>(*index);
        }
        return index.has_value();
    }
    if (name == "colors") {
        const auto index = Find(ColorKinds, value);
        if (index) {
            look.colors = static_cast<Colors>(*index);
        }
        return index.has_value();
    }
    for (const SliderInfo& info : Sliders) {
        if (name != info.name) {
            continue;
        }
        int number = 0;
        const char* const end = value.data() + value.size();
        const auto [stop, error] = std::from_chars(value.data(), end, number);
        if (error != std::errc{} || stop != end) {
            return false;
        }
        look[info.slider] = static_cast<s16>(std::clamp(number, info.min, info.max));
        return true;
    }
    return false;
}

/// Returns the look and whether any word means something.
std::pair<ScreenLook, bool> Read(std::string_view text) {
    ScreenLook look;
    bool has_look = false;
    const std::string lower = WithoutSpacesAtEquals(Lower(text));
    const std::string_view rest = lower;
    for (std::size_t i = 0; i < rest.size();) {
        if (!IsPartOfWord(rest[i])) {
            ++i;
            continue;
        }
        const std::size_t start = i;
        while (i < rest.size() && IsPartOfWord(rest[i])) {
            ++i;
        }
        has_look |= ReadWord(look, rest.substr(start, i - start));
    }
    return {look, has_look};
}

/// The look without what makes no difference to the picture.
ScreenLook Bare(ScreenLook look) {
    if (look.colors != Colors::Original && look[Slider::ColorStrength] == 0) {
        look.colors = Colors::Original;
    }
    for (const SliderInfo& info : Sliders) {
        if (!Applies(look, info.slider)) {
            look[info.slider] = static_cast<s16>(info.start);
        }
    }
    return look;
}

// ---- Colors ----

/// The colors of a console's screen: how much light a channel gives for a value, as the exponents
/// for the values 0, 0.1 ... 1, and what each channel adds to the light of a monitor's channels.
struct Profile {
    std::array<std::array<f32, 11>, 3> gammas; ///< Red, green, blue
    std::array<std::array<f32, 3>, 3> mixing;  ///< A column for red, green, blue
};

/// The exponents of a curve: the light that a channel gives for a value v from 0 to 1 is v to the
/// power of a + b * v + c * v * v.
constexpr std::array<f32, 11> Exponents(f32 a, f32 b, f32 c) {
    std::array<f32, 11> exponents{};
    for (std::size_t i = 0; i < exponents.size(); ++i) {
        const f32 v = static_cast<f32>(i) / 10.0f;
        exponents[i] = a + b * v + c * v * v;
    }
    return exponents;
}

// tools/look-colors/from_readings.py works these numbers out and says how. It needs the light that
// a colorimeter reads from a console's screen for eleven grays and the full colors. Both readings
// are by pica200, from December 21, 2024: the upper screen of one 3DS and that of one New 3DS XL
// with an IPS screen, each set to 80 cd/m2. The Handheld Color Space Project has them
// (https://github.com/Brankale/Handheld-Color-Space-Project) and marks its data for these two
// consoles as incomplete or possibly unreliable. So this is close to a real console, not exact.
// The matrices are for a monitor with sRGB's primaries and its white: gray stays gray in them.
constexpr Profile Measured3ds = {
    {{
        Exponents(1.7315f, 0.1817f, 0.0244f),
        Exponents(1.6359f, 0.1758f, -0.1843f),
        Exponents(1.5356f, -0.2100f, -1.3256f),
    }},
    {{
        {0.9569f, 0.0571f, 0.0070f},
        {0.0730f, 0.8905f, -0.0527f},
        {-0.0299f, 0.0525f, 1.0456f},
    }},
};

constexpr Profile MeasuredNew3dsXl = {
    {{
        Exponents(2.1992f, -0.8508f, 1.9530f),
        Exponents(2.1133f, -0.9458f, 1.3083f),
        Exponents(1.8987f, -1.2443f, 0.7461f),
    }},
    {{
        {0.9040f, 0.0458f, 0.0010f},
        {0.1485f, 0.8786f, -0.0454f},
        {-0.0526f, 0.0757f, 1.0444f},
    }},
};

/// The measured blue is much brighter in the middle than red and green, which turns grays blue.
/// This keeps them neutral with one curve for all three: the light that the console gives for each
/// gray, where each channel counts by what it adds to the light. It comes to exponents of 1.53
/// to 1.66. The matrix is the measured one, with rows that add up to exactly one, so that white
/// stays white.
Profile MakeNeutral(const Profile& measured) {
    constexpr std::array<f64, 3> Brightness{0.2126, 0.7152, 0.0722};

    Profile neutral = measured;
    for (std::size_t row = 0; row < 3; ++row) {
        const f32 sum = measured.mixing[0][row] + measured.mixing[1][row] + measured.mixing[2][row];
        for (std::size_t channel = 0; channel < 3; ++channel) {
            neutral.mixing[channel][row] /= sum;
        }
    }

    std::array<f64, 3> adds{};
    for (std::size_t channel = 0; channel < 3; ++channel) {
        for (std::size_t row = 0; row < 3; ++row) {
            adds[channel] += Brightness[row] * neutral.mixing[channel][row];
        }
    }

    std::array<f32, 11> common{};
    for (std::size_t i = 1; i < 10; ++i) {
        const f64 value = static_cast<f64>(i) / 10.0;
        f64 light = 0.0;
        for (std::size_t channel = 0; channel < 3; ++channel) {
            light += adds[channel] * std::pow(value, measured.gammas[channel][i]);
        }
        common[i] = static_cast<f32>(std::log(light) / std::log(value));
    }
    // Nothing can be worked out at black, and close to white the exponents simply mix.
    common[0] = common[1];
    f64 last = 0.0;
    for (std::size_t channel = 0; channel < 3; ++channel) {
        last += adds[channel] * measured.gammas[channel][10];
    }
    common[10] = static_cast<f32>(last);
    neutral.gammas.fill(common);
    return neutral;
}

const Profile& ProfileOf(Colors colors) {
    static const Profile Neutral = MakeNeutral(Measured3ds);
    switch (colors) {
    case Colors::Measured:
        return Measured3ds;
    case Colors::New3dsXl:
        return MeasuredNew3dsXl;
    default:
        return Neutral;
    }
}

// ---- Between the threads ----

std::mutex shown_mutex;
ScreenLook shown_look;
std::optional<ScreenLook> tried_look;
std::atomic<bool> driver_failed{false};
std::function<void()> on_show;

/// Has `change` put the looks above in order, then tells the one who asked for it with OnShow
template <typename Change>
void ChangeShown(Change&& change) {
    std::function<void()> callback;
    {
        std::scoped_lock lock{shown_mutex};
        change();
        callback = on_show;
    }
    if (callback) {
        callback();
    }
}

} // Anonymous namespace

ScreenLook Parse(std::string_view text) {
    return Read(text).first;
}

bool HasLook(std::string_view text) {
    return Read(text).second;
}

std::string ToText(const ScreenLook& look) {
    if (look == ScreenLook{}) {
        return "off";
    }
    std::string text = "pattern=";
    text += Patterns[static_cast<std::size_t>(look.pattern)].name;
    text += " colors=";
    text += ColorKinds[static_cast<std::size_t>(look.colors)].name;
    for (const SliderInfo& info : Sliders) {
        if (look[info.slider] != info.start) {
            text += ' ';
            text += info.name;
            text += '=';
            text += std::to_string(look[info.slider]);
        }
    }
    return text;
}

bool Applies(const ScreenLook& look, Slider slider) {
    if (slider == Slider::ColorStrength) {
        return look.colors != Colors::Original;
    }
    const u8 patterns = Sliders[static_cast<std::size_t>(slider)].patterns;
    return patterns == 0 || (patterns & (1 << static_cast<int>(look.pattern))) != 0;
}

bool IsOff(const ScreenLook& look) {
    return Bare(look) == ScreenLook{};
}

const ReadyLook* FindReady(const ScreenLook& look) {
    const ScreenLook bare = Bare(look);
    const auto found = std::find_if(ReadyLooks.begin(), ReadyLooks.end(),
                                    [&bare](const ReadyLook& ready) { return ready.look == bare; });
    return found != ReadyLooks.end() ? &*found : nullptr;
}

void Show(std::string_view text) {
    ChangeShown([look = Parse(text)] { shown_look = look; });
}

void ShowSetting() {
    Show(Settings::values.screen_look.GetValue());
}

void OnShow(std::function<void()> callback) {
    std::scoped_lock lock{shown_mutex};
    on_show = std::move(callback);
}

void Try(const ScreenLook& look) {
    ChangeShown([&look] { tried_look = look; });
}

void EndTrial() {
    ChangeShown([] { tried_look.reset(); });
}

std::optional<ScreenLook> Tried() {
    std::scoped_lock lock{shown_mutex};
    return tried_look;
}

ScreenLook Shown() {
    std::scoped_lock lock{shown_mutex};
    return tried_look.value_or(shown_look);
}

ScreenLook NextLook(const ScreenLook& look, const ScreenLook& kept) {
    const ReadyLook* const ready = FindReady(look);
    if (!ready) {
        return ReadyLooks.front().look;
    }
    if (ready != &ReadyLooks.back()) {
        return (ready + 1)->look;
    }
    return FindReady(kept) ? ReadyLooks.front().look : kept;
}

bool Take(ScreenLook& look) {
    std::unique_lock lock{shown_mutex, std::try_to_lock};
    if (!lock) {
        return false;
    }
    const ScreenLook& now = tried_look ? *tried_look : shown_look;
    if (look == now) {
        return false;
    }
    look = now;
    return true;
}

void SetDriverFailed(bool failed) {
    driver_failed = failed;
}

bool DriverFailed() {
    return driver_failed;
}

Cells CellsOf(bool is_bottom_screen) {
    return {is_bottom_screen ? 320 : Settings::GetTopScreenWidth(), 240};
}

float PixelsNeeded(Pattern pattern) {
    switch (pattern) {
    case Pattern::Lcd:
    case Pattern::Crt:
        return 3.0f;
    case Pattern::Panel:
        return 6.0f;
    default:
        return 0.0f;
    }
}

float PatternLeft(Pattern pattern, float pixels) {
    const float all = PixelsNeeded(pattern);
    if (all == 0.0f) {
        return 1.0f;
    }
    const float none = pattern == Pattern::Panel ? 3.0f : 2.25f;
    const float x = std::clamp((pixels - none) / (all - none), 0.0f, 1.0f);
    return x * x * (3.0f - 2.0f * x);
}

float PixelsPerCell(const Layout::FramebufferLayout& layout) {
    const auto pixels_of = [&layout](const Common::Rectangle<u32>& screen, Cells cells) {
        float along = static_cast<float>(screen.GetWidth());
        float down = static_cast<float>(screen.GetHeight());
        if (layout.render_3d_mode == Settings::StereoRenderOption::SideBySide) {
            along /= 2.0f;
        }
        if (!layout.is_rotated) {
            std::swap(along, down);
        }
        return std::min(along / static_cast<float>(cells.width),
                        down / static_cast<float>(cells.height));
    };
    float most = 0.0f;
    if (layout.top_screen_enabled) {
        most = std::max(most, pixels_of(layout.top_screen, CellsOf(false)));
    }
    if (layout.bottom_screen_enabled) {
        most = std::max(most, pixels_of(layout.bottom_screen, CellsOf(true)));
    }
    return most;
}

bool HasRoom(const ScreenLook& look, float pixels) {
    // With a little less than half, a window of 1080 lines is large enough for one screen.
    return PatternLeft(look.pattern, pixels) > 0.45f;
}

u32 ScaleNeeded() {
    switch (Settings::values.render_3d.GetValue()) {
    case Settings::StereoRenderOption::Anaglyph:
    case Settings::StereoRenderOption::Interlaced:
    case Settings::StereoRenderOption::ReverseInterlaced:
        // No look is drawn there.
        return 1;
    default:
        break;
    }
    std::scoped_lock lock{shown_mutex};
    return std::max(1u,
                    static_cast<u32>(PixelsNeeded(Bare(tried_look.value_or(shown_look)).pattern)));
}

LookBlock MakeLookBlock(const ScreenLook& look, const ShownScreen& screen) {
    const auto part = [&look](Slider slider) { return static_cast<f32>(look[slider]) / 100.0f; };
    const auto over = [](f32 a, f32 b) { return b != 0.0f ? a / b : 0.0f; };
    const f32 cells_along = static_cast<f32>(screen.cells.width);
    const f32 cells_down = static_cast<f32>(screen.cells.height);
    // Not less than a tiny bit, as the shader divides by it.
    const f32 pixels_along = std::max(screen.width / cells_along, 0.01f);
    const f32 pixels_down = std::max(screen.height / cells_down, 0.01f);

    LookBlock block{};
    block.kind = {static_cast<s32>(look.pattern), look.colors != Colors::Original ? 1 : 0, 0, 0};
    block.place = {screen.texcoords.left, screen.texcoords.bottom,
                   over(cells_along, screen.texcoords.right - screen.texcoords.left),
                   over(cells_down, screen.texcoords.top - screen.texcoords.bottom)};
    block.cells = {cells_along, cells_down, pixels_along, pixels_down};
    block.shown = {PatternLeft(look.pattern, pixels_along), PatternLeft(look.pattern, pixels_down),
                   part(Slider::ColorStrength), 0.0f};
    block.pixel = {part(Slider::Strength), part(Slider::Gap), part(Slider::Keep),
                   part(Slider::Detail)};
    block.tube = {part(Slider::Scan), part(Slider::Mask), part(Slider::Curve), part(Slider::Glow)};
    block.tint = {part(Slider::Saturation), part(Slider::Brightness), part(Slider::Contrast),
                  part(Slider::Warmth)};
    const Profile& profile = ProfileOf(look.colors);
    for (std::size_t channel = 0; channel < 3; ++channel) {
        for (std::size_t row = 0; row < 3; ++row) {
            block.mixing[channel * 4 + row] = profile.mixing[channel][row];
        }
        for (std::size_t i = 0; i < 11; ++i) {
            block.gammas[i * 4 + channel] = profile.gammas[channel][i];
        }
    }
    return block;
}

u32 LevelsNeeded(const ScreenLook& look) {
    if (look.pattern == Pattern::None) {
        return 0;
    }
    return look.pattern == Pattern::Crt && look[Slider::Glow] != 0 ? 5 : 1;
}

ShrinkBlock MakeShrinkBlock(const Common::Rectangle<f32>& texcoords, Cells cells) {
    ShrinkBlock block;
    block.origin = {texcoords.bottom, texcoords.left};
    block.along = {0.0f, texcoords.right - texcoords.left};
    block.down = {texcoords.top - texcoords.bottom, 0.0f};
    block.size = {static_cast<f32>(cells.width), static_cast<f32>(cells.height)};
    return block;
}

ShrinkBlock MakeShrinkBlock(Cells cells, u32 level) {
    const Cells size = LevelSize(cells, level);
    ShrinkBlock block;
    block.origin = {0.0f, 0.0f};
    block.along = {1.0f, 0.0f};
    block.down = {0.0f, 1.0f};
    block.size = {static_cast<f32>(size.width), static_cast<f32>(size.height)};
    return block;
}

Cells LevelSize(Cells cells, u32 level) {
    return {std::max(cells.width >> level, 1u), std::max(cells.height >> level, 1u)};
}

} // namespace Fusion::Look
