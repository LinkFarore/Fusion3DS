// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

package org.citra.citra_emu.features.updatechecker

import android.content.Intent
import android.content.pm.PackageInstaller
import java.io.File
import java.util.concurrent.CountDownLatch
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.withTimeout
import org.citra.citra_emu.R
import org.citra.citra_emu.features.updatechecker.FakeGitHub.Companion.STORE
import org.citra.citra_emu.features.updatechecker.FakeGitHub.Companion.part
import org.citra.citra_emu.features.updatechecker.FakeGitHub.Companion.release
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertSame
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder

private class FakeInstaller : UpdateInstaller {
    override var isOurs = true
    override var obstacle: Int? = null
    override var isAllowed = true
    override var session: Int? = null
    var fault: Exception? = null
    var installFault: Exception? = null
    var installed: ByteArray? = null
    var sessions = 0
    var room = Long.MAX_VALUE

    override fun check(file: File) {
        fault?.let { throw it }
    }

    override fun room(folder: File) = room

    override suspend fun install(file: File) {
        session = ++sessions
        installFault?.let { throw it }
        installed = file.readBytes()
    }

    override fun giveUp() {
        session = null
    }

    override fun log(message: String) = println(message)
}

class UpdaterTest {
    @get:Rule
    val temporary = TemporaryFolder()

    private val folder by lazy { File(temporary.root, "update") }
    private val file by lazy { File(folder, release.file) }
    private val installer = FakeInstaller()
    private val question = Intent()

    /** The thread of the test is the one of the app. */
    private fun test(
        server: FakeGitHub = FakeGitHub.good(),
        version: String = "0.3.0",
        work: suspend CoroutineScope.(Updater) -> Unit
    ) = runBlocking {
        val scope = CoroutineScope(coroutineContext + SupervisorJob())
        val updater = make(scope, server, version)
        withTimeout(20_000) { work(updater) }
        scope.cancel()
    }

    private fun make(scope: CoroutineScope, server: FakeGitHub, version: String = "0.3.0") =
        Updater(installer, UpdateDownload(server::open), folder, version, scope, Dispatchers.IO)
            .apply { isSeen.value = true }

    private suspend inline fun <reified T : UpdateState> Updater.wait(): T =
        withTimeout(10_000) { state.first { it is T } as T }

    private suspend fun waitUntil(isTrue: () -> Boolean) = withTimeout(10_000) {
        while (!isTrue()) {
            delay(5)
        }
    }

    @Test
    fun asking() = test { updater ->
        updater.ask(false)
        assertEquals(UpdateState.Asking, updater.state.value)
        assertEquals(release, updater.wait<UpdateState.Offer>().release)
        assertEquals(release, updater.findAtStart(false))
    }

    @Test
    fun askingTheNewest() = test(version = "0.4.0") { updater ->
        updater.ask(false)
        updater.wait<UpdateState.Newest>()
        assertNull(updater.findAtStart(false))
    }

    @Test
    fun askingInVain() {
        val answers = mapOf(
            FakeGitHub { _, _ -> Reply(403) } to Problem.BAD_ANSWER,
            FakeGitHub { _, _ -> Reply(200, "<html>".toByteArray()) } to Problem.BAD_ANSWER,
            FakeGitHub { _, _ -> throw java.net.UnknownHostException() } to Problem.NO_ANSWER,
            // From a firewall
            FakeGitHub { _, _ -> throw SecurityException() } to Problem.NO_ANSWER
        )
        for ((server, problem) in answers) {
            test(server) { updater ->
                updater.ask(false)
                assertEquals(UpdateState.Failed(problem, null), updater.wait<UpdateState.Failed>())
                assertNull(updater.findAtStart(false))
            }
        }
    }

