// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

package org.citra.citra_emu.fusion

import android.os.Handler
import android.os.Looper
import android.view.Gravity
import android.widget.Toast
import androidx.coordinatorlayout.widget.CoordinatorLayout
import androidx.core.content.edit
import androidx.preference.PreferenceManager
import com.google.android.material.snackbar.BaseTransientBottomBar
import com.google.android.material.snackbar.Snackbar
import org.citra.citra_emu.R
import org.citra.citra_emu.features.settings.model.CitraSettings

/**
 * Notices that a game stays slow with the effects of "Enhanced", and offers to turn them off for
 * this game. Only who chose Enhanced is asked: once for each start, and twice for each game. What
 * a slow game is, is decided in src/fusion/presets/slow_game.h.
 *
 * `runInFront` gives the number of the game's start while the game can be seen and goes on, and 0 while
 * it is paused, loads, or something lies over it.
 */
class SlowGameWatch(
    private val page: CoordinatorLayout,
    private val runInFront: () -> Int
) {
    private val handler = Handler(Looper.getMainLooper())
    private val preferences = PreferenceManager.getDefaultSharedPreferences(page.context)
    private var lastRun = 0
    private var message: Snackbar? = null

    private val everySecond = object : Runnable {
        override fun run() {
            look()
            handler.postDelayed(this, INTERVAL)
        }
    }

    init {
        handler.post(everySecond)
    }

    /** Call it when the page goes away. */
    fun stop() {
        handler.removeCallbacks(everySecond)
        message?.dismiss()
        message = null
    }

    /** The player loads a save state, which is like a start. */
    external fun restart()

    private external fun check(run: Int, skip: Boolean): Int

    private fun look() {
        val now = runInFront()
        if (now != 0) {
            lastRun = now
        }
        if (lastRun == 0) {
            return
        }
        val speed = check(lastRun, now == 0 || !isWanted() || RecompileWorker.isRunning)
        if (speed != 0) {
            ask(speed)
        }
    }

    private fun isWanted(): Boolean {
        val settings = CitraSettings.activeSettings
        return settings.isPerApp() &&
            preferences.getBoolean(PictureChoice.PREF_WATCH_SPEED, false) &&
            PictureChoice.hasEffects(settings)
    }

    private fun ask(speed: Int) {
        val key = PREF_ASKED + CitraSettings.activeSettings.gameId
        val asked = preferences.getInt(key, 0)
        if (asked >= AT_MOST) {
            return
        }
        preferences.edit { putInt(key, asked + 1) }

        val context = page.context
        message = Snackbar.make(page, context.getString(R.string.slow_game, speed), DURATION)
            .setTextMaxLines(LINES)
            .setAction(R.string.slow_game_turn_off) {
                if (PictureChoice.turnOffEffectsForGame(context)) {
                    Toast.makeText(context, R.string.slow_game_done, Toast.LENGTH_SHORT).show()
                }
            }
            .apply {
                // The touch buttons are at the bottom
                animationMode = BaseTransientBottomBar.ANIMATION_MODE_FADE
                (view.layoutParams as CoordinatorLayout.LayoutParams).gravity =
                    Gravity.TOP or Gravity.CENTER_HORIZONTAL
                show()
            }
    }

    private companion object {
        /** How often this game was asked about, with the number of the game behind it */
        const val PREF_ASKED = "PictureSlowShown_"
        const val AT_MOST = 2

        /** Milliseconds */
        const val INTERVAL = 1000L
        const val DURATION = 15000

        /** For large letters */
        const val LINES = 8
    }
}
