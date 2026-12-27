// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <string>
#include <jni.h>
#include "common/android_utils.h"
#include "common/file_util.h"
#include "core/hle/service/am/am.h"
#include "core/hle/service/fs/archive.h"
#include "fusion/cpu/recomp_store.h"
#include "jni/android_common/android_common.h"

extern "C" {

JNIEXPORT void JNICALL Java_org_citra_citra_1emu_fusion_Recompiler_setLibraryFolder(JNIEnv* env,
                                                                                    jobject,
                                                                                    jstring path) {
    Fusion::Recomp::SetLibraryDirectory(GetJString(env, path));
}

JNIEXPORT jboolean JNICALL
Java_org_citra_citra_1emu_fusion_Recompiler_hasLibrary(JNIEnv*, jobject, jlong title_id) {
    return Fusion::Recomp::HasLibrary(static_cast<u64>(title_id));
}

JNIEXPORT jboolean JNICALL
Java_org_citra_citra_1emu_fusion_Recompiler_deleteLibrary(JNIEnv*, jobject, jlong title_id) {
    return Fusion::Recomp::DeleteLibrary(static_cast<u64>(title_id));
}

/// The file of the title's installed update, or an empty text.
JNIEXPORT jstring JNICALL Java_org_citra_citra_1emu_fusion_Recompiler_updatePath(JNIEnv* env,
                                                                                 jobject,
                                                                                 jlong title_id) {
    const u64 id = static_cast<u64>(title_id);
    std::string path;
    if ((id >> 32) == 0x00040000) {
        path = Service::AM::GetTitleContentPath(Service::FS::MediaType::SDMC,
                                                0x0004000E00000000ULL | (id & 0xFFFFFFFF));
    }
    return ToJString(env, !path.empty() && FileUtil::Exists(path)
                              ? AndroidUtils::TranslateFilePath(path)
                              : std::string{});
}

} // extern "C"