    @Test
    fun wholeWay() = test { updater ->
        updater.offer(release)
        assertTrue(updater.canInstall(release))
        updater.start(release)
        updater.wait<UpdateState.Preparing>()
        waitUntil { installer.installed != null }
        assertArrayEquals(FakeGitHub.file, installer.installed)
        assertNull(updater.takeQuestion())

        updater.onStatus(1, PackageInstaller.STATUS_PENDING_USER_ACTION, question)
        updater.wait<UpdateState.Question>()
        // Once only, although the page may be made anew
        assertSame(question, updater.takeQuestion())
        assertNull(updater.takeQuestion())
        assertEquals(UpdateState.Installing(release), updater.state.value)
        // The new version has nothing more to do than to remove the file
        updater.onStatus(1, PackageInstaller.STATUS_SUCCESS, null)
        assertEquals(UpdateState.Installing(release), updater.state.value)
        assertEquals(1, installer.session)
        assertTrue(file.exists())
    }

    @Test
    fun playerSaysNo() = test { updater ->
        updater.start(release)
        waitUntil { installer.installed != null }
        updater.onStatus(1, PackageInstaller.STATUS_PENDING_USER_ACTION, question)
        updater.takeQuestion()
        updater.onStatus(1, PackageInstaller.STATUS_FAILURE_ABORTED, null)
        assertEquals(UpdateState.Idle, updater.state.value)
        waitUntil { !folder.exists() && installer.session == null }
    }

    @Test
    fun androidSaysNo() {
        for ((status, problem) in mapOf(
            PackageInstaller.STATUS_FAILURE to Problem.NOT_INSTALLED,
            PackageInstaller.STATUS_FAILURE_BLOCKED to Problem.NOT_INSTALLED,
            PackageInstaller.STATUS_FAILURE_CONFLICT to Problem.NOT_INSTALLED,
            PackageInstaller.STATUS_FAILURE_INVALID to Problem.NOT_INSTALLED,
            PackageInstaller.STATUS_FAILURE_STORAGE to Problem.NO_SPACE
        )) {
            test { updater ->
                updater.start(release)
                waitUntil { installer.installed != null }
                updater.onStatus(installer.session!!, status, null)
                assertEquals(UpdateState.Failed(problem, release), updater.state.value)
                waitUntil { installer.session == null }
                installer.installed = null
            }
        }
    }

    @Test
    fun answersOfAnEarlierSession() = test { updater ->
        updater.start(release)
        waitUntil { installer.installed != null }
        installer.installed = null
        updater.cancel()
        updater.start(release)
        waitUntil { installer.installed != null }
        assertEquals(2, installer.session)
        updater.onStatus(1, PackageInstaller.STATUS_FAILURE_ABORTED, null)
        updater.onStatus(1, PackageInstaller.STATUS_PENDING_USER_ACTION, question)
        assertTrue(updater.state.value is UpdateState.Preparing)

        updater.cancel()
        updater.onStatus(2, PackageInstaller.STATUS_PENDING_USER_ACTION, question)
        assertEquals(UpdateState.Idle, updater.state.value)
    }

    @Test
    fun cancelling() {
        val isReading = CountDownLatch(1)
        val mayGoOn = CountDownLatch(1)
        var isFirst = true
        val server = FakeGitHub.good {
            if (isFirst) {
                isFirst = false
                onRead = {
                    isReading.countDown()
                    mayGoOn.await()
                }
            }
        }
        test(server) { updater ->
            updater.start(release)
            waitUntil { isReading.count == 0L }
            updater.cancel()
            // At once, although the connection still hangs
            assertEquals(UpdateState.Idle, updater.state.value)
            // The next one waits for the end of the first, so that never two write into the file
            updater.start(release)
            delay(100)
            assertEquals(2, server.requests.size)
            assertTrue(updater.state.value is UpdateState.Downloading)
            mayGoOn.countDown()
            waitUntil { installer.installed != null }
            assertArrayEquals(FakeGitHub.file, installer.installed)
            updater.cancel()
            waitUntil { !folder.exists() }
            assertEquals(UpdateState.Idle, updater.state.value)
        }
    }

