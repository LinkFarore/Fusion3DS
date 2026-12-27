// Copyright 2023-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

package org.citra.citra_emu.utils

import android.content.Context
import android.graphics.Color
import androidx.annotation.ColorInt
import androidx.appcompat.app.AppCompatActivity
import androidx.appcompat.app.AppCompatDelegate
import androidx.core.view.WindowCompat
import kotlin.math.roundToInt
import org.citra.citra_emu.fusion.HomeTheme
import org.citra.citra_emu.ui.main.ThemeProvider

object ThemeUtil {
    const val SYSTEM_BAR_ALPHA = 0.9f

    /** Fusion3DS: every page has the colors that go with the theme of the home screen. */
    fun setTheme(activity: AppCompatActivity) {
        val theme = HomeTheme.current(activity)
        activity.setTheme(theme.style)
        WindowCompat.getInsetsController(activity.window, activity.window.decorView).apply {
            isAppearanceLightStatusBars = !theme.dark
            isAppearanceLightNavigationBars = !theme.dark
        }
    }

    /** Before a page is made, or Android makes it twice. */
    fun applyNightMode(context: Context) = AppCompatDelegate.setDefaultNightMode(
        if (HomeTheme.current(context).dark) {
            AppCompatDelegate.MODE_NIGHT_YES
        } else {
            AppCompatDelegate.MODE_NIGHT_NO
        }
    )

    fun setCorrectTheme(activity: AppCompatActivity) {
        val currentTheme = (activity as ThemeProvider).themeId
        setTheme(activity)
        if (currentTheme != (activity as ThemeProvider).themeId) {
            activity.recreate()
        }
    }

    @ColorInt
    fun getColorWithOpacity(@ColorInt color: Int, alphaFactor: Float): Int = Color.argb(
        (alphaFactor * Color.alpha(color)).roundToInt(),
        Color.red(color),
        Color.green(color),
        Color.blue(color)
    )
}
