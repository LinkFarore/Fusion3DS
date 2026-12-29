// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

package org.citra.citra_emu.fusion

import android.content.Context
import androidx.core.content.edit
import androidx.preference.PreferenceManager
import org.citra.citra_emu.features.settings.model.CitraSettings

/**
 * Which news about releases the player has been shown. Fusion3DS 0.2 showed none and only
 * remembered, so that later versions can tell who began with a beta and who with 0.2. Whether the
 * setup was done is in [CitraSettings.PREF_FIRST_APP_LAUNCH]. The desktop does the same in
 * src/fusion/news.
 */
object News {
    /** The newest release there is something to tell about */
    private val NEWEST = WhatsNewEntries.releases.first().number

    /** For those who began with a beta */
    private const val BETA = "0.1"

    /** Call it at each start, before the setup can end. */
    fun initialize(context: Context) {
        val preferences = PreferenceManager.getDefaultSharedPreferences(context)
        if (preferences.contains(CitraSettings.PREF_NEWS_SEEN)) {
            return
        }
        val isNew = preferences.getBoolean(CitraSettings.PREF_FIRST_APP_LAUNCH, true)
        preferences.edit { putString(CitraSettings.PREF_NEWS_SEEN, if (isNew) NEWEST else BETA) }
    }
}
