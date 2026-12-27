// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

package org.citra.citra_emu.fusion

import android.content.res.ColorStateList
import android.graphics.drawable.GradientDrawable
import android.graphics.drawable.InsetDrawable
import android.view.View
import android.view.ViewGroup
import android.widget.FrameLayout
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.TextView
import androidx.appcompat.app.AppCompatActivity
import androidx.constraintlayout.widget.ConstraintLayout
import androidx.core.graphics.ColorUtils
import androidx.core.view.WindowCompat
import androidx.core.view.doOnLayout
import androidx.core.view.updateLayoutParams
import androidx.lifecycle.lifecycleScope
import com.google.android.material.bottomsheet.BottomSheetDialog
import com.google.android.material.button.MaterialButton
import kotlin.math.roundToInt
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import org.citra.citra_emu.R

/** Makes the sheet of a game into a page in the look of the home screen's theme. */
object GamePage {
    fun dress(activity: AppCompatActivity, dialog: BottomSheetDialog, page: View) {
        val theme = HomeTheme.current(activity)
        val metrics = activity.resources.displayMetrics
        val density = metrics.density
        val sheet = dialog.findViewById<FrameLayout>(
            com.google.android.material.R.id.design_bottom_sheet
        )!!

        // The whole screen, also where it is wider than sheets are
        dialog.behavior.maxWidth = ViewGroup.LayoutParams.MATCH_PARENT
        sheet.updateLayoutParams { height = ViewGroup.LayoutParams.MATCH_PARENT }
        sheet.backgroundTintList = null
        activity.lifecycleScope.launch {
            val picture = withContext(Dispatchers.IO) {
                theme.details(maxOf(metrics.widthPixels, metrics.heightPixels))
            }
            // Material puts its own background there when it lays the sheet out
            sheet.doOnLayout { it.background = HomePaint.Background(picture) }
        }
        dialog.window?.let {
            val dark = ColorUtils.calculateLuminance(theme.text) < 0.4
            WindowCompat.getInsetsController(it, it.decorView).apply {
                isAppearanceLightStatusBars = dark
                isAppearanceLightNavigationBars = dark
            }
        }

        page.findViewById<ImageView>(R.id.game_page_frame).setImageBitmap(theme.tile)
        page.findViewById<View>(R.id.game_icon).updateLayoutParams<ConstraintLayout.LayoutParams> {
            matchConstraintPercentWidth = theme.tileIcon
        }
        layOut(page, metrics.widthPixels / density, metrics.heightPixels / density, density)

        HomeTheme.useFont(page)
        page.findViewById<TextView>(R.id.about_game_title).apply {
            setTextColor(theme.cardText)
            background = GradientDrawable().apply {
                cornerRadius = 18 * density
                setColor(theme.card)
            }
        }
        val card = page.findViewById<LinearLayout>(R.id.game_page_card)
        card.background = GradientDrawable().apply {
            cornerRadius = 20 * density
            setColor(theme.card)
            setStroke(density.roundToInt().coerceAtLeast(1), theme.panelBorder)
        }
        for (i in 0 until card.childCount) {
            (card.getChildAt(i) as? TextView)?.setTextColor(theme.cardText)
        }
        listOf(R.id.about_game_id, R.id.about_game_filetype, R.id.about_game_filename).forEach {
            page.findViewById<TextView>(it).setTextColor(theme.cardMuted)
        }

        val play = page.findViewById<MaterialButton>(R.id.about_game_play)
        paint(play, theme.button, theme.buttonText, theme.buttonBorder, 30 * density)
        val others = listOf(
            R.id.game_page_back,
            R.id.menu_button_open,
            R.id.menu_button_uninstall,
            R.id.game_shortcut
        )
        others.forEach {
            val button = page.findViewById<MaterialButton>(it)
            paint(button, theme.back, theme.backText, theme.panelBorder, 28 * density)
        }
        val options = page.findViewById<ViewGroup>(R.id.game_page_options)
        for (i in 0 until options.childCount) {
            val button = options.getChildAt(i) as MaterialButton
            paint(button, theme.back, theme.backText, theme.panelBorder, 20 * density)
        }

        page.findViewById<View>(R.id.game_page_back).setOnClickListener { dialog.cancel() }
        dialog.setOnCancelListener { HomeSound.play(HomeSound.Effect.BACK) }
        HomeSound.play(HomeSound.Effect.OPEN)
    }

    private fun paint(
        button: MaterialButton,
        colors: IntArray,
        text: Int,
        border: Int,
        radius: Float
    ) {
        val density = button.resources.displayMetrics.density
        button.backgroundTintList = null
        // The room above and below that Material keeps for fingers stays free
        val picture = HomePaint.button(colors, border, radius, density)
        val room = if (button.layoutParams.height > 0) 0 else (4 * density).roundToInt()
        button.background = InsetDrawable(picture, 0, room, 0, room)
        button.setTextColor(text)
        button.iconTint = ColorStateList.valueOf(text)
        button.stateListAnimator = null
        HomePaint.showFocus(button, HomeTheme.current(button.context).cursor)
    }

    /** Side by side on wide screens, and one below the other on high ones */
    private fun layOut(page: View, width: Float, height: Float, density: Float) {
        val columns = page.findViewById<LinearLayout>(R.id.game_page_columns)
        val left = page.findViewById<View>(R.id.game_page_left)
        val card = page.findViewById<View>(R.id.game_page_card)
        val wide = width > height && width >= 560
        // Launch has to be in sight at once
        val side = if (wide) {
            (height - 250).coerceIn(96f, 260f)
        } else {
            (height * 0.27f).coerceIn(120f, 260f)
        }
        page.findViewById<View>(R.id.game_page_tile).updateLayoutParams {
            this.width = (side * density).roundToInt()
            this.height = this.width
        }
        if (wide) {
            columns.orientation = LinearLayout.HORIZONTAL
            left.updateLayoutParams<LinearLayout.LayoutParams> {
                this.width = 0
                weight = 0.42f
            }
            card.updateLayoutParams<LinearLayout.LayoutParams> {
                this.width = 0
                weight = 0.58f
                topMargin = 0
                marginStart = (20 * density).roundToInt()
            }
        } else if (width > 640) {
            val room = ((width - 600) / 2 * density).roundToInt()
            columns.setPadding(room, columns.paddingTop, room, columns.paddingBottom)
        }
    }
}
