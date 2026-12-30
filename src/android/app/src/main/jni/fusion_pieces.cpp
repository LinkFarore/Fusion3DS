// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <jni.h>
#include "common/settings.h"
#include "core/frontend/framebuffer_layout.h"
#include "fusion/screens/pieces.h"
#include "fusion/screens/ready_pieces.h"
#include "jni/android_common/android_common.h"

// For ScreenPieces.kt. The page that is shown is changed in native.cpp, which has the window.

extern "C" {

JNIEXPORT jstring JNICALL Java_org_citra_citra_1emu_fusion_ScreenPieces_readyFor(JNIEnv* env,
                                                                                 jobject,
                                                                                 jlong title_id) {
    return ToJString(env,
                     Fusion::Pieces::ToText(Fusion::Pieces::ReadyFor(static_cast<u64>(title_id))));
}

JNIEXPORT jboolean JNICALL Java_org_citra_citra_1emu_fusion_ScreenPieces_hasNextPage(JNIEnv*,
                                                                                     jobject) {
    const auto pages = Fusion::Pieces::Parse(Settings::values.screen_pieces.GetValue());
    return static_cast<jboolean>(Layout::ShownPage() && pages->size() > 1);
}

} // extern "C"
