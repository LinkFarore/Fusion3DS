// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

package org.citra.citra_emu.features.updatechecker

import java.io.File
import java.io.FileOutputStream
import java.io.IOException
import java.net.HttpURLConnection
import java.net.MalformedURLException
import java.net.URL
import java.security.MessageDigest
import kotlin.coroutines.CoroutineContext
import kotlinx.coroutines.currentCoroutineContext
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.first
import org.citra.citra_emu.R

/** Why there is no update, with the sentence for the player */
enum class Problem(val text: Int) {
    /** GitHub cannot be reached, or the connection broke off */
    NO_ANSWER(R.string.update_no_answer),

    /** What came back is not what we expect */
    BAD_ANSWER(R.string.update_bad_answer),

    /** The file does not have the size or the checksum */
    WRONG_FILE(R.string.update_wrong_file),
    NO_SPACE(R.string.update_no_space),

    /** The file is not a newer version of this app from the same people */
    BAD_PACKAGE(R.string.update_bad_package),

    /** Android did not take it */
    NOT_INSTALLED(R.string.update_not_installed)
}

class UpdateException(val problem: Problem, message: String) : Exception(message)

/**
 * Fetches the list of releases and the file of one. The requests say nothing about the player: by
 * itself Android would add the name of the device.
 *
 * @param open Only makes the connection. Tests have one of their own.
 */
class UpdateDownload(private val open: (URL) -> HttpURLConnection) {
    fun list(): String = get(UpdateChecker.LIST) { connection ->
        val text = StringBuilder()
        connection.inputStream.reader().use { reader ->
            val buffer = CharArray(1 shl 14)
            while (true) {
                val count = reader.read(buffer)
                if (count < 0) {
                    break
                }
                text.appendRange(buffer, 0, count)
                if (text.length > MAX_LIST) {
                    throw UpdateException(Problem.BAD_ANSWER, "the list is too long")
                }
            }
        }
        text.toString()
    }

    /**
     * Goes on where an earlier try has stopped. The caller checks what comes out of it.
     *
     * @param isSeen Newer versions of Android cut an app in the background off from the network.
     * Then the download waits for the player to come back.
     */
    suspend fun fetch(
        release: Release,
        file: File,
        done: MutableStateFlow<Long>,
        isSeen: StateFlow<Boolean>
    ) {
        val context = currentCoroutineContext()
        while (file.length() < release.size) {
            val before = file.length()
            val error = try {
                fetchPart(release, file, done, context)
                "the file ended early"
            } catch (e: IOException) {
                e.toString()
            }
            context.ensureActive()
            // Each new connection has to bring something, so this ends
            if (file.length() <= before) {
                if (isSeen.value) {
                    throw UpdateException(Problem.NO_ANSWER, error)
                }
                isSeen.first { it }
            }
        }
    }

    private fun fetchPart(
        release: Release,
        file: File,
        done: MutableStateFlow<Long>,
        context: CoroutineContext
    ) = get(release.url, file.length()) { connection ->
        // A server that does not know how to go on begins again
        val goesOn = connection.responseCode == HttpURLConnection.HTTP_PARTIAL
        var size = if (goesOn) file.length() else 0L
        val buffer = ByteArray(1 shl 16)
        storage { FileOutputStream(file, goesOn) }.use { out ->
            connection.inputStream.use { input ->
                while (true) {
                    val count = input.read(buffer)
                    context.ensureActive()
                    if (count < 0) {
                        break
                    }
                    size += count
                    if (size > release.size) {
                        throw UpdateException(Problem.WRONG_FILE, "more than ${release.size} bytes")
                    }
                    storage { out.write(buffer, 0, count) }
                    done.value = size
                }
            }
        }
    }

    private fun <T> storage(work: () -> T): T = try {
        work()
    } catch (e: IOException) {
        throw UpdateException(Problem.NO_SPACE, e.toString())
    }

    private fun <T> get(address: String, from: Long = 0, read: (HttpURLConnection) -> T): T {
        var url = URL(address)
        repeat(MAX_CONNECTIONS) {
            val connection = open(url)
            try {
                connection.instanceFollowRedirects = false
                connection.connectTimeout = TIMEOUT
                connection.readTimeout = TIMEOUT
                connection.setRequestProperty("User-Agent", "Fusion3DS")
                connection.setRequestProperty("Accept-Encoding", "identity")
                if (from > 0) {
                    connection.setRequestProperty("Range", "bytes=$from-")
                }
                when (val code = connection.responseCode) {
                    HttpURLConnection.HTTP_OK, HttpURLConnection.HTTP_PARTIAL ->
                        return read(connection)

                    301, 302, 303, 307, 308 -> {
                        val target = connection.getHeaderField("Location").orEmpty()
                        url = try {
                            URL(url, target).takeIf { UpdateChecker.mayLead(url, it) }
                        } catch (_: MalformedURLException) {
                            null
                        } ?: throw UpdateException(Problem.BAD_ANSWER, "leads to $target")
                    }

                    else -> throw UpdateException(Problem.BAD_ANSWER, "${url.host} says $code")
                }
            } finally {
                connection.disconnect()
            }
        }
        throw UpdateException(Problem.BAD_ANSWER, "leads from one address to the next")
    }

    companion object {
        private const val TIMEOUT = 15000
        private const val MAX_CONNECTIONS = 6
        private const val MAX_LIST = 8 shl 20

        /** Whether the whole file is there, and exactly the one from the list */
        fun isComplete(release: Release, file: File): Boolean {
            if (file.length() != release.size) {
                return false
            }
            val digest = MessageDigest.getInstance("SHA-256")
            file.inputStream().use { input ->
                val buffer = ByteArray(1 shl 16)
                while (true) {
                    val count = input.read(buffer)
                    if (count < 0) {
                        break
                    }
                    digest.update(buffer, 0, count)
                }
            }
            return toHex(digest.digest()) == release.sha256
        }

        fun toHex(bytes: ByteArray) = bytes.joinToString("") { "%02x".format(it) }
    }
}
