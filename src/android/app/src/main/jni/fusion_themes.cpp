// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <array>
#include <cmath>
#include <initializer_list>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>
#include <jni.h>
#include "common/file_util.h"
#include "common/logging/log.h"
#include "fusion/launcher/audio.h"
#include "fusion/launcher/synth.h"
#include "fusion/launcher/theme_file.h"
#include "fusion/launcher/wave_file.h"
#include "jni/android_common/android_common.h"

// The home screen's sounds, and the themes that a player brings from a 3DS. The colors follow
// MakeTheme() in src/fusion/launcher/theme.cpp, which needs Qt.

namespace {

using namespace Fusion::Launcher;

/// Before a path that is not in the user folder, see AndroidUtils::TranslateFilePath.
constexpr char NATIVE_PATH = '!';

/// Made at the first use, and never destroyed: its threads must not end while the app exits.
AudioPlayer& Player() {
    static AudioPlayer* const player = new AudioPlayer;
    return *player;
}

SoundStyle ParseStyle(const std::string& name) {
    static const std::array<std::pair<const char*, SoundStyle>, 6> names{{
        {"aero", SoundStyle::Aero},
        {"vaporwave", SoundStyle::Vaporwave},
        {"wood", SoundStyle::Wood},
        {"stone", SoundStyle::Stone},
        {"cybercore", SoundStyle::Cybercore},
        {"metalheart", SoundStyle::Metalheart},
    }};
    const auto it = std::ranges::find(names, name, [](const auto& pair) { return pair.first; });
    return it == names.end() ? SoundStyle::Soft : it->second;
}

std::vector<u8> ReadFile(const std::string& path) {
    FileUtil::IOFile file(NATIVE_PATH + path, "rb");
    if (!file.IsOpen()) {
        return {};
    }
    std::vector<u8> data(static_cast<std::size_t>(file.GetSize()));
    if (file.ReadBytes(data.data(), data.size()) != data.size()) {
        return {};
    }
    return data;
}

bool WriteFile(const std::string& path, std::span<const u8> data) {
    FileUtil::IOFile file(NATIVE_PATH + path, "wb");
    return file.IsOpen() && file.WriteBytes(data.data(), data.size()) == data.size();
}

SoundBank ConsoleSounds(const std::string& folder) {
    const auto console = ParseThemeBody(ReadFile(folder + "/body_LZ.bin"));
    if (!console) {
        return MakeSounds(SoundStyle::Soft);
    }
    SoundBank bank = console->sounds;
    if (console->uses_music) {
        if (auto sound = DecodeWave(ReadFile(folder + "/bgm.bcstm"))) {
            bank.music = std::make_shared<const Sound>(std::move(*sound));
        }
    }
    // The console plays its own sounds where a theme has none, and so does Fusion3DS
    constexpr std::array NEEDED{Effect::Cursor, Effect::Launch, Effect::Open, Effect::Back};
    const SoundBank own = MakeSounds(SoundStyle::Soft);
    for (const Effect effect : NEEDED) {
        const auto i = static_cast<std::size_t>(effect);
        if (!bank.effects[i]) {
            bank.effects[i] = own.effects[i];
            bank.effect_volumes[i] = own.effect_volumes[i];
        }
    }
    if (!bank.music) {
        bank.music = own.music;
        bank.music_volume = own.music_volume;
    }
    return bank;
}

constexpr Color WHITE{255, 255, 255}, BLACK{0, 0, 0};

Color Mix(Color a, Color b, double t) {
    const auto mix = [t](u8 x, u8 y) { return static_cast<u8>(std::lround(x + (y - x) * t)); };
    return {mix(a.r, b.r), mix(a.g, b.g), mix(a.b, b.b), 255};
}

Color WithAlpha(Color color, u8 alpha) {
    color.a = alpha;
    return color;
}

double Luminance(Color color) {
    const auto linear = [](u8 value) {
        const double c = value / 255.0;
        return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * linear(color.r) + 0.7152 * linear(color.g) + 0.0722 * linear(color.b);
}

double Contrast(Color a, Color b) {
    const double x = Luminance(a), y = Luminance(b);
    return (std::max(x, y) + 0.05) / (std::min(x, y) + 0.05);
}

/// The color, moved towards white or black until it can be read on the background.
Color Readable(Color color, Color background, double contrast = 4.5) {
    const Color goal =
        Contrast(WHITE, background) > Contrast(BLACK, background) ? WHITE : BLACK;
    const Color start = color;
    for (int step = 1; step <= 10 && Contrast(color, background) < contrast; ++step) {
        color = Mix(start, goal, step / 10.0);
    }
    return color;
}

Color Average(const Picture& picture) {
    std::array<u64, 3> sum{};
    for (std::size_t i = 0; i + 2 < picture.rgb.size(); i += 3) {
        for (std::size_t c = 0; c < 3; ++c) {
            sum[c] += picture.rgb[i + c];
        }
    }
    const u64 count = std::max<u64>(1, picture.rgb.size() / 3);
    return {static_cast<u8>(sum[0] / count), static_cast<u8>(sum[1] / count),
            static_cast<u8>(sum[2] / count)};
}

/// Width, height and the pixels as Android has them.
jintArray ToJava(JNIEnv* env, const Picture& picture, u32 width) {
    std::vector<jint> data{static_cast<jint>(width), static_cast<jint>(picture.height)};
    data.reserve(2 + static_cast<std::size_t>(width) * picture.height);
    for (u32 y = 0; y < picture.height; ++y) {
        for (u32 x = 0; x < width; ++x) {
            const u8* from = &picture.rgb[(static_cast<std::size_t>(y) * picture.width + x) * 3];
            data.push_back(static_cast<jint>(0xFF000000u | static_cast<u32>(from[0]) << 16 |
                                             static_cast<u32>(from[1]) << 8 | from[2]));
        }
    }
    const jintArray result = env->NewIntArray(static_cast<jsize>(data.size()));
    if (result) {
        env->SetIntArrayRegion(result, 0, static_cast<jsize>(data.size()), data.data());
    }
    return result;
}

jintArray ToJava(JNIEnv* env, std::initializer_list<Color> colors) {
    std::vector<jint> data;
    for (const Color& color : colors) {
        data.push_back(static_cast<jint>(static_cast<u32>(color.a) << 24 |
                                         static_cast<u32>(color.r) << 16 |
                                         static_cast<u32>(color.g) << 8 | color.b));
    }
    const jintArray result = env->NewIntArray(static_cast<jsize>(data.size()));
    if (result) {
        env->SetIntArrayRegion(result, 0, static_cast<jsize>(data.size()), data.data());
    }
    return result;
}

/// The colors in the order that UserTheme.kt reads them, then the pictures behind the games and
/// of the right half of a tile. The pictures may be missing.
jobjectArray ToJava(JNIEnv* env, const ConsoleTheme& console) {
    using Theme = ConsoleTheme;
    // What the console shows where a theme leaves something out: light grey, white and teal
    const Theme::Cursor cursor = console.cursor.value_or(
        Theme::Cursor{{0, 120, 128}, {0, 176, 184}, {120, 232, 232}, {150, 240, 240}});
    const Theme::Shaded file = console.file.value_or(
        Theme::Shaded{{176, 180, 184}, {232, 234, 236}, {255, 255, 255}, {150, 154, 158}});
    const Theme::Shaded inner = console.bottom_inner.value_or(
        Theme::Shaded{{196, 200, 206}, {222, 225, 229}, {248, 249, 250}, {170, 174, 180}});
    const Theme::Outer outer = console.bottom_outer.value_or(
        Theme::Outer{{186, 190, 198}, {214, 217, 222}, {240, 242, 244}});
    const Theme::BottomCorner corner =
        console.bottom_corner.value_or(Theme::BottomCorner{{200, 203, 208},
                                                           {240, 241, 243},
                                                           {255, 255, 255},
                                                           {150, 154, 160},
                                                           {70, 76, 84},
                                                           {110, 116, 124},
                                                           {70, 76, 84}});
    Theme::Button open_default, close_default;
    open_default.dark = {0, 104, 112};
    open_default.main = {0, 160, 168};
    open_default.light = {96, 216, 220};
    open_default.text = {255, 255, 255};
    close_default.dark = {190, 194, 200};
    close_default.main = {228, 230, 233};
    close_default.light = {252, 252, 253};
    close_default.text = {60, 66, 74};
    const Theme::Button open = console.open_button.value_or(open_default);
    const Theme::Button close = console.close_button.value_or(close_default);

    // The picture of the top screen, because it is larger
    const bool use_top = console.top_draw == Theme::Draw::Picture && !console.top.Empty();
    const bool use_bottom =
        !use_top && console.bottom_draw == Theme::Draw::Picture && !console.bottom.Empty();
    const Picture& picture = use_top ? console.top : console.bottom;
    Color above = outer.light, below = outer.main;
    if (!use_top && !use_bottom && console.top_color) {
        above = Mix(console.top_color->color, WHITE, 0.25);
        below = Mix(console.top_color->color, BLACK, 0.12);
    }
    const Color behind = use_top || use_bottom ? Average(picture) : Mix(above, below, 0.5);

    const Color bar = corner.main;
    // Names lie on the panel, which has to calm down a picture with bright and dark places
    constexpr u8 PANEL_ALPHA = 140;
    const Color text = Readable(WHITE, Mix(behind, inner.main, PANEL_ALPHA / 255.0), 4.5);
    const auto button = [](const Theme::Button& from) {
        const Color top = Mix(from.main, from.light, 0.35), bottom = Mix(from.main, from.dark, 0.3);
        return std::array{top, bottom, Readable(from.text, Mix(top, bottom, 0.5))};
    };
    const auto launch = button(open), back = button(close);
    const bool own_title = console.title && console.title_text != Theme::TitleText::Hidden;
    const Color card = own_title ? console.title->main : inner.main;
    const Color card_seen = Mix(behind, card, 0.9);
    const Color card_text = Readable(own_title ? console.title->text : BLACK, card_seen, 7.0);
    const Color accent = Contrast(cursor.main, card_seen) > 1.6 ? cursor.main : card_text;

    const jclass type = env->FindClass("[I");
    const jobjectArray result = env->NewObjectArray(3, type, nullptr);
    const auto put = [env, result](jsize place, jintArray value) {
        env->SetObjectArrayElement(result, place, value);
        env->DeleteLocalRef(value);
    };
    put(0, ToJava(env, {WithAlpha(inner.main, PANEL_ALPHA),
                        WithAlpha(inner.light, 130),
                        WithAlpha(Mix(inner.dark, BLACK, 0.2), 60),
                        WithAlpha(bar, 235),
                        Readable(corner.icon_main, Mix(behind, bar, 235 / 255.0)),
                        text,
                        WithAlpha(Luminance(text) > 0.5 ? BLACK : WHITE, 130),
                        cursor.main,
                        cursor.light,
                        launch[0],
                        launch[1],
                        launch[2],
                        WithAlpha(open.light, 200),
                        back[0],
                        back[1],
                        back[2],
                        WithAlpha(card, 230),
                        card_text,
                        Readable(Mix(card_text, card, 0.35), card_seen),
                        accent,
                        above,
                        below,
                        file.dark,
                        file.main,
                        file.light}));
    if (use_top || use_bottom) {
        // Of three pictures side by side, the first one
        const bool three = use_bottom && picture.width >= picture.height * 3 &&
                           (console.bottom_frame == Theme::BottomFrame::Flip ||
                            console.bottom_frame == Theme::BottomFrame::Bounce);
        put(1, ToJava(env, picture, three ? picture.width / 3 : picture.width));
    }
    if (!console.file_large.Empty()) {
        put(2, ToJava(env, console.file_large, console.file_large.width));
    }
    return result;
}

} // Anonymous namespace

extern "C" {

JNIEXPORT jlong JNICALL Java_org_citra_citra_1emu_fusion_HomeSound_makeStyle(JNIEnv* env, jobject,
                                                                             jstring style,
                                                                             jint key) {
    return reinterpret_cast<jlong>(
        new SoundBank(MakeSounds(ParseStyle(GetJString(env, style)), std::clamp(key, -6, 6))));
}

JNIEXPORT jlong JNICALL Java_org_citra_citra_1emu_fusion_HomeSound_makeConsole(JNIEnv* env, jobject,
                                                                               jstring folder) {
    return reinterpret_cast<jlong>(new SoundBank(ConsoleSounds(GetJString(env, folder))));
}

/// Takes what one of the two functions above has made.
JNIEXPORT void JNICALL Java_org_citra_citra_1emu_fusion_HomeSound_use(JNIEnv*, jobject,
                                                                      jlong sounds) {
    const std::unique_ptr<SoundBank> bank(reinterpret_cast<SoundBank*>(sounds));
    Player().SetSounds(std::move(*bank));
}

JNIEXPORT void JNICALL Java_org_citra_citra_1emu_fusion_HomeSound_playEffect(JNIEnv*, jobject,
                                                                             jint effect) {
    if (effect >= 0 && effect < static_cast<jint>(NUM_EFFECTS)) {
        Player().Play(static_cast<Effect>(effect));
    }
}

JNIEXPORT void JNICALL Java_org_citra_citra_1emu_fusion_HomeSound_setVolumes(JNIEnv*, jobject,
                                                                             jfloat music,
                                                                             jfloat effects) {
    Player().SetVolumes(music, effects);
}

JNIEXPORT void JNICALL Java_org_citra_citra_1emu_fusion_HomeSound_startPlayer(JNIEnv*, jobject) {
    Player().Start();
}

JNIEXPORT void JNICALL Java_org_citra_citra_1emu_fusion_HomeSound_stopPlayer(JNIEnv*, jobject) {
    Player().Stop();
}

/// Null if there is no theme in the folder that can be read.
JNIEXPORT jobjectArray JNICALL Java_org_citra_citra_1emu_fusion_UserThemes_read(JNIEnv* env,
                                                                                jobject,
                                                                                jstring folder) {
    const auto console = ParseThemeBody(ReadFile(GetJString(env, folder) + "/body_LZ.bin"));
    return console ? ToJava(env, *console) : nullptr;
}

/// Unpacks the themes of a file into new folders named 0, 1, ... in an empty one. Returns their
/// names and authors one after the other, or null if the themes are encrypted.
JNIEXPORT jobjectArray JNICALL Java_org_citra_citra_1emu_fusion_UserThemes_unpack(
    JNIEnv* env, jobject, jstring path, jstring to) {
    const std::string folder = GetJString(env, to);
    const ThemeFileResult file = OpenThemeFile(NATIVE_PATH + GetJString(env, path));
    if (file.error == ThemeFileError::Encrypted) {
        return nullptr;
    }
    std::vector<std::string> names;
    for (const ThemePackage& package : file.themes) {
        if (!ParseThemeBody(package.body)) {
            continue;
        }
        const std::string place = folder + '/' + std::to_string(names.size() / 2);
        if (!FileUtil::CreateDir(NATIVE_PATH + place) ||
            !WriteFile(place + "/body_LZ.bin", package.body) ||
            (!package.music.empty() && !WriteFile(place + "/bgm.bcstm", package.music))) {
            LOG_ERROR(Frontend, "Could not write a theme to {}", place);
            break;
        }
        names.push_back(package.name);
        names.push_back(package.author);
    }
    const jobjectArray result = env->NewObjectArray(static_cast<jsize>(names.size()),
                                                    env->FindClass("java/lang/String"), nullptr);
    for (std::size_t i = 0; i < names.size(); ++i) {
        const jstring name = ToJString(env, names[i]);
        env->SetObjectArrayElement(result, static_cast<jsize>(i), name);
        env->DeleteLocalRef(name);
    }
    return result;
}

} // extern "C"
