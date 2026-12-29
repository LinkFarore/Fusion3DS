// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

package org.citra.citra_emu.fusion

import android.content.Context
import android.widget.Toast
import androidx.core.content.edit
import androidx.preference.PreferenceManager
import org.citra.citra_emu.NativeLibrary
import org.citra.citra_emu.R
import org.citra.citra_emu.features.settings.model.AbstractSetting
import org.citra.citra_emu.features.settings.model.BooleanSetting
import org.citra.citra_emu.features.settings.model.CitraSettings
import org.citra.citra_emu.features.settings.model.IntSetting
import org.citra.citra_emu.features.settings.utils.SettingsFile

/**
 * Two ready sets of picture settings for all games. Original: games look as on a 3DS. Enhanced: a
 * higher resolution, smoother motion and models, extra light and shadow. They are these six
 * settings and nothing else, the same as in src/fusion/presets of the computer version. Settings
 * that a game has of its own stay as they are.
 */
enum class PictureChoice {
    ORIGINAL,
    ENHANCED,

    /** Any other values. As a choice: leave everything as it is. */
    OWN;

    companion object {
        /** Whether the player is asked when a game runs slowly. On for who chose Enhanced. */
        const val PREF_WATCH_SPEED = "PictureWatchSpeed"

        /** Four times the pixels of a 3DS. A resolution that is higher already stays. */
        private const val ENHANCED_RESOLUTION = 2

        private val switches = listOf(BooleanSetting.SMOOTH_MOTION, BooleanSetting.SMOOTH_MODELS)

        /** 0 is off, 1 is Normal, 2 is Strong. */
        private val strengths =
            listOf(IntSetting.AMBIENT_OCCLUSION, IntSetting.RIM_LIGHT, IntSetting.SUN_SHADOWS)

        /** What is set for all games. Enhanced can have any resolution but 1x. */
        fun current(settings: CitraSettings): PictureChoice {
            val resolution = settings.getGlobalOrDefault(IntSetting.RESOLUTION_FACTOR)
            val on = switches.map { settings.getGlobalOrDefault(it) }
            val strength = strengths.map { settings.getGlobalOrDefault(it) }
            return when {
                resolution == 1 && on.none { it } && strength.all { it == 0 } -> ORIGINAL
                resolution != 1 && on.all { it } && strength.all { it == 1 } -> ENHANCED
                else -> OWN
            }
        }

        /** What is in the settings file of the folder that is chosen, or null without a file. */
        fun inFolder(): PictureChoice? = read()?.let { current(it) }

        private fun read(): CitraSettings? = runCatching {
            CitraSettings().also { SettingsFile.loadGlobalSettings(it) }
        }.getOrNull()

        /** Sets it for all games. If the file cannot be written, nothing changes. */
        fun apply(context: Context, choice: PictureChoice): Boolean {
            if (choice == OWN) {
                return true
            }
            val settings = read()
            if (settings == null) {
                sayNotSaved(context)
                return false
            }
            val changed = set(settings, choice)
            if (changed.isNotEmpty() && !SettingsFile.saveGlobalSettings(changed, settings)) {
                sayNotSaved(context)
                return false
            }
            val active = CitraSettings.activeSettings
            if (active.getAllGlobal().isEmpty()) {
                // The folder was not there when the app began, so nothing has been read yet. A part
                // of the settings alone would pass for all of them, and saving would lose the rest.
                SettingsFile.loadGlobalSettings(active)
            } else {
                changed.forEach { copy(it, settings, active) }
            }
            NativeLibrary.reloadSettings()
            PreferenceManager.getDefaultSharedPreferences(context)
                .edit { putBoolean(PREF_WATCH_SPEED, choice == ENHANCED) }
            return true
        }

        /** Returns the settings that had another value. */
        private fun set(settings: CitraSettings, choice: PictureChoice): List<AbstractSetting<*>> {
            val enhanced = choice == ENHANCED
            val changed = mutableListOf<AbstractSetting<*>>()

            fun <T> put(setting: AbstractSetting<T>, value: T) {
                if (settings.getGlobalOrDefault(setting) != value) {
                    settings.setGlobal(setting, value)
                    changed += setting
                }
            }

            val now = settings.getGlobalOrDefault(IntSetting.RESOLUTION_FACTOR)
            val resolution = when {
                !enhanced -> 1

                // It follows the size of the screen
                now == 0 -> 0

                else -> maxOf(now, ENHANCED_RESOLUTION)
            }
            put(IntSetting.RESOLUTION_FACTOR, resolution)
            switches.forEach { put(it, enhanced) }
            strengths.forEach { put(it, if (enhanced) 1 else 0) }
            if (enhanced) {
                // The light and shadow effects do not work with it. No page of the app shows it, but
                // a folder can bring it along.
                put(IntSetting.ANTIALIASING, 0)
            }
            return changed
        }

        private fun <T> copy(setting: AbstractSetting<T>, from: CitraSettings, to: CitraSettings) =
            to.setGlobal(setting, from.getGlobalOrNull(setting))

        /** Whether one of the five effects is on in the game that `settings` are for */
        fun hasEffects(settings: CitraSettings) =
            switches.any { settings.get(it) } || strengths.any { settings.get(it) != 0 }

        /**
         * Turns the five effects off for the game that runs, and only for it. The resolution stays.
         */
        fun turnOffEffectsForGame(context: Context): Boolean {
            val settings = CitraSettings.activeSettings
            val before = settings.getAllOverrides()
            switches.filter { settings.get(it) }.forEach { settings.setOverride(it, false) }
            strengths.filter { settings.get(it) != 0 }.forEach { settings.setOverride(it, 0) }
            if (!SettingsFile.saveCustomFile(settings)) {
                switches.forEach { settings.setOverride(it, before[it.key] as Boolean?) }
                strengths.forEach { settings.setOverride(it, before[it.key] as Int?) }
                sayNotSaved(context)
                return false
            }
            NativeLibrary.reloadSettings()
            return true
        }

        private fun sayNotSaved(context: Context) =
            Toast.makeText(context, R.string.settings_not_saved, Toast.LENGTH_LONG).show()
    }
}
