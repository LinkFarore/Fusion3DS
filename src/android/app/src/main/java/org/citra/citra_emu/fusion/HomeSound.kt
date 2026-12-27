// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

package org.citra.citra_emu.fusion

import android.app.Activity
import android.app.Application
import android.content.Context
import android.media.AudioManager
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.os.SystemClock
import androidx.core.content.edit
import androidx.preference.PreferenceManager
import java.util.concurrent.Executors
import org.citra.citra_emu.features.settings.model.CitraSettings
import org.citra.citra_emu.features.settings.ui.SettingsActivity
import org.citra.citra_emu.ui.main.MainActivity

/** The music and the sounds of the home screen, which each theme has of its own. */
object HomeSound : Application.ActivityLifecycleCallbacks {
    /** The order of Fusion::Launcher::Effect */
    enum class Effect { CURSOR, LAUNCH, OPEN, BACK, SCROLL, FRAME0, FRAME1, FRAME2, WELCOME }

    const val PREF_MUSIC = "HomeMusicVolume"
    const val PREF_EFFECTS = "HomeEffectsVolume"
    const val DEFAULT_MUSIC = 60
    private const val OWN_SOUND_MS = 10_000L
    const val DEFAULT_EFFECTS = 70

    external fun makeStyle(style: String, key: Int): Long
    external fun makeConsole(folder: String): Long
    private external fun use(sounds: Long)
    private external fun playEffect(effect: Int)
    private external fun setVolumes(music: Float, effects: Float)
    private external fun startPlayer()
    private external fun stopPlayer()

    private val maker = Executors.newSingleThreadExecutor()
    private val main = Handler(Looper.getMainLooper())

    /** The pages of the app that can be seen. While one turns into another, there are two. */
    private val started = mutableSetOf<Activity>()

    /** How many pages can be seen, a game among them, and when the last one went away */
    private var visible = 0
    private var leftAt: Long? = null
    private var playing = false
    private var otherMusic = false
    private var loaded: String? = null

    /** Call it once the native code is there. */
    fun initialize(application: Application) = application.registerActivityLifecycleCallbacks(this)

    private fun preferences(context: Context) =
        PreferenceManager.getDefaultSharedPreferences(context)

    fun musicVolume(context: Context) =
        preferences(context).getInt(PREF_MUSIC, DEFAULT_MUSIC).coerceIn(0, 100)

    fun effectsVolume(context: Context) =
        preferences(context).getInt(PREF_EFFECTS, DEFAULT_EFFECTS).coerceIn(0, 100)

    fun changeVolume(context: Context, name: String, percent: Int) {
        preferences(context).edit { putInt(name, percent) }
        if (name == PREF_MUSIC) {
            // Whoever moves the slider wants to hear it
            otherMusic = false
        }
        applyVolumes(context)
    }

    private fun applyVolumes(context: Context) {
        val manager = context.getSystemService(AudioManager::class.java)
        val silent = manager.ringerMode != AudioManager.RINGER_MODE_NORMAL

        // Ears hear steps like these as even
        fun loudness(percent: Int) = if (silent) 0f else (percent / 100f).let { it * it }
        setVolumes(
            if (otherMusic) 0f else loudness(musicVolume(context)),
            loudness(effectsVolume(context))
        )
    }

    fun play(effect: Effect) {
        if (playing) {
            playEffect(effect.ordinal)
        }
    }

    /** Takes the sounds of the chosen theme if they are not there yet. */
    fun refresh(context: Context) {
        val theme = HomeTheme.current(context)
        if (loaded == theme.id) {
            return
        }
        val first = loaded == null
        loaded = theme.id
        maker.execute {
            val sounds = theme.sounds()
            main.post {
                use(sounds)
                if (!first) {
                    play(Effect.WELCOME)
                }
            }
        }
    }

    private fun counts(activity: Activity) =
        (activity is MainActivity || activity is SettingsActivity) &&
            !preferences(activity).getBoolean(CitraSettings.PREF_FIRST_APP_LAUNCH, true)

    private fun start(context: Context) {
        refresh(context)
        if (!playing) {
            playing = true
            applyVolumes(context)
            startPlayer()
        }
    }

    private fun stop() {
        if (playing) {
            playing = false
            stopPlayer()
        }
    }

    /** Someone who listens to something else while the app opens keeps it. */
    private fun lookForOtherMusic(context: Context) {
        // Our own sound can still be on its way out, and a game's as well
        if (leftAt?.let { SystemClock.elapsedRealtime() - it > OWN_SOUND_MS } != false) {
            otherMusic = context.getSystemService(AudioManager::class.java).isMusicActive
        }
    }

    override fun onActivityStarted(activity: Activity) {
        if (visible++ == 0) {
            lookForOtherMusic(activity)
        }
        if (counts(activity)) {
            started += activity
        } else {
            // A game has the speaker to itself
            stop()
        }
    }

    override fun onActivityResumed(activity: Activity) {
        if (activity in started) {
            start(activity)
        }
    }

    override fun onActivityStopped(activity: Activity) {
        if (--visible == 0) {
            leftAt = SystemClock.elapsedRealtime()
        }
        // A new theme makes the page anew, and the music goes on
        val stays = activity.isChangingConfigurations
        if (started.remove(activity) && started.isEmpty() && !stays) {
            stop()
        }
    }

    override fun onActivityCreated(activity: Activity, state: Bundle?) {
        activity.volumeControlStream = AudioManager.STREAM_MUSIC
    }

    override fun onActivityPaused(activity: Activity) = Unit
    override fun onActivitySaveInstanceState(activity: Activity, state: Bundle) = Unit
    override fun onActivityDestroyed(activity: Activity) = Unit
}
