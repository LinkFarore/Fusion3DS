// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <string>
#include <jni.h>
#include "fusion/gfx/screen_look.h"
#include "jni/android_common/android_common.h"

extern "C" {

/// The look in a text as the settings keep it, or an empty text if there is none in it.
JNIEXPORT jstring JNICALL Java_org_citra_citra_1emu_fusion_ScreenLooks_find(JNIEnv* env, jobject,
                                                                            jstring j_text) {
    const std::string text = GetJString(env, j_text);
    if (!Fusion::Look::HasLook(text)) {
        return ToJString(env, "");
    }
    const Fusion::Look::ScreenLook look = Fusion::Look::Parse(text);
    // One of the ready ones can have values in its text that make no difference to it
    const Fusion::Look::ReadyLook* const ready = Fusion::Look::FindReady(look);
    return ToJString(env, Fusion::Look::ToText(ready ? ready->look : look));
}

JNIEXPORT jboolean JNICALL Java_org_citra_citra_1emu_fusion_ScreenLooks_driverFailed(JNIEnv*,
                                                                                     jobject) {
    return Fusion::Look::DriverFailed();
}

} // extern "C"
