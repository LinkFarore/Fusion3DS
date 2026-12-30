// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

package org.citra.citra_emu.fusion

import android.net.Uri
import android.os.ParcelFileDescriptor
import androidx.lifecycle.ViewModel
import androidx.lifecycle.viewModelScope
import java.io.File
import java.io.InputStream
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import org.citra.citra_emu.CitraApplication
import org.citra.citra_emu.R
import org.citra.citra_emu.utils.Log

/** Changes the faces of Miis. The work goes on when the page is left. */
class MiiFacesViewModel : ViewModel() {
    private val _isBusy = MutableStateFlow(false)
    val isBusy get() = _isBusy.asStateFlow()

    /** The text for what went wrong, or 0 */
    private val _problem = MutableStateFlow(0)
    val problem get() = _problem.asStateFlow()

    fun problemShown() {
        _problem.value = 0
    }

    fun bring(file: Uri) = change {
        when (read(file)) {
            MiiFaces.DONE -> 0
            MiiFaces.NOT_SAVED -> R.string.mii_faces_not_saved
            NOT_READ -> R.string.mii_faces_not_read
            else -> R.string.mii_faces_wrong_file
        }
    }

    fun setAside() = change {
        if (MiiFaces.setAside()) 0 else R.string.mii_faces_not_renamed
    }

    private fun change(work: () -> Int) {
        if (_isBusy.value) {
            return
        }
        _isBusy.value = true
        viewModelScope.launch {
            _problem.value = withContext(Dispatchers.IO) { work() }
            _isBusy.value = false
        }
    }

    private fun read(file: Uri): Int {
        val context = CitraApplication.appContext
        var copy: File? = null
        return try {
            context.contentResolver.openFileDescriptor(file, "r")?.use {
                if (it.statSize > 0) {
                    return bring(it)
                }
            }
            // From the internet, for example. That cannot be read from any place.
            val whole = File.createTempFile("mii_faces", null, context.cacheDir)
            copy = whole
            context.contentResolver.openInputStream(file)!!.use { save(it, whole) }
            ParcelFileDescriptor.open(whole, ParcelFileDescriptor.MODE_READ_ONLY).use { bring(it) }
        } catch (e: Exception) {
            Log.error("[MiiFacesViewModel] Cannot read the file: ${e.message}")
            NOT_READ
        } finally {
            copy?.delete()
        }
    }

    private fun bring(file: ParcelFileDescriptor) = MiiFaces.bring("fd://${file.fd}")

    private fun save(from: InputStream, to: File) = to.outputStream().use {
        val part = ByteArray(1 shl 16)
        var left = MOST_BYTES
        while (left > 0) {
            val size = from.read(part)
            if (size < 0) {
                break
            }
            it.write(part, 0, size)
            left -= size
        }
    }

    private companion object {
        /** Beside what [MiiFaces.bring] answers */
        const val NOT_READ = -1

        /** No file with faces is larger. */
        const val MOST_BYTES = 64 * 1024 * 1024
    }
}
