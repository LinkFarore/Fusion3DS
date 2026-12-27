// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

package org.citra.citra_emu.fusion

import android.content.res.ColorStateList
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.ColorFilter
import android.graphics.Paint
import android.graphics.Path
import android.graphics.PixelFormat
import android.graphics.Rect
import android.graphics.RectF
import android.graphics.drawable.Drawable
import android.graphics.drawable.GradientDrawable
import android.graphics.drawable.LayerDrawable
import android.graphics.drawable.RippleDrawable
import android.view.View
import androidx.core.graphics.ColorUtils
import androidx.core.graphics.createBitmap
import kotlin.math.roundToInt

/** What the home screen, a game's page and the small pictures of the themes are painted with. */
object HomePaint {
    /** Fills its area without changing the picture's shape. */
    class Background(private val bitmap: Bitmap) : Drawable() {
        private val paint = Paint(Paint.FILTER_BITMAP_FLAG)
        private val part = Rect()

        override fun draw(canvas: Canvas) {
            val scale = maxOf(
                bounds.width().toFloat() / bitmap.width,
                bounds.height().toFloat() / bitmap.height
            )
            if (scale <= 0f) {
                return
            }
            val width = (bounds.width() / scale).roundToInt()
            val height = (bounds.height() / scale).roundToInt()
            val left = (bitmap.width - width) / 2
            val top = (bitmap.height - height) / 2
            part.set(left, top, left + width, top + height)
            canvas.drawBitmap(bitmap, part, bounds, paint)
        }

        override fun setAlpha(alpha: Int) {
            paint.alpha = alpha
        }

        override fun setColorFilter(filter: ColorFilter?) {
            paint.colorFilter = filter
        }

        @Deprecated("Deprecated in Java")
        override fun getOpacity() = PixelFormat.OPAQUE
    }

    private val paint = ThreadLocal.withInitial { Paint(Paint.ANTI_ALIAS_FLAG) }

    /** The surface that the tiles lie on */
    fun panel(canvas: Canvas, area: RectF, radius: Float, theme: HomeTheme, border: Float) {
        val paint = paint.get()!!
        paint.style = Paint.Style.FILL
        paint.color = theme.panel
        canvas.drawRoundRect(area, radius, radius, paint)
        paint.style = Paint.Style.STROKE
        paint.strokeWidth = border
        paint.color = theme.panelBorder
        canvas.drawRoundRect(area, radius, radius, paint)
    }

    /** A place without a game */
    fun slot(canvas: Canvas, tile: RectF, theme: HomeTheme) {
        val paint = paint.get()!!
        paint.style = Paint.Style.FILL
        paint.color = theme.slot
        val inset = tile.width() * 0.07f
        val radius = tile.width() * 0.16f
        canvas.drawRoundRect(
            tile.left + inset,
            tile.top + inset,
            tile.right - inset,
            tile.bottom - inset,
            radius,
            radius,
            paint
        )
    }

    /** The four glowing corners around the chosen tile, like Draw::Cursor of the desktop version */
    fun cursor(canvas: Canvas, area: RectF, theme: HomeTheme, glow: Float) {
        val radius = area.width() * 0.19f
        val straight = area.width() * 0.085f
        val path = Path()
        for (corner in 0 until 4) {
            val atLeft = corner == 0 || corner == 3
            val x = if (atLeft) area.left else area.right
            val y = if (corner < 2) area.top else area.bottom
            val dx = if (atLeft) 1 else -1
            val dy = if (corner < 2) 1 else -1
            path.moveTo(x, y + dy * (radius + straight))
            path.lineTo(x, y + dy * radius)
            path.quadTo(x, y, x + dx * radius, y)
            path.lineTo(x + dx * (radius + straight), y)
        }
        val paint = Paint(Paint.ANTI_ALIAS_FLAG)
        paint.style = Paint.Style.STROKE
        paint.strokeCap = Paint.Cap.ROUND
        paint.strokeJoin = Paint.Join.ROUND
        val thickness = area.width() * 0.045f
        fun stroke(color: Int, width: Float, alpha: Float) {
            paint.color = ColorUtils.setAlphaComponent(
                color,
                (Color.alpha(color) * alpha).roundToInt()
            )
            paint.strokeWidth = width
            canvas.drawPath(path, paint)
        }
        stroke(theme.cursorGlow, thickness * 3.6f, 0.10f + 0.12f * glow)
        stroke(theme.cursorGlow, thickness * 2.7f, 0.16f + 0.16f * glow)
        stroke(theme.cursorGlow, thickness * 1.8f, 0.90f)
        stroke(theme.cursor, thickness, 1f)
    }

    /** How a theme looks, for the list of themes */
    fun preview(theme: HomeTheme, width: Int, height: Int): Bitmap {
        val bitmap = createBitmap(width, height)
        val canvas = Canvas(bitmap)
        Background(theme.background(maxOf(width, height))).apply {
            setBounds(0, 0, width, height)
            draw(canvas)
        }
        val w = width.toFloat()
        val h = height.toFloat()
        val panel = RectF(w * 0.05f, h * 0.09f, w * 1.1f, h * 0.91f)
        panel(canvas, panel, h * 0.08f, theme, h * 0.01f)
        val step = (panel.height() - h * 0.06f) / 2
        val columns = (w / step).toInt() + 1
        val picture = Paint(Paint.FILTER_BITMAP_FLAG)
        for (i in 0 until columns * 2) {
            val left = panel.left + h * 0.04f + i % columns * step
            val top = panel.top + h * 0.03f + i / columns * step
            val tile = RectF(left, top, left + step, top + step)
            if (i < 2 || i == columns) {
                canvas.drawBitmap(theme.tile, null, tile, picture)
            } else {
                slot(canvas, tile, theme)
            }
            if (i == 0) {
                val inset = step * 0.05f
                cursor(canvas, tile.apply { inset(inset, inset) }, theme, 1f)
            }
        }
        return bitmap
    }

    /** A button with light on its upper half */
    fun button(colors: IntArray, border: Int, radius: Float, borderWidth: Float): Drawable {
        val body = GradientDrawable(GradientDrawable.Orientation.TOP_BOTTOM, colors).apply {
            cornerRadius = radius
            setStroke(borderWidth.roundToInt().coerceAtLeast(1), border)
        }
        val gloss = GradientDrawable(
            GradientDrawable.Orientation.TOP_BOTTOM,
            intArrayOf(0x36FFFFFF, 0x08FFFFFF, 0, 0)
        ).apply { cornerRadius = radius }
        val mask = GradientDrawable().apply {
            cornerRadius = radius
            setColor(Color.WHITE)
        }
        val light = ColorUtils.calculateLuminance(ColorUtils.setAlphaComponent(colors[0], 255))
        val ripple = if (light > 0.5) 0x30000000 else 0x50FFFFFF
        return RippleDrawable(
            ColorStateList.valueOf(ripple),
            LayerDrawable(arrayOf(body, gloss)),
            mask
        )
    }

    /** A controller has no finger to show where it is. */
    fun showFocus(view: View, color: Int) {
        val density = view.resources.displayMetrics.density
        val ring = GradientDrawable().apply {
            cornerRadius = 24 * density
            setStroke((3 * density).roundToInt(), color)
        }
        view.setOnFocusChangeListener { _, focused ->
            view.foreground = if (focused) ring else null
        }
    }
}
