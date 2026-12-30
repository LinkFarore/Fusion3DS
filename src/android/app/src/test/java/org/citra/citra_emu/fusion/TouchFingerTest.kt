// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

package org.citra.citra_emu.fusion

import org.junit.Assert.assertEquals
import org.junit.Test

class TouchFingerTest {
    private val done = mutableListOf<String>()
    private val finger = TouchFinger(object : TouchFinger.Screen {
        override fun press(x: Float, y: Float): Boolean {
            val isThere = x < 100
            done += if (isThere) "press $x $y" else "beside"
            return isThere
        }

        override fun move(x: Float, y: Float) {
            done += "move $x $y"
        }

        override fun release() {
            done += "release"
        }
    })

    private fun check(vararg expected: String) {
        assertEquals(expected.toList(), done)
        done.clear()
    }

    @Test
    fun anotherFingerDoesNotEndTheTouch() {
        finger.down(0, 1f, 2f)
        finger.down(1, 200f, 2f)
        finger.move(1, 5f, 5f)
        finger.up(1)
        check("press 1.0 2.0")
        finger.move(0, 3f, 4f)
        finger.up(0)
        check("move 3.0 4.0", "release")
    }

    @Test
    fun theSecondFingerOnTheTouchScreenDoesNothing() {
        finger.down(0, 1f, 2f)
        finger.down(1, 50f, 2f)
        finger.move(1, 51f, 2f)
        check("press 1.0 2.0")
        finger.up(0)
        finger.move(1, 52f, 2f)
        check("release")
        finger.up(1)
        finger.down(1, 53f, 2f)
        check("press 53.0 2.0")
    }

    @Test
    fun besideTheTouchScreenNothingBegins() {
        finger.down(0, 200f, 2f)
        finger.move(0, 5f, 2f)
        finger.up(0)
        check("beside")
    }

    @Test
    fun aForgottenTouchMakesRoomForAnother() {
        finger.down(0, 1f, 2f)
        finger.forget()
        finger.forget()
        finger.move(0, 3f, 4f)
        finger.down(1, 5f, 6f)
        finger.up(0)
        check("press 1.0 2.0", "release", "press 5.0 6.0")
        finger.up(1)
        check("release")
    }
}
