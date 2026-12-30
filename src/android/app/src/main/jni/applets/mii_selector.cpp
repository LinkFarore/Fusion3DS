// Copyright 2020-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#include <memory>
#include <mutex>
#include "fusion/mii/choices.h"
#include "fusion/mii/parts.h"
#include "fusion/mii/picture.h"
#include "jni/android_common/android_common.h"
#include "jni/applets/mii_selector.h"
#include "jni/id_cache.h"

static jclass s_mii_selector_class;
static jclass s_mii_selector_config_class;
static jclass s_mii_selector_data_class;
static jmethodID s_mii_selector_execute;

namespace MiiSelector {

namespace {

/// What MiiFaces.kt draws while the game waits
struct Shown {
    Fusion::Miis::Choices choices;
    std::shared_ptr<const Fusion::Miis::Parts> parts;
};
std::mutex shown_mutex;
std::shared_ptr<const Shown> shown;

} // namespace

AndroidMiiSelector::~AndroidMiiSelector() = default;

void AndroidMiiSelector::Setup(const Frontend::MiiSelectorConfig& config) {
    JNIEnv* env = IDCache::GetEnvForThread();
    const auto now = std::make_shared<const Shown>(
        Shown{Fusion::Miis::ChoicesFor(config), Fusion::Miis::PartsInUse()});
    const auto& miis = now->choices.list;
    {
        std::scoped_lock lock{shown_mutex};
        shown = now;
    }

    // Create the Java MiiSelectorConfig object
    jobject java_config = env->AllocObject(s_mii_selector_config_class);
    env->SetBooleanField(java_config,
                         env->GetFieldID(s_mii_selector_config_class, "enableCancelButton", "Z"),
                         static_cast<jboolean>(config.enable_cancel_button));
    env->SetObjectField(java_config,
                        env->GetFieldID(s_mii_selector_config_class, "title", "Ljava/lang/String;"),
                        ToJString(env, config.title));
    env->SetLongField(
        java_config, env->GetFieldID(s_mii_selector_config_class, "initiallySelectedMiiIndex", "J"),
        static_cast<jlong>(now->choices.first));

    // List mii names
    // The name of the 'Standard Mii' is empty here as we need Java side to translate it
    const jclass string_class = reinterpret_cast<jclass>(env->FindClass("java/lang/String"));
    const jobjectArray array =
        env->NewObjectArray(static_cast<jsize>(miis.size()), string_class, nullptr);
    for (std::size_t i = 0; i < miis.size(); ++i) {
        env->SetObjectArrayElement(array, static_cast<jsize>(i), ToJString(env, miis[i].name));
    }
    env->SetObjectField(
        java_config,
        env->GetFieldID(s_mii_selector_config_class, "miiNames", "[Ljava/lang/String;"), array);
    const jbooleanArray allowed = env->NewBooleanArray(static_cast<jsize>(miis.size()));
    for (std::size_t i = 0; i < miis.size(); ++i) {
        const jboolean is_allowed = miis[i].is_allowed;
        env->SetBooleanArrayRegion(allowed, static_cast<jsize>(i), 1, &is_allowed);
    }
    env->SetObjectField(java_config,
                        env->GetFieldID(s_mii_selector_config_class, "miiAllowed", "[Z"), allowed);

    // Invoke backend execute method
    jobject data =
        env->CallStaticObjectMethod(s_mii_selector_class, s_mii_selector_execute, java_config);

    const u32 return_code = static_cast<u32>(
        env->GetLongField(data, env->GetFieldID(s_mii_selector_data_class, "returnCode", "J")));
    if (return_code == 1) {
        Finalize(return_code, Mii::MiiData{});
        return;
    }

    const int index = static_cast<int>(
        env->GetIntField(data, env->GetFieldID(s_mii_selector_data_class, "index", "I")));
    ASSERT_MSG(index >= 0 && static_cast<std::size_t>(index) < miis.size(),
               "Index returned is out of bound");
    Finalize(return_code, miis[static_cast<std::size_t>(index)].mii);
}

void InitJNI(JNIEnv* env) {
    s_mii_selector_class = reinterpret_cast<jclass>(
        env->NewGlobalRef(env->FindClass("org/citra/citra_emu/applets/MiiSelector")));
    s_mii_selector_config_class = reinterpret_cast<jclass>(env->NewGlobalRef(
        env->FindClass("org/citra/citra_emu/applets/MiiSelector$MiiSelectorConfig")));
    s_mii_selector_data_class = reinterpret_cast<jclass>(env->NewGlobalRef(
        env->FindClass("org/citra/citra_emu/applets/MiiSelector$MiiSelectorData")));

    s_mii_selector_execute =
        env->GetStaticMethodID(s_mii_selector_class, "execute",
                               "(Lorg/citra/citra_emu/applets/MiiSelector$MiiSelectorConfig;)Lorg/"
                               "citra/citra_emu/applets/MiiSelector$MiiSelectorData;");
}

void CleanupJNI(JNIEnv* env) {
    env->DeleteGlobalRef(s_mii_selector_class);
    env->DeleteGlobalRef(s_mii_selector_config_class);
    env->DeleteGlobalRef(s_mii_selector_data_class);
}

} // namespace MiiSelector

