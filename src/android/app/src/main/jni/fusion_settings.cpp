// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <span>
#include <string>
#include <vector>
#include <jni.h>
#include "common/common_types.h"
#include "common/file_util.h"
#include "jni/android_common/android_common.h"

extern "C" {

/// Writes a file of the settings, "config.ini" or "custom/<id>.ini", as a whole or not at all.
JNIEXPORT jboolean JNICALL Java_org_citra_citra_1emu_features_settings_utils_SettingsFile_replace(
    JNIEnv* env, jobject, jstring j_name, jbyteArray j_data) {
    std::vector<u8> data(env->GetArrayLength(j_data));
    env->GetByteArrayRegion(j_data, 0, static_cast<jsize>(data.size()),
                            reinterpret_cast<jbyte*>(data.data()));
    const std::string path =
        FileUtil::GetUserPath(FileUtil::UserPath::ConfigDir) + GetJString(env, j_name);
    return FileUtil::CreateFullPath(path) &&
           FileUtil::ReplaceWhole(path, {std::span<const u8>{data}});
}

} // extern "C"
