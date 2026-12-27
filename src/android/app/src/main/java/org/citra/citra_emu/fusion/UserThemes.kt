// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

package org.citra.citra_emu.fusion

import android.content.Context
import android.graphics.Bitmap
import android.graphics.BitmapShader
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.LinearGradient
import android.graphics.Matrix
import android.graphics.Paint
import android.graphics.RectF
import android.graphics.Shader
import android.net.Uri
import androidx.core.graphics.ColorUtils
import androidx.core.graphics.createBitmap
import androidx.core.graphics.scale
import java.io.File
import java.io.IOException
import org.json.JSONException
import org.json.JSONObject

/** The themes that a player brings from a 3DS, unpacked into the app's own files. */
object UserThemes {
    class Entry(val id: String, val name: String, val author: String)

    class ImportResult(
        val added: List<String>,
        val alreadyThere: Int,
        val encrypted: Int,
        val unreadable: Int
    )

    private const val PREFIX = "user/"
    private const val BODY = "body_LZ.bin"
    private const val MUSIC = "bgm.bcstm"
    private const val INFO = "info.json"

    // The picture of a tile, its frame and the room around it for a shadow
    private const val TILE = 576
    private const val MARGIN = 24f

    private external fun read(folder: String): Array<IntArray?>?
    private external fun unpack(path: String, to: String): Array<String>?

    private fun folder(context: Context) = File(context.filesDir, "themes")

    fun list(context: Context): List<Entry> = folder(context).listFiles().orEmpty()
        .filter { File(it, BODY).exists() }
        .map { folder ->
            val info = try {
                JSONObject(File(folder, INFO).readText())
            } catch (_: IOException) {
                JSONObject()
            } catch (_: JSONException) {
                JSONObject()
            }
            Entry(
                PREFIX + folder.name,
                info.optString("name", folder.name),
                info.optString("author")
            )
        }
        .sortedBy { it.name.lowercase() }

    fun delete(context: Context, id: String) {
        if (id.startsWith(PREFIX)) {
            File(folder(context), id.removePrefix(PREFIX)).deleteRecursively()
        }
    }

    /** Takes a moment for each file. */
    fun import(context: Context, files: List<Uri>): ImportResult {
        val added = mutableListOf<String>()
        var alreadyThere = 0
        var encrypted = 0
        var unreadable = 0
        val work = File(context.cacheDir, "theme-import")
        for (uri in files) {
            work.deleteRecursively()
            try {
                val unpacked = File(work, "themes").apply { mkdirs() }
                // The kind of the file goes by its name
                val name = displayName(context, uri).replace(Regex("[^\\w. -]"), "_").takeLast(80)
                val copy = File(work, name.ifBlank { "theme.zip" })
                context.contentResolver.openInputStream(uri)?.use { from ->
                    copy.outputStream().use { from.copyTo(it) }
                }
                val names = unpack(copy.path, unpacked.path)
                if (names == null) {
                    encrypted++
                    continue
                }
                if (names.isEmpty()) {
                    unreadable++
                }
                for (i in names.indices step 2) {
                    val theme = File(unpacked, "${i / 2}")
                    if (list(context).any { same(File(folder(context), folderOf(it)), theme) }) {
                        alreadyThere++
                    } else {
                        added += keep(context, theme, names[i], names[i + 1])
                    }
                }
            } catch (_: IOException) {
                unreadable++
            } catch (_: SecurityException) {
                unreadable++
            }
        }
        work.deleteRecursively()
        return ImportResult(added, alreadyThere, encrypted, unreadable)
    }

    private fun folderOf(entry: Entry) = entry.id.removePrefix(PREFIX)

    private fun displayName(context: Context, uri: Uri): String {
        context.contentResolver.query(
            uri,
            arrayOf(android.provider.OpenableColumns.DISPLAY_NAME),
            null,
            null,
            null
        )?.use {
            if (it.moveToFirst()) {
                return it.getString(0).orEmpty()
            }
        }
        return uri.lastPathSegment.orEmpty()
    }

    private fun same(a: File, b: File) = listOf(BODY, MUSIC).all { name ->
        val x = File(a, name)
        val y = File(b, name)
        when {
            x.length() != y.length() -> false
            x.length() == 0L -> true
            else -> x.readBytes().contentEquals(y.readBytes())
        }
    }

    private fun keep(context: Context, theme: File, name: String, author: String): String {
        val base = name.replace(Regex("[^\\p{L}\\p{N}_ -]"), "_").trim().take(60).trim()
            .ifEmpty { "Theme" }
        val target = generateSequence(1) { it + 1 }
            .map { File(folder(context), if (it == 1) base else "$base $it") }
            .first { !it.exists() }
        val info = JSONObject().put("name", name.ifBlank { base }).put("author", author)
        File(theme, INFO).writeText(info.toString())
        target.parentFile!!.mkdirs()
        if (!theme.renameTo(target)) {
            throw IOException("Could not keep $target")
        }
        return PREFIX + target.name
    }

    /** Null if there is no such theme. */
    fun open(context: Context, id: String): HomeTheme.Source? {
        if (!id.startsWith(PREFIX)) {
            return null
        }
        val folder = File(folder(context), id.removePrefix(PREFIX))
        return if (File(folder, BODY).exists()) {
            read(folder.path)?.let {
                Theme(folder, it)
            }
        } else {
            null
        }
    }

