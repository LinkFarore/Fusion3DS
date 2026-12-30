// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <string>
#include <vector>
#include <jni.h>
#include "common/scm_rev.h"
#include "fusion/profile/game_profile.h"
#include "jni/android_common/android_common.h"

// For GameProfile.kt, which has the settings. They come and go as in the files of the settings: a
// key, and after it its value.

namespace {

using namespace Fusion::Profile;

std::vector<std::string> Strings(JNIEnv* env, jobjectArray j_strings) {
    std::vector<std::string> strings;
    const jsize count = env->GetArrayLength(j_strings);
    for (jsize i = 0; i < count; ++i) {
        const auto j_string = static_cast<jstring>(env->GetObjectArrayElement(j_strings, i));
        strings.push_back(GetJString(env, j_string));
        env->DeleteLocalRef(j_string);
    }
    return strings;
}

std::vector<Value> ValuesFrom(const std::vector<std::string>& stored) {
    std::vector<Value> values;
    for (std::size_t i = 0; i + 1 < stored.size(); i += 2) {
        const Field* const field = FindField(stored[i]);
        std::string text = field ? field->from_stored(stored[i + 1]) : std::string{};
        if (!text.empty()) {
            values.push_back({field, std::move(text)});
        }
    }
    return values;
}

} // Anonymous namespace

extern "C" {

JNIEXPORT jobjectArray JNICALL Java_org_citra_citra_1emu_fusion_GameProfile_keys(JNIEnv* env,
                                                                                 jobject) {
    std::vector<std::string> keys;
    for (const Field& field : Fields()) {
        keys.emplace_back(field.key);
    }
    return ToJStringArray(env, keys);
}

/// The name for a file and the text of the profile
JNIEXPORT jobjectArray JNICALL
Java_org_citra_citra_1emu_fusion_GameProfile_make(JNIEnv* env, jobject, jlong game, jstring title,
                                                  jstring name, jstring note, jobjectArray stored) {
    const Profile profile{
        .game = static_cast<u64>(game),
        .title = GetJString(env, title),
        .name = GetJString(env, name),
        .note = GetJString(env, note),
        .made_with = Common::g_build_fullname,
        .values = ValuesFrom(Strings(env, stored)),
    };
    return ToJStringArray(env, {FileNameFor(profile), ToText(profile)});
}

/// The number of the problem, that of the fit, how many settings were left out, and the title,
/// name, note and version. After them come four texts for each setting that differs from `now`: its
/// key, its value, that of now, and the number of its group.
JNIEXPORT jobjectArray JNICALL Java_org_citra_citra_1emu_fusion_GameProfile_read(
    JNIEnv* env, jobject, jbyteArray j_text, jlong game, jstring title, jobjectArray now) {
    std::string text(static_cast<std::size_t>(env->GetArrayLength(j_text)), '\0');
    env->GetByteArrayRegion(j_text, 0, static_cast<jsize>(text.size()),
                            reinterpret_cast<jbyte*>(text.data()));
    const Found found = Parse(text);
    const Profile& profile = found.profile;
    const Fit fit = FitOf(profile, static_cast<u64>(game), GetJString(env, title));
    std::vector<std::string> result{
        std::to_string(static_cast<int>(found.problem)),
        std::to_string(static_cast<int>(fit)),
        std::to_string(found.skipped),
        profile.title,
        profile.name,
        profile.note,
        profile.made_with,
    };
    const std::vector<Value> current = ValuesFrom(Strings(env, now));
    for (const Value& value : profile.values) {
        const auto old = std::ranges::find(current, value.field, &Value::field);
        if (old != current.end() && *old == value) {
            continue;
        }
        result.emplace_back(value.field->key);
        result.push_back(value.field->to_stored(value.text));
        result.push_back(old == current.end() ? "" : value.field->to_stored(old->text));
        result.push_back(std::to_string(static_cast<int>(value.field->group)));
    }
    return ToJStringArray(env, result);
}

JNIEXPORT jboolean JNICALL Java_org_citra_citra_1emu_fusion_GameProfile_keepOld(JNIEnv* env,
                                                                                jobject,
                                                                                jstring name) {
    return KeepOldSettings(GetJString(env, name));
}

JNIEXPORT jboolean JNICALL Java_org_citra_citra_1emu_fusion_GameProfile_hasOld(JNIEnv* env, jobject,
                                                                               jstring name) {
    return HasOldSettings(GetJString(env, name));
}

JNIEXPORT jboolean JNICALL Java_org_citra_citra_1emu_fusion_GameProfile_bringBackOld(JNIEnv* env,
                                                                                     jobject,
                                                                                     jstring name) {
    return BringBackOldSettings(GetJString(env, name));
}

} // extern "C"
