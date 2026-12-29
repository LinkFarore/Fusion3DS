// Copyright 2023-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

package org.citra.citra_emu.camera

import android.graphics.Bitmap
import androidx.activity.result.PickVisualMediaRequest
import androidx.activity.result.contract.ActivityResultContracts
import androidx.annotation.Keep
import androidx.core.graphics.drawable.toBitmap
import coil.executeBlocking
import coil.imageLoader
import coil.request.ImageRequest
import org.citra.citra_emu.CitraApplication
import org.citra.citra_emu.fusion.Question

// Used in native code.
object StillImageCameraHelper {
    private var filePickerPath: String? = null

    // Opens file picker for camera.
    @Suppress("unused")
    @Keep
    @JvmStatic
    fun openFilePicker(): String? {
        filePickerPath = null

        // At this point, we are assuming that we already have permissions as they are
        // needed to launch a game
        Question.ask { emulationActivity ->
            val request = PickVisualMediaRequest.Builder()
                .setMediaType(ActivityResultContracts.PickVisualMedia.ImageOnly).build()
            emulationActivity.openImageLauncher.launch(request)
        }
        return filePickerPath
    }

    // Called from EmulationActivity.
    // Fusion3DS: null if the player chose none. The camera of the game shows nothing then.
    @JvmStatic
    fun onFilePickerResult(result: String?) {
        filePickerPath = result
        Question.answer()
    }

    // Blocking call. Load image from file and crop/resize it to fit in width x height.
    @Suppress("unused")
    @Keep
    @JvmStatic
    fun loadImageFromFile(uri: String?, width: Int, height: Int): Bitmap? {
        val context = CitraApplication.appContext
        val request = ImageRequest.Builder(context)
            .data(uri)
            .size(width, height)
            .allowHardware(false)
            .build()
        return context.imageLoader.executeBlocking(request).drawable?.toBitmap(
            width,
            height,
            Bitmap.Config.ARGB_8888
        )
    }
}
