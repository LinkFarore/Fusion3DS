// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

package org.citra.citra_emu.features.updatechecker

import android.content.Intent
import android.content.pm.PackageInstaller
import java.io.File
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CoroutineDispatcher
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.CoroutineStart
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.MainScope
import kotlinx.coroutines.NonCancellable
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

/** What the page about an update shows */
sealed interface UpdateState {
    val release: Release? get() = null

    /** Nothing, the page closes */
    data object Idle : UpdateState

    data object Asking : UpdateState

    data object Newest : UpdateState

    data class Offer(override val release: Release) : UpdateState

    data class Downloading(override val release: Release, val done: StateFlow<Long>) : UpdateState

    /** The file is there. It is checked, and handed over to Android. */
    data class Preparing(override val release: Release) : UpdateState

    /** The player has to allow the app to install something first, on a page of the system */
    data class Permission(override val release: Release) : UpdateState

    /** Android wants to ask the player. The page has to open this. */
    data class Question(override val release: Release, val intent: Intent) : UpdateState

    /** Android asks, or installs the new version. It ends the app for that. */
    data class Installing(override val release: Release) : UpdateState

    data class Failed(val problem: Problem, override val release: Release?) : UpdateState
}

/** What only Android can do for an update */
interface UpdateInstaller {
    /** Whether this copy of the app is from our downloads. No other can be replaced by one. */
    val isOurs: Boolean

    /** A sentence about what has to end first, or null */
    val obstacle: Int?

    /** Whether the player allows the app to install something */
    val isAllowed: Boolean

    /** How many bytes Android would still give out there. It keeps some of the free ones. */
    fun room(folder: File): Long

    /** The number of the installation that was begun last, unless it was given up */
    val session: Int?

    /** @throws UpdateException if this file must not take the place of the app */
    fun check(file: File)

    /** Hands the file over to Android, whose answers go to [Updater.onStatus]. */
    suspend fun install(file: File)

    /** Does nothing if there is nothing, or once Android has begun to replace the app. */
    fun giveUp()

    fun log(message: String)
}

/**
 * One update, from the question to GitHub up to the installation. It belongs to the process and not
 * to a page, so it goes on while Android takes the page away and makes it anew. Everything here is
 * called on the thread of the app, and nothing changes the installed app before Android has asked
 * the player.
 */