    private class Theme(private val folder: File, private val data: Array<IntArray?>) :
        HomeTheme.Source {
        private val colors = NAMES.zip(data[0]!!.toList()).toMap()

        override val dark = ColorUtils.calculateLuminance(color("card")) < 0.3

        /** Of the app's own themes, the one with the most similar colors */
        override val style: Int = HomeTheme.ENTRIES.filter {
            it.dark == dark
        }.take(HomeTheme.COLORS)
            .minBy { distance(it.id, color("cursor")) }.style

        override val tileIcon = 48f / 72f * (TILE - 2 * MARGIN) / TILE

        override fun color(name: String) = colors.getValue(name)

        override fun tile(): Bitmap {
            val bitmap = createBitmap(TILE, TILE)
            val canvas = Canvas(bitmap)
            val paint = Paint(Paint.ANTI_ALIAS_FLAG or Paint.FILTER_BITMAP_FLAG)
            val frame = RectF(MARGIN, MARGIN, TILE - MARGIN, TILE - MARGIN)
            val radius = frame.width() * 14 / 72
            paint.color = Color.argb(9, 0, 0, 0)
            for (i in 18 downTo 2 step 2) {
                val shadow = RectF(frame).apply { inset(-i.toFloat(), -i.toFloat()) }
                shadow.offset(0f, 5.5f)
                canvas.drawRoundRect(shadow, radius + i, radius + i, paint)
            }
            paint.color = Color.WHITE
            val half = data[2]?.let { picture(it) }
            if (half != null) {
                drawHalf(canvas, frame, radius, half, paint)
            } else {
                drawColors(canvas, frame, radius, paint)
            }
            return bitmap
        }

        /** The console keeps the right half, the left one is its mirror picture. */
        private fun drawHalf(
            canvas: Canvas,
            frame: RectF,
            radius: Float,
            half: Bitmap,
            paint: Paint
        ) {
            val whole = createBitmap(half.width * 2, half.height)
            Canvas(whole).apply {
                drawBitmap(half, half.width.toFloat(), 0f, null)
                scale(-1f, 1f)
                drawBitmap(half, -half.width.toFloat(), 0f, null)
            }
            val large = whole.scale(frame.width().toInt(), frame.height().toInt())
            paint.shader = BitmapShader(large, Shader.TileMode.CLAMP, Shader.TileMode.CLAMP).apply {
                setLocalMatrix(Matrix().apply { setTranslate(frame.left, frame.top) })
            }
            canvas.drawRoundRect(frame, radius, radius, paint)
        }

        private fun drawColors(canvas: Canvas, frame: RectF, radius: Float, paint: Paint) {
            val dark = color("file_dark")
            val main = color("file")
            val light = color("file_light")
            paint.shader = LinearGradient(
                0f,
                frame.top,
                0f,
                frame.bottom,
                intArrayOf(light, ColorUtils.blendARGB(light, main, 0.6f), main),
                floatArrayOf(0f, 0.45f, 1f),
                Shader.TileMode.CLAMP
            )
            canvas.drawRoundRect(frame, radius, radius, paint)
            paint.shader = null
            paint.style = Paint.Style.STROKE
            paint.strokeWidth = 5f
            paint.color = ColorUtils.blendARGB(main, dark, 0.7f)
            canvas.drawRoundRect(frame, radius, radius, paint)
            paint.style = Paint.Style.FILL
            val hole = RectF(frame).apply { inset(width() * 10.5f / 72, height() * 10.5f / 72) }
            paint.shader = LinearGradient(
                0f,
                hole.top,
                0f,
                hole.bottom,
                ColorUtils.blendARGB(main, dark, 0.75f),
                ColorUtils.blendARGB(main, dark, 0.35f),
                Shader.TileMode.CLAMP
            )
            canvas.drawRoundRect(hole, radius * 0.45f, radius * 0.45f, paint)
        }

        override fun background(details: Boolean, side: Int): Bitmap {
            data[1]?.let { pixels ->
                val small = picture(pixels)
                // In two steps, which hides the pixels of the small screen better
                val middle = small.scale(small.width * 2, small.height * 2)
                val factor = side.coerceAtMost(1600).toFloat() / middle.height
                return if (factor <= 1f) {
                    middle
                } else {
                    middle.scale((middle.width * factor).toInt(), (middle.height * factor).toInt())
                }
            }
            val bitmap = createBitmap(16, side.coerceAtMost(1024))
            val paint = Paint()
            paint.shader = LinearGradient(
                0f,
                0f,
                0f,
                bitmap.height.toFloat(),
                color("above"),
                color("below"),
                Shader.TileMode.CLAMP
            )
            Canvas(bitmap).drawPaint(paint)
            return bitmap
        }

        override fun sounds() = HomeSound.makeConsole(folder.path)

        private fun picture(data: IntArray) =
            Bitmap.createBitmap(data, 2, data[0], data[0], data[1], Bitmap.Config.ARGB_8888)
    }

    /** The order of fusion_themes.cpp */
    private val NAMES = listOf(
        "panel", "panel_border", "slot", "bar", "bar_text", "text", "text_shadow",
        "cursor", "cursor_glow", "button", "button_end", "button_text", "button_border",
        "back", "back_end", "back_text", "card", "card_text", "card_muted", "accent",
        "above", "below", "file_dark", "file", "file_light"
    )

    /** How far a color's hue is from that of one of the plain themes. */
    private fun distance(id: String, color: Int): Float {
        val hsv = FloatArray(3).also { Color.colorToHSV(color, it) }
        val hue = when (id) {
            "red" -> 0f
            "orange" -> 28f
            "yellow" -> 50f
            "green" -> 125f
            "blue" -> 210f
            "violet" -> 270f
            "pink" -> 330f
            else -> return if (hsv[1] < 0.2f) 0f else 90f
        }
        val away = kotlin.math.abs(hsv[0] - hue)
        return minOf(away, 360 - away) + if (hsv[1] < 0.2f) 180 else 0
    }
}
