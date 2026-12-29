// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

package org.citra.citra_emu.fusion

import org.citra.citra_emu.NativeLibrary
import org.citra.citra_emu.activities.EmulationActivity

/**
 * The thread of a game asks the player something, such as a text or a permission, and sleeps until
 * the answer comes. The page may be in the background then, Android may take it away and make it
 * anew, and the player may open another game. So the question waits for the page, and is given up as
 * soon as nobody wants the game any more. Otherwise its thread slept forever, and the next game
 * could not start.
 */
object Question {
    private class Open(val run: Int, val show: (EmulationActivity) -> Unit) {
        var isShown = false
        var isAnswered = false
    }

    /** For the thread of a game: the start that it belongs to, see NativeLibrary.prepareRun. */
    val runOfThread = ThreadLocal<Int>()

    private val lock = Object()

    // Guarded by lock. Only one game runs at a time, and only its thread asks.
    private var open: Open? = null

    /**
     * Sleeps until answer() was called. False: the game was closed instead.
     *
     * @param show Asks the player, on the UI thread.
     */
    fun ask(show: (EmulationActivity) -> Unit): Boolean {
        val question = Open(runOfThread.get() ?: NativeLibrary.ANY_RUN, show)
        synchronized(lock) {
            if (!NativeLibrary.isRunWanted(question.run)) {
                return false
            }
            open = question
            NativeLibrary.tellPage()
            while (open === question) {
                lock.wait()
            }
            return question.isAnswered
        }
    }

    /** Only for the UI thread, while the page can show dialogs. */
    fun show(page: EmulationActivity) {
        val question = synchronized(lock) { open } ?: return
        if (!question.isShown) {
            question.isShown = true
            question.show(page)
        }
    }

    /** After a second page has taken over the game. What the first one shows stays there. */
    fun showAgain() {
        synchronized(lock) { open }?.isShown = false
    }

    fun answer() {
        synchronized(lock) {
            open?.isAnswered = true
            open = null
            lock.notifyAll()
        }
    }

    /** After closing a game */
    fun giveUp() {
        synchronized(lock) {
            if (open?.let { NativeLibrary.isRunWanted(it.run) } == false) {
                open = null
                lock.notifyAll()
            }
        }
    }
}
