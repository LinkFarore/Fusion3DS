// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <string>
#include <jni.h>
#include "common/android_utils.h"
#include "common/file_util.h"
#include "core/core.h"
#include "core/hle/service/am/am.h"
#include "core/hle/service/fs/archive.h"
#include "fusion/cpu/arm_recomp.h"
#include "fusion/cpu/recomp_store.h"
#include "jni/android_common/android_common.h"

extern "C" {

JNIEXPORT void JNICALL Java_org_citra_citra_1emu_fusion_Recompiler_setLibraryFolder(JNIEnv* env,
                                                                                    jobject,
                                                                                    jstring path) {
    Fusion::Recomp::SetLibraryDirectory(GetJString(env, path));
}

JNIEXPORT jboolean JNICALL Java_org_citra_citra_1emu_fusion_Recompiler_hasLibrary(JNIEnv*, jobject,
                                                                                  jlong title_id) {
    return Fusion::Recomp::HasLibrary(static_cast<u64>(title_id));
}

JNIEXPORT jint JNICALL Java_org_citra_citra_1emu_fusion_Recompiler_whyRefused(JNIEnv*, jobject,
                                                                              jlong title_id) {
    return static_cast<jint>(Fusion::Recomp::WhyRefused(static_cast<u64>(title_id)));
}

JNIEXPORT jboolean JNICALL
Java_org_citra_citra_1emu_fusion_Recompiler_isLibraryOld(JNIEnv*, jobject, jlong title_id) {
    return Fusion::Recomp::IsLibraryOld(static_cast<u64>(title_id));
}

/// 1 when the open game runs as recompiled code, 0 when it does not, 2 when the JIT took over from
/// it, and -1 while none can be asked.
JNIEXPORT jint JNICALL Java_org_citra_citra_1emu_fusion_Recompiler_use(JNIEnv*, jobject) {
    Core::System& system = Core::System::GetInstance();
    const auto powered_on = system.KeepPoweredOn();
    if (!powered_on) {
        return -1;
    }
    return Fusion::Recomp::HasJitTakenOver(system) ? 2 : Fusion::Recomp::IsRunning(system) ? 1 : 0;
}

JNIEXPORT jboolean JNICALL Java_org_citra_citra_1emu_fusion_Recompiler_useNewCode(JNIEnv*, jobject,
                                                                                  jlong title_id) {
    return Core::System::GetInstance().UseNewRecompiledCode(static_cast<u64>(title_id));
}

JNIEXPORT jboolean JNICALL
Java_org_citra_citra_1emu_fusion_Recompiler_canBeMadeByItself(JNIEnv*, jobject, jlong title_id) {
    return Fusion::Recomp::CanBeMadeByItself(static_cast<u64>(title_id));
}

JNIEXPORT void JNICALL
Java_org_citra_citra_1emu_fusion_Recompiler_leaveToPlayer(JNIEnv*, jobject, jlong title_id) {
    Fusion::Recomp::LeaveToPlayer(static_cast<u64>(title_id));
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