extern "C" JNIEXPORT jintArray JNICALL Java_org_citra_citra_1emu_fusion_MiiFaces_draw(JNIEnv* env,
                                                                                      jclass,
                                                                                      jint index,
                                                                                      jint size) {
    std::shared_ptr<const MiiSelector::Shown> now;
    {
        std::scoped_lock lock{MiiSelector::shown_mutex};
        now = MiiSelector::shown;
    }
    if (!now || !now->parts || size <= 0 || index < 0 ||
        static_cast<std::size_t>(index) >= now->choices.list.size()) {
        return nullptr;
    }
    const auto drawn =
        Fusion::Miis::DrawMii(*now->parts, now->choices.list[static_cast<std::size_t>(index)].mii,
                              {.width = static_cast<u32>(size), .height = static_cast<u32>(size)});
    if (drawn.width != static_cast<u32>(size)) {
        return nullptr;
    }
    std::vector<jint> pixels(drawn.pixels.size() / 4);
    for (std::size_t i = 0; i < pixels.size(); ++i) {
        const u8* const from = &drawn.pixels[i * 4];
        pixels[i] =
            static_cast<jint>(static_cast<u32>(from[3]) << 24 | static_cast<u32>(from[0]) << 16 |
                              static_cast<u32>(from[1]) << 8 | from[2]);
    }
    const jintArray result = env->NewIntArray(static_cast<jsize>(pixels.size()));
    if (result) {
        env->SetIntArrayRegion(result, 0, static_cast<jsize>(pixels.size()), pixels.data());
    }
    return result;
}

extern "C" JNIEXPORT jint JNICALL
Java_org_citra_citra_1emu_fusion_MiiFaces_source([[maybe_unused]] JNIEnv* env, jclass) {
    using Fusion::Miis::Source;
    switch (Fusion::Miis::SourceInUse()) {
    case Source::PlayersFile:
        return 1;
    case Source::Console:
        return 2;
    default:
        return 0;
    }
}

extern "C" JNIEXPORT jint JNICALL Java_org_citra_citra_1emu_fusion_MiiFaces_bring(JNIEnv* env,
                                                                                  jclass,
                                                                                  jstring file) {
    using Fusion::Miis::Import;
    switch (Fusion::Miis::ImportParts(GetJString(env, file))) {
    case Import::Done:
        return 0;
    case Import::NotSaved:
        return 2;
    default:
        return 1;
    }
}

extern "C" JNIEXPORT jboolean JNICALL
Java_org_citra_citra_1emu_fusion_MiiFaces_setAside([[maybe_unused]] JNIEnv* env, jclass) {
    return Fusion::Miis::SetPlayersPartsAside();
}
