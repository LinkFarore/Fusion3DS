// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

package org.citra.citra_emu.fusion

import android.content.Context
import android.net.Uri
import androidx.documentfile.provider.DocumentFile
import java.io.InputStream
import java.util.zip.ZipEntry
import java.util.zip.ZipOutputStream
import org.citra.citra_emu.utils.Log
import org.citra.citra_emu.utils.PermissionsHandler

/** Everything that helps with a report, in one file that a browser can attach to it. */
object LogFiles {
    const val NAME = "fusion3ds_logs.zip"

    enum class Result { SAVED, NOTHING_THERE, FAILED }

    /** Writes the file. Takes a moment, so not for the thread of the window. */
    fun save(context: Context, to: Uri): Result {
        // A new line also puts the ones before it into the file
        Log.info("[LogFiles] Saving the log")
        val files = mutableMapOf<String, () -> InputStream?>()
        DocumentFile.fromTreeUri(context, PermissionsHandler.citraDirectory)
            ?.findFile("log")?.listFiles().orEmpty()
            .forEach { file ->
                val name = file.name
                if (name != null && name.startsWith("fusion3ds_")) {
                    files[name] = { context.contentResolver.openInputStream(file.uri) }
                }
            }
        // Share Log leaves copies of these in the folder, which may be older
        CrashReport.files(context).forEach { files[it.name] = { it.inputStream() } }

        val result = runCatching {
            var count = 0
            ZipOutputStream(context.contentResolver.openOutputStream(to, "wt")!!).use { zip ->
                for ((name, open) in files) {
                    // One that cannot be read does not cost the others
                    val from = runCatching { open() }.getOrNull() ?: continue
                    zip.putNextEntry(ZipEntry(name))
                    from.use { it.copyTo(zip) }
                    zip.closeEntry()
                    count++
                }
            }
            if (count > 0) Result.SAVED else Result.NOTHING_THERE
        }.getOrElse {
            Log.warning("[LogFiles] $it")
            Result.FAILED
        }
        if (result != Result.SAVED) {
            runCatching { DocumentFile.fromSingleUri(context, to)?.delete() }
        }
        return result
    }
}
