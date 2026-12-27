// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

package org.citra.citra_emu.fusion

import android.content.Context
import android.content.res.ColorStateList
import android.graphics.Color
import android.view.ScaleGestureDetector
import android.view.View
import android.widget.TextView
import androidx.appcompat.app.AppCompatActivity
import androidx.core.content.edit
import androidx.core.graphics.ColorUtils
import androidx.core.view.WindowCompat
import androidx.lifecycle.lifecycleScope
import androidx.preference.PreferenceManager
import androidx.recyclerview.widget.GridLayoutManager
import androidx.recyclerview.widget.RecyclerView
import com.google.android.material.navigation.NavigationBarView
import kotlin.math.roundToInt
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import org.citra.citra_emu.R

/** Puts the theme on the home screen, and lays out its tiles. */
object HomeScreen {
    private const val PREF_TILE_SIZE = "HomeTileSize"
    private const val DEFAULT_TILE_SIZE = 116
    private val TILE_SIZES = 76..260

    fun dress(activity: AppCompatActivity, root: View, bar: NavigationBarView, shades: List<View>) {
        val theme = HomeTheme.current(activity)
        val metrics = activity.resources.displayMetrics
        activity.lifecycleScope.launch {
            val picture = withContext(Dispatchers.IO) {
                theme.background(maxOf(metrics.widthPixels, metrics.heightPixels))
            }
            root.background = HomePaint.Background(picture)
        }

        // Lists go on below it, and its names have to stay readable
        val opaque = maxOf(Color.alpha(theme.bar), 0xE6)
        val barColor = ColorUtils.setAlphaComponent(theme.bar, opaque)
        bar.setBackgroundColor(barColor)
        bar.elevation = 0f
        val muted = ColorUtils.setAlphaComponent(theme.barText, 0xB0)
        val colors = ColorStateList(
            arrayOf(intArrayOf(android.R.attr.state_checked), intArrayOf()),
            intArrayOf(theme.barText, muted)
        )
        bar.itemIconTintList = colors
        bar.itemTextColor = colors
        bar.itemActiveIndicatorColor =
            ColorStateList.valueOf(ColorUtils.setAlphaComponent(theme.barText, 0x26))
        HomeTheme.useFont(bar)
        shades.forEach { it.setBackgroundColor(barColor) }
        dressSystemBars(activity)
    }

    /** The pages that lie on the picture of the theme. The others have a plain background. */
    private val ON_PICTURE =
        setOf(R.id.gamesFragment, R.id.searchFragment, R.id.homeSettingsFragment)

    /** The system's signs are dark on a light bar, and the other way round. */
    fun dressSystemBars(activity: AppCompatActivity, page: Int? = null) {
        val theme = HomeTheme.current(activity)
        val dark = if (page == null || page in ON_PICTURE) {
            ColorUtils.calculateLuminance(theme.barText) < 0.4
        } else {
            !theme.dark
        }
        val decor = activity.window.decorView
        val bars = WindowCompat.getInsetsController(activity.window, decor)
        fun apply(value: Boolean) {
            bars.isAppearanceLightStatusBars = value
            bars.isAppearanceLightNavigationBars = value
        }
        apply(dark)
        // A new window takes them from its style once it is there
        decor.post { apply(dark) }
    }

    /** Text that lies on the picture of the theme */
    fun dressText(view: TextView) {
        val theme = HomeTheme.current(view.context)
        view.setTextColor(theme.text)
        view.typeface = HomeTheme.font(view.context)
        val shadow = ColorUtils.setAlphaComponent(theme.textShadow, 0xD8)
        view.setShadowLayer(3.5f * view.resources.displayMetrics.density, 0f, 0f, shadow)
    }

    private fun preferences(context: Context) =
        PreferenceManager.getDefaultSharedPreferences(context)

    fun tileSize(context: Context) = preferences(context)
        .getInt(PREF_TILE_SIZE, DEFAULT_TILE_SIZE).coerceIn(TILE_SIZES)

    /** As many tiles in a row as fit. Two fingers make them bigger and smaller. */
    fun layOut(grid: RecyclerView) {
        val context = grid.context
        val density = context.resources.displayMetrics.density
        val manager = GridLayoutManager(context, 3)
        grid.layoutManager = manager
        HomePanel.attach(grid, HomeTheme.current(context))

        var size = tileSize(context).toFloat()
        fun apply() {
            val width = grid.width - grid.paddingLeft - grid.paddingRight
            if (width > 0) {
                val columns = (width / (size * density)).roundToInt().coerceAtLeast(1)
                if (columns != manager.spanCount) {
                    manager.spanCount = columns
                }
            }
        }
        grid.addOnLayoutChangeListener { _, left, _, right, _, oldLeft, _, oldRight, _ ->
            if (right - left != oldRight - oldLeft) {
                grid.post { apply() }
            }
        }

        val detector = ScaleGestureDetector(
            context,
            object : ScaleGestureDetector.SimpleOnScaleGestureListener() {
                override fun onScale(detector: ScaleGestureDetector): Boolean {
                    size = (size * detector.scaleFactor)
                        .coerceIn(TILE_SIZES.first.toFloat(), TILE_SIZES.last.toFloat())
                    apply()
                    return true
                }

                override fun onScaleEnd(detector: ScaleGestureDetector) {
                    preferences(context).edit { putInt(PREF_TILE_SIZE, size.roundToInt()) }
                }
            }
        )
        grid.addOnItemTouchListener(object : RecyclerView.SimpleOnItemTouchListener() {
            override fun onInterceptTouchEvent(
                view: RecyclerView,
                event: android.view.MotionEvent
            ): Boolean {
                detector.onTouchEvent(event)
                return event.pointerCount > 1
            }

            override fun onTouchEvent(view: RecyclerView, event: android.view.MotionEvent) {
                detector.onTouchEvent(event)
            }
        })
    }
}
