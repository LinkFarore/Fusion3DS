// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

package org.citra.citra_emu.features.updatechecker

import java.io.File
import java.io.IOException
import java.io.RandomAccessFile
import java.net.HttpURLConnection
import java.net.URL
import java.nio.file.Files
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.runBlocking
import org.citra.citra_emu.features.updatechecker.FakeGitHub.Companion.STORE
import org.citra.citra_emu.features.updatechecker.FakeGitHub.Companion.part
import org.citra.citra_emu.features.updatechecker.FakeGitHub.Companion.release
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertThrows
import org.junit.Assert.assertTrue
import org.junit.Assume.assumeTrue
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder

class UpdateDownloadTest {
    @get:Rule
    val folder = TemporaryFolder()

    private val file by lazy { File(folder.root, release.file) }
    private val done = MutableStateFlow(0L)

    private fun fetch(server: FakeGitHub) = runBlocking {
        UpdateDownload(server::open).fetch(release, file, done, MutableStateFlow(true))
    }

    private fun problem(work: () -> Unit) =
        assertThrows(UpdateException::class.java) { work() }.problem

    @Test
    fun wholeFile() {
        val server = FakeGitHub.good()
        fetch(server)
        assertArrayEquals(FakeGitHub.file, file.readBytes())
        assertEquals(release.size, done.value)
        assertTrue(UpdateDownload.isComplete(release, file))
        assertEquals(listOf(release.url, STORE), server.requests.map { it.url.toString() })
        // Nothing about the device, and nothing else either
        for (request in server.requests) {
            assertEquals(
                mapOf("User-Agent" to "Fusion3DS", "Accept-Encoding" to "identity"),
                request.headers
            )
        }
    }

    @Test
    fun onlyTheExactFile() {
        fetch(FakeGitHub.good())
        assertFalse(UpdateDownload.isComplete(release.copy(size = release.size + 1), file))
        assertFalse(UpdateDownload.isComplete(release.copy(sha256 = "0".repeat(64)), file))
        file.writeBytes(FakeGitHub.file.clone().also { it[5000] = (it[5000] + 1).toByte() })
        assertFalse(UpdateDownload.isComplete(release, file))
        file.writeBytes(FakeGitHub.file.copyOf(9999))
        assertFalse(UpdateDownload.isComplete(release, file))
        file.delete()
        assertFalse(UpdateDownload.isComplete(release, file))
    }

    @Test
    fun goesOnAfterABreak() {
        // It breaks again and again, but something comes each time
        val server = FakeGitHub.good { breaksAfter = 2500 }
        fetch(server)
        assertTrue(UpdateDownload.isComplete(release, file))
        assertEquals(
            listOf(null, "bytes=2500-", "bytes=5000-", "bytes=7500-"),
            server.requests.filter { it.url.toString() == STORE }.map { it.headers["Range"] }
        )
    }

    @Test
    fun endsWhenNothingComes() {
        val server = FakeGitHub { url, from ->
            if (url.host == "github.com") {
                Reply(302, leadsTo = STORE)
            } else {
                part(from).apply { breaksAfter = if (from == 0) 3000 else 0 }
            }
        }
        assertEquals(Problem.NO_ANSWER, problem { fetch(server) })
        assertEquals(3000, file.length())
        assertEquals(4, server.requests.size)

        // The next try goes on there
        fetch(FakeGitHub.good())
        assertTrue(UpdateDownload.isComplete(release, file))
    }

    @Test
    fun serverThatCannotGoOn() {
        file.writeBytes(FakeGitHub.file.copyOf(4000))
        fetch(FakeGitHub { _, _ -> Reply(200, FakeGitHub.file) })
        assertTrue(UpdateDownload.isComplete(release, file))

        // One that always breaks at the same place does not go on forever
        file.delete()
        val server = FakeGitHub { _, _ -> Reply(200, FakeGitHub.file).apply { breaksAfter = 700 } }
        assertEquals(Problem.NO_ANSWER, problem { fetch(server) })
        assertEquals(2, server.requests.size)
    }

    @Test
    fun tooMuch() {
        val server = FakeGitHub { _, _ -> Reply(200, ByteArray(200_000)) }
        assertEquals(Problem.WRONG_FILE, problem { fetch(server) })
        assertTrue(file.length() <= release.size)
    }

    @Test
    fun tooLittle() {
        val server = FakeGitHub { _, from ->
            if (from == 0) Reply(200, FakeGitHub.file.copyOf(100)) else Reply(206)
        }
        assertEquals(Problem.NO_ANSWER, problem { fetch(server) })
    }

    @Test
    fun foreignAddresses() {
        for (target in listOf(
            "https://example.org/a",
            "http://github.com/a",
            "http://release-assets.githubusercontent.com/a",
            "//example.org/a",
            "javascript:alert(1)",
            "ftp://github.com/a",
            "https://127.0.0.1/a"
        )) {
            val server = FakeGitHub { _, _ -> Reply(302, leadsTo = target) }
            assertEquals(target, Problem.BAD_ANSWER, problem { fetch(server) })
            assertEquals(target, 1, server.requests.size)
            assertFalse(file.exists())
        }
    }

    @Test
    fun oddAnswers() {
        for (code in listOf(-1, 204, 304, 403, 404, 429, 500, 503)) {
            val server = FakeGitHub { _, _ -> Reply(code, "[]".toByteArray()) }
            assertEquals(Problem.BAD_ANSWER, problem { fetch(server) })
            assertEquals(Problem.BAD_ANSWER, problem { UpdateDownload(server::open).list() })
        }
        // In a circle, or to nowhere
        for (target in listOf(STORE, null)) {
            val server = FakeGitHub { _, _ -> Reply(302, leadsTo = target) }
            assertEquals(Problem.BAD_ANSWER, problem { fetch(server) })
            assertEquals(6, server.requests.size)
        }
        val endless = FakeGitHub { _, _ -> Reply(200, ByteArray(9 shl 20) { ' '.code.toByte() }) }
        assertEquals(Problem.BAD_ANSWER, problem { UpdateDownload(endless::open).list() })
    }

    @Test
    fun noNetwork() {
        val download = UpdateDownload { throw IOException("No route to host") }
        assertThrows(IOException::class.java) { download.list() }
        assertEquals(
            Problem.NO_ANSWER,
            problem {
                runBlocking { download.fetch(release, file, done, MutableStateFlow(true)) }
            }
        )
    }

    @Test
    fun noSpace() {
        assumeTrue(File("/dev/full").exists())
        Files.createSymbolicLink(file.toPath(), File("/dev/full").toPath())
        assertEquals(Problem.NO_SPACE, problem { fetch(FakeGitHub.good()) })
    }

    /** From GitHub: FUSION3DS_UPDATE_TEST=1 ./gradlew :app:testVanillaReleaseUnitTest */
    @Test
    fun forReal() {
        assumeTrue(System.getenv("FUSION3DS_UPDATE_TEST") != null)
        val download = UpdateDownload { it.openConnection() as HttpURLConnection }
        val newest = UpdateChecker.findNewest(download.list(), "0.1.0", false)!!
        println("${newest.version}: ${newest.size} bytes from ${URL(newest.url).host}")
        val real = File(folder.root, newest.file)
        runBlocking { download.fetch(newest, real, done, MutableStateFlow(true)) }
        assertTrue(UpdateDownload.isComplete(newest, real))
        // And once more from the middle
        RandomAccessFile(real, "rw").use { it.setLength(newest.size / 2) }
        runBlocking { download.fetch(newest, real, done, MutableStateFlow(true)) }
        assertTrue(UpdateDownload.isComplete(newest, real))
    }
}