    @Test
    fun cancelledThenBroken() {
        val isReading = CountDownLatch(1)
        val mayGoOn = CountDownLatch(1)
        val server = FakeGitHub.good {
            onRead = {
                isReading.countDown()
                mayGoOn.await()
            }
            breaksAfter = 0
        }
        test(server) { updater ->
            updater.start(release)
            waitUntil { isReading.count == 0L }
            updater.cancel()
            mayGoOn.countDown()
            delay(200)
            assertEquals(UpdateState.Idle, updater.state.value)
            assertFalse(folder.exists())
        }
    }

    @Test
    fun damagedFile() = test(
        FakeGitHub { _, _ -> Reply(200, FakeGitHub.file.clone().also { it[0] = 1 }) }
    ) { updater ->
        updater.start(release)
        assertEquals(Problem.WRONG_FILE, updater.wait<UpdateState.Failed>().problem)
        assertEquals(0, installer.sessions)
        // The next try begins from the start
        assertFalse(file.exists())
    }

    @Test
    fun brokenDownload() {
        var isBroken = true
        val server = FakeGitHub.good {
            if (isBroken) {
                breaksAfter = if (body.size == FakeGitHub.file.size) 4000 else 0
            }
        }
        test(server) { updater ->
            updater.start(release)
            assertEquals(
                UpdateState.Failed(Problem.NO_ANSWER, release),
                updater.wait<UpdateState.Failed>()
            )
            assertEquals(4000, file.length())
            isBroken = false
            updater.start(release)
            waitUntil { installer.installed != null }
            assertEquals("bytes=4000-", server.requests.last().headers["Range"])
            assertArrayEquals(FakeGitHub.file, installer.installed)
        }
    }

    @Test
    fun brokenInTheBackground() {
        var isBroken = true
        val server = FakeGitHub.good {
            if (isBroken) {
                breaksAfter = if (body.size == FakeGitHub.file.size) 4000 else 0
            }
        }
        test(server) { updater ->
            updater.isSeen.value = false
            updater.start(release)
            waitUntil { server.requests.size == 4 }
            delay(100)
            assertTrue(updater.state.value is UpdateState.Downloading)
            isBroken = false
            updater.isSeen.value = true
            waitUntil { installer.installed != null }
            assertEquals(6, server.requests.size)
        }
    }

    @Test
    fun wrongApp() {
        for ((fault, problem) in mapOf(
            UpdateException(Problem.BAD_PACKAGE, "somebody else") to Problem.BAD_PACKAGE,
            NullPointerException() to Problem.BAD_PACKAGE
        )) {
            installer.fault = fault
            test { updater ->
                updater.start(release)
                assertEquals(problem, updater.wait<UpdateState.Failed>().problem)
                assertEquals(0, installer.sessions)
            }
        }
    }

    /** Free are more bytes, but Android does not give them out. */
    @Test
    fun noRoom() {
        val server = FakeGitHub.good()
        test(server) { updater ->
            installer.room = 2 * release.size - 1
            updater.start(release)
            assertEquals(Problem.NO_SPACE, updater.wait<UpdateState.Failed>().problem)
            assertEquals(0, server.requests.size)

            // Enough at first, and something else takes it during the download
            installer.room = 2 * release.size
            installer.isAllowed = false
            updater.start(release)
            updater.wait<UpdateState.Permission>()
            installer.isAllowed = true
            installer.room = release.size - 1
            updater.goOnIfAllowed()
            assertEquals(Problem.NO_SPACE, updater.wait<UpdateState.Failed>().problem)
            assertEquals(0, installer.sessions)

            // The file is there, so there only has to be room for the copy
            installer.room = release.size
            updater.start(release)
            waitUntil { installer.installed != null }
            assertEquals(2, server.requests.size)
        }
    }

    @Test
    fun questionWithoutAnswer() {
        val server = FakeGitHub.good()
        test(server) { updater ->
            updater.start(release)
            waitUntil { installer.installed != null }
            updater.onStatus(1, PackageInstaller.STATUS_PENDING_USER_ACTION, question)
            assertSame(question, updater.takeQuestion())
            installer.installed = null
            updater.start(release)
            waitUntil { installer.installed != null }
            updater.onStatus(2, PackageInstaller.STATUS_PENDING_USER_ACTION, question)
            assertSame(question, updater.takeQuestion())
            // Not fetched a second time
            assertEquals(2, server.requests.size)
        }
    }

