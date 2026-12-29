// Copyright 2023-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

package org.citra.citra_emu.utils

import androidx.annotation.Keep
import androidx.core.content.ContextCompat
import org.citra.citra_emu.CitraApplication
import org.citra.citra_emu.NativeLibrary
import org.citra.citra_emu.R

@Keep
object DiskShaderCacheProgress {
    /**
     * Fusion3DS: the game is through with loading. There may be no page at that moment, so the next
     * one looks here. Only for the UI thread.
     */
    var isComplete = false

    @JvmStatic
    fun loadProgress(stage: LoadCallbackStage, progress: Int, max: Int, obj: String) {
        ContextCompat.getMainExecutor(CitraApplication.appContext).execute {
            // Fusion3DS: the player may have closed the game meanwhile. The page shows the next one.
            if (!NativeLibrary.isRunning()) {
                return@execute
            }
            isComplete = stage == LoadCallbackStage.Complete

            val emulationActivity = NativeLibrary.sEmulationActivity.get()
            if (emulationActivity == null) {
                Log.error("[DiskShaderCacheProgress] EmulationActivity not present")
                return@execute
            }
            val emulationViewModel = emulationActivity.emulationViewModel

            when (stage) {
                LoadCallbackStage.Prepare -> {}

                LoadCallbackStage.Decompile -> emulationViewModel.updateProgress(
                    emulationActivity.getString(R.string.preparing_shaders),
                    progress,
                    max
                )

                LoadCallbackStage.Build -> emulationViewModel.updateProgress(
                    emulationActivity.getString(R.string.building_shaders, obj),
                    progress,
                    max
                )

                LoadCallbackStage.Complete -> emulationActivity.onEmulationStarted()
            }
        }
    }

    // Equivalent to VideoCore::LoadCallbackStage
    enum class LoadCallbackStage {
        Prepare,
        Decompile,
        Build,
        Complete
    }
}
