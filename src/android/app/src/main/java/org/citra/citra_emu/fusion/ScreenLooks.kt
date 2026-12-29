// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

package org.citra.citra_emu.fusion

import androidx.annotation.StringRes
import org.citra.citra_emu.R

/** How the finished picture is shown: with a pattern, with other colors, or both. */
object ScreenLooks {
    class Look(val text: String, @StringRes val name: Int, @StringRes val description: Int)

    /**
     * The same as ReadyLooks in src/fusion/gfx/screen_look.h, in the same order.
     * tools/checks/android_settings.py compares the texts.
     */
    val ready = listOf(
        Look("off", R.string.off, R.string.screen_look_description),
        Look(
            "pattern=lcd colors=original",
            R.string.screen_look_lcd,
            R.string.screen_look_lcd_description
        ),
        Look(
            "pattern=panel colors=3ds strength=80 gap=18",
            R.string.screen_look_panel,
            R.string.screen_look_panel_description
        ),
        Look(
            "pattern=none colors=3ds",
            R.string.screen_look_colors,
            R.string.screen_look_colors_description
        ),
        Look(
            "pattern=crt colors=original",
            R.string.screen_look_crt,
            R.string.screen_look_crt_description
        ),
        Look(
            "pattern=sharp colors=original",
            R.string.screen_look_sharp,
            R.string.screen_look_sharp_description
        ),
        Look(
            "pattern=none colors=original sat=130 contrast=108",
            R.string.screen_look_vivid,
            R.string.screen_look_vivid_description
        ),
        Look(
            "pattern=none colors=original sat=0 contrast=110",
            R.string.screen_look_mono,
            R.string.screen_look_mono_description
        )
    )

    /** A look has only letters, digits, "=" and "-", and other characters separate its words. */
    fun clean(text: String): String =
        find(text.map { if (it in ' '..'~') it else ' ' }.joinToString(""))

    /** Whether the graphics driver could not draw a look in the game that runs or ran last. */
    external fun driverFailed(): Boolean

    private external fun find(text: String): String
}
