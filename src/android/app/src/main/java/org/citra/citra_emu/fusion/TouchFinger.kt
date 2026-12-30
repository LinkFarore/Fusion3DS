// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

package org.citra.citra_emu.fusion

/**
 * The one finger that is on the game's touch screen. All others, on the buttons or beside the
 * screens, neither move its touch nor end it.
 */
class TouchFinger(private val screen: Screen) {
    interface Screen {
        /** Returns whether the touch screen is there. */
        fun press(x: Float, y: Float): Boolean
        fun move(x: Float, y: Float)
        fun release()
    }

    private var id = NONE

    fun down(pointerId: Int, x: Float, y: Float) {
        if (id == NONE && screen.press(x, y)) {
            id = pointerId
        }
    }

    fun move(pointerId: Int, x: Float, y: Float) {
        if (id == pointerId) {
            screen.move(x, y)
        }
    }

    fun up(pointerId: Int) {
        if (id == pointerId) {
            forget()
        }
    }

    /** Ends the touch, whichever finger it is. The same finger has to come down again for another. */
    fun forget() {
        if (id != NONE) {
            id = NONE
            screen.release()
        }
    }

    companion object {
        private const val NONE = -1
    }
}