    @Test
    fun installationThatCannotBegin() {
        installer.installFault = SecurityException()
        test { updater ->
            updater.start(release)
            assertEquals(Problem.NOT_INSTALLED, updater.wait<UpdateState.Failed>().problem)
        }
    }

    @Test
    fun permission() {
        val server = FakeGitHub.good()
        installer.isAllowed = false
        test(server) { updater ->
            updater.start(release)
            updater.wait<UpdateState.Permission>()
            // Back without it: still there, and the player can cancel
            updater.goOnIfAllowed()
            assertEquals(UpdateState.Permission(release), updater.state.value)
            assertEquals(0, installer.sessions)

            installer.isAllowed = true
            updater.goOnIfAllowed()
            waitUntil { installer.installed != null }
            // Not fetched a second time
            assertEquals(2, server.requests.size)
        }
    }

    @Test
    fun permissionEndsTheProcess() {
        installer.isAllowed = false
        test { updater ->
            updater.start(release)
            updater.wait<UpdateState.Permission>()
        }
        assertTrue(file.exists())
        installer.isAllowed = true
        val server = FakeGitHub.good()
        test(server) { updater ->
            updater.restore(release, waitedForPermission = true)
            assertEquals(UpdateState.Permission(release), updater.state.value)
            updater.goOnIfAllowed()
            waitUntil { installer.installed != null }
            assertEquals(0, server.requests.size)
        }
    }

    @Test
    fun restoring() {
        test { updater ->
            updater.restore(release, waitedForPermission = false)
            assertEquals(UpdateState.Offer(release), updater.state.value)
        }
        test { updater ->
            // The page was away while the player said no, but the process is the same
            updater.start(release)
            updater.cancel()
            updater.restore(release, waitedForPermission = false)
            assertEquals(UpdateState.Idle, updater.state.value)
        }
    }

    @Test
    fun notWhileAGameRuns() {
        val server = FakeGitHub.good()
        installer.obstacle = R.string.update_close_game
        test(server) { updater ->
            updater.start(release)
            updater.wait<UpdateState.Offer>()
            assertEquals(0, server.requests.size)

            // It begins during the download
            installer.obstacle = null
            installer.isAllowed = false
            updater.start(release)
            updater.wait<UpdateState.Permission>()
            installer.isAllowed = true
            installer.obstacle = R.string.update_close_game
            updater.goOnIfAllowed()
            updater.wait<UpdateState.Offer>()
            assertEquals(0, installer.sessions)

            // Or just before the question
            installer.obstacle = null
            updater.start(release)
            waitUntil { installer.installed != null }
            updater.onStatus(1, PackageInstaller.STATUS_PENDING_USER_ACTION, question)
            installer.obstacle = R.string.update_wait_recompiling
            assertNull(updater.takeQuestion())
            assertEquals(UpdateState.Offer(release), updater.state.value)
            waitUntil { installer.session == null }
        }
    }

    @Test
    fun onlyThePage() {
        val server = FakeGitHub.good()
        test(server) { updater ->
            assertFalse(updater.canInstall(Release("0.4.0")))
            updater.start(Release("0.4.0"))
            updater.wait<UpdateState.Offer>()
            installer.isOurs = false
            assertFalse(updater.canInstall(release))
            updater.start(release)
            updater.wait<UpdateState.Offer>()
            assertEquals(0, server.requests.size)
        }
    }

    @Test
    fun startOfTheApp() {
        folder.mkdirs()
        file.writeText("left over")
        test { updater ->
            updater.cancel()
            waitUntil { !folder.exists() }
            assertEquals(UpdateState.Idle, updater.state.value)
        }
    }

    @Test
    fun serverWithoutTheMiddle() = test(
        FakeGitHub { url, from ->
            if (url.toString() == STORE) part(from) else Reply(307, leadsTo = STORE)
        }
    ) { updater ->
        updater.start(release)
        waitUntil { installer.installed != null }
        assertArrayEquals(FakeGitHub.file, installer.installed)
    }
}
