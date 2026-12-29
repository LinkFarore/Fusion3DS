// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

package org.citra.citra_emu.fusion

import android.content.Context
import android.content.SharedPreferences
import androidx.core.content.edit
import androidx.preference.PreferenceManager
import org.citra.citra_emu.features.settings.model.CitraSettings

/**
 * Which news about releases the player has been shown. Fusion3DS 0.2 showed none and only
 * remembered, so that this version can tell who began with a beta and who with 0.2. Whether the
 * setup was done is in [CitraSettings.PREF_FIRST_APP_LAUNCH]. The desktop has the same rules in
 * src/fusion/news.
 */
object News {
    /** The newest release there is something to tell about */
    private val NEWEST = WhatsNewEntries.releases.first().number

    /** For those who began with a beta, and if what is stored makes no sense */
    private const val BETA = "0.1"

    private val NUMBER = Regex("([0-9]+)\\.([0-9]+)")

    /** Call it at each start, before the setup can end. */
    fun initialize(context: Context) {
        val preferences = PreferenceManager.getDefaultSharedPreferences(context)
        if (!isSetupDone(preferences)) {
            // Nothing is new for who begins now, not even after an older version that was never
            // set up.
            markShown(context)
        } else if (!preferences.contains(CitraSettings.PREF_NEWS_SEEN)) {
            preferences.edit { putString(CitraSettings.PREF_NEWS_SEEN, BETA) }
        }
    }

    /** The newest release whose news the player has seen */
    fun seen(context: Context): String = PreferenceManager.getDefaultSharedPreferences(context)
        .getString(CitraSettings.PREF_NEWS_SEEN, null)?.takeIf { toNumber(it) != null } ?: BETA

    /** Whether the page "What's New" should open by itself */
    fun hasUnseen(context: Context): Boolean =
        isSetupDone(PreferenceManager.getDefaultSharedPreferences(context)) &&
            isNewer(NEWEST, seen(context))

    /** Call it when the player leaves the page. Who goes back to an older version keeps the rest. */
    fun markShown(context: Context) {
        if (isNewer(NEWEST, seen(context))) {
            PreferenceManager.getDefaultSharedPreferences(context)
                .edit { putString(CitraSettings.PREF_NEWS_SEEN, NEWEST) }
        }
    }

    /** 0.10 is newer than 0.9. What is not exactly two numbers is neither newer nor older. */
    fun isNewer(release: String, than: String): Boolean {
        val (major, minor) = toNumber(release) ?: return false
        val (otherMajor, otherMinor) = toNumber(than) ?: return false
        return major > otherMajor || (major == otherMajor && minor > otherMinor)
    }

    private fun toNumber(text: String): Pair<UInt, UInt>? {
        val (major, minor) = NUMBER.matchEntire(text)?.destructured ?: return null
        return Pair(major.toUIntOrNull() ?: return null, minor.toUIntOrNull() ?: return null)
    }

    private fun isSetupDone(preferences: SharedPreferences) =
        !preferences.getBoolean(CitraSettings.PREF_FIRST_APP_LAUNCH, true)
}