class Updater(
    private val installer: UpdateInstaller,
    private val download: UpdateDownload,
    private val folder: File,
    private val version: String,
    private val scope: CoroutineScope = MainScope(),
    private val background: CoroutineDispatcher = Dispatchers.IO
) {
    private val _state = MutableStateFlow<UpdateState>(UpdateState.Idle)
    val state = _state.asStateFlow()

    /** Whether the player looks at the page */
    val isSeen = MutableStateFlow(false)

    /** Null until something was asked of this object */
    private var job: Job? = null

    /** The newest release, or null if this version is the newest one */
    suspend fun findNewest(withPrereleases: Boolean): Release? {
        val list = step(Problem.NO_ANSWER) { download.list() }
        return step(Problem.BAD_ANSWER) {
            UpdateChecker.findNewest(list, version, withPrereleases)
        }
    }

    /** The same for the start of the app, where nobody asked and a problem is not told */
    suspend fun findAtStart(withPrereleases: Boolean): Release? = try {
        findNewest(withPrereleases)
    } catch (e: UpdateException) {
        installer.log("No answer about a newer version: ${e.problem}, ${e.message}")
        null
    }

    fun ask(withPrereleases: Boolean) = run(UpdateState.Asking, null) {
        val release = findNewest(withPrereleases)
        _state.value = if (release == null) UpdateState.Newest else UpdateState.Offer(release)
    }

    fun offer(release: Release) = run(UpdateState.Offer(release), release) {}

    val isOurs get() = installer.isOurs

    /** Whether the app can replace itself with this release. If not, there is only the page. */
    fun canInstall(release: Release) = installer.isOurs && release.url.isNotEmpty()

    val obstacle get() = installer.obstacle

    /** Fetches and installs a release. What is there from an earlier try is not fetched again. */
    fun start(release: Release) {
        val done = MutableStateFlow(0L)
        run(UpdateState.Downloading(release, done), release) {
            val file = File(folder, release.file)
            if (!canInstall(release) || installer.obstacle != null) {
                _state.value = UpdateState.Offer(release)
                return@run
            }
            step(Problem.NO_SPACE) {
                folder.mkdirs()
                done.value = file.length()
                // Android makes a copy of it
                needRoom(2 * release.size - file.length())
            }
            step(Problem.NO_ANSWER) { download.fetch(release, file, done, isSeen) }

            _state.value = UpdateState.Preparing(release)
            step(Problem.WRONG_FILE) {
                if (!UpdateDownload.isComplete(release, file)) {
                    file.delete()
                    throw UpdateException(Problem.WRONG_FILE, "${release.file} is damaged")
                }
            }
            step(Problem.BAD_PACKAGE) { installer.check(file) }

            if (!installer.isAllowed) {
                _state.value = UpdateState.Permission(release)
            } else if (installer.obstacle != null) {
                // Something can open a game from outside of the app meanwhile
                _state.value = UpdateState.Offer(release)
            } else {
                step(Problem.NOT_INSTALLED) {
                    needRoom(release.size)
                    installer.install(file)
                }
            }
        }
    }

    private fun needRoom(bytes: Long) {
        val room = installer.room(folder)
        if (room < bytes) {
            throw UpdateException(Problem.NO_SPACE, "$room bytes for $bytes")
        }
    }

    /** The player is back from the page of the system. */
    fun goOnIfAllowed() {
        val waiting = state.value as? UpdateState.Permission ?: return
        if (installer.isAllowed) {
            start(waiting.release)
        }
    }

    /**
     * Android made the page anew. If the process is new as well, nothing is going on here: Android
     * 11 ends the app when the player allows it to install something. Then the page waits for that
     * again, and in all other cases the release is offered again.
     */
    fun restore(release: Release, waitedForPermission: Boolean) {
        if (job == null) {
            val state = if (waitedForPermission) {
                UpdateState.Permission(release)
            } else {
                UpdateState.Offer(release)
            }
            run(state, release) {}
        }
    }

    /** What Android says about an installation */
    fun onStatus(session: Int, status: Int, intent: Intent?) {
        val release = state.value.release
        // One that was given up says so, too
        if (session != installer.session || release == null) {
            return
        }
        when (status) {
            PackageInstaller.STATUS_PENDING_USER_ACTION ->
                if (intent != null) {
                    _state.value = UpdateState.Question(release, intent)
                }

            PackageInstaller.STATUS_SUCCESS -> Unit

            PackageInstaller.STATUS_FAILURE_ABORTED -> cancel()

            PackageInstaller.STATUS_FAILURE_STORAGE -> fail(Problem.NO_SPACE, release)

            else -> fail(Problem.NOT_INSTALLED, release)
        }
    }

    /** The question of Android, once, for the page that opens it now. */
    fun takeQuestion(): Intent? {
        val question = state.value as? UpdateState.Question ?: return null
        if (installer.obstacle != null) {
            offer(question.release)
            return null
        }
        _state.value = UpdateState.Installing(question.release)
        return question.intent
    }

    /** Ends everything and removes what is there. Also for the start of the app. */
    fun cancel() = run(UpdateState.Idle, null) {
        withContext(background) { folder.deleteRecursively() }
    }

    private fun fail(problem: Problem, release: Release?) =
        run(UpdateState.Failed(problem, release), release) {}

    /** One thing at a time: what was going on before is stopped and has ended when this begins. */
    private fun run(first: UpdateState, release: Release?, work: suspend () -> Unit) {
        val before = job
        before?.cancel()
        _state.value = first
        job = scope.launch(start = CoroutineStart.UNDISPATCHED) {
            withContext(NonCancellable) {
                before?.join()
                withContext(background) { installer.giveUp() }
            }
            ensureActive()
            try {
                work()
            } catch (e: UpdateException) {
                ensureActive()
                installer.log("The update stopped: ${e.problem}, ${e.message}")
                _state.value = UpdateState.Failed(e.problem, release)
            }
        }
    }

    /** Off the thread of the app. What nobody thought of ends as a sentence and not as a crash. */
    private suspend fun <T> step(problem: Problem, work: suspend () -> T): T =
        withContext(background) {
            try {
                work()
            } catch (e: CancellationException) {
                throw e
            } catch (e: UpdateException) {
                throw e
            } catch (e: Exception) {
                throw UpdateException(problem, e.toString())
            }
        }
}
