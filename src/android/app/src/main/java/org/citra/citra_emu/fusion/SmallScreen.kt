// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

package org.citra.citra_emu.fusion

import org.citra.citra_emu.NativeLibrary
import org.citra.citra_emu.features.settings.model.CitraSettings
import org.citra.citra_emu.features.settings.model.StringSetting
import org.citra.citra_emu.features.settings.utils.SettingsFile

/** The small screen of the Overlay layout, which "Edit Layout" moves. */
object SmallScreen {
    /** For the running game only. `place` is a text as in src/fusion/screens/small_screen.h. */
    fun keep(place: String) {
        val settings = CitraSettings.activeSettings
        settings.setBySettingsContext(StringSetting.SMALL_SCREEN_PLACE, place)
        SettingsFile.saveSetting(StringSetting.SMALL_SCREEN_PLACE, settings)
        NativeLibrary.placeSmallScreen(place)
    }

    /** Back to where the settings put it */
    fun reset() {
        val usual = StringSetting.SMALL_SCREEN_PLACE.defaultValue
        if (CitraSettings.activeSettings.get(StringSetting.SMALL_SCREEN_PLACE) != usual) {
            keep(usual)
        }
    }
}
