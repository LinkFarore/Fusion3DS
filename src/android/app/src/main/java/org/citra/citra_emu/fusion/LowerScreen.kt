// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

package org.citra.citra_emu.fusion

import org.citra.citra_emu.NativeLibrary

/**
 * The whole lower screen large over the picture: while a button is held, or until it is closed.
 * Only for the main thread.
 */
object LowerScreen {
    private var isHeld = false
    private var isOpen = false

    /** Runs each time it comes or goes. The game's touch has ended then. */
    var onChange: Runnable? = null

    fun hold(isHeld: Boolean) = show(isHeld, isOpen)

    fun toggle() = show(false, !isHeld && !isOpen)

    fun close() = show(false, false)

    private fun show(isHeld: Boolean, isOpen: Boolean) {
        val shown = this.isHeld || this.isOpen
        this.isHeld = isHeld
        this.isOpen = isOpen
        val shows = isHeld || isOpen
        if (shows != shown) {
            NativeLibrary.showLowerScreenLarge(shows)
            onChange?.run()
        }
    }
}
