// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

package org.citra.citra_emu.fusion

import android.content.Context
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.graphics.Color
import android.graphics.Typeface
import android.view.View
import android.view.ViewGroup
import android.widget.TextView
import androidx.annotation.StringRes
import androidx.annotation.StyleRes
import androidx.core.content.edit
import androidx.core.graphics.ColorUtils
import androidx.preference.PreferenceManager
import org.citra.citra_emu.R
import org.json.JSONArray
import org.json.JSONObject

/** A theme of the home screen, the same as those of the desktop version. */
class HomeTheme private constructor(val id: String, private val source: Source) {
    /** Where its colors and pictures come from. */
    interface Source {
        /** How its app pages look */
        val style: Int
        val dark: Boolean

        /** How wide a game's icon is, as a part of the tile */
        val tileIcon: Float

        /** The names are those in theme.json. Buttons have two colors, "button" and "button_end". */
        fun color(name: String): Int

        fun tile(): Bitmap

        /** The picture behind the games, or the one behind a game's page */
        fun background(details: Boolean, side: Int): Bitmap

        /** Takes a moment. The result goes to HomeSound.use(). */
        fun sounds(): Long
    }

    val style get() = source.style
    val dark get() = source.dark
    val tileIcon get() = source.tileIcon

    val bar = source.color("bar")
    val barText = source.color("bar_text")
    val text = source.color("text")
    val textShadow = source.color("text_shadow")
    val accent = source.color("accent")
    val panel = source.color("panel")
    val panelBorder = source.color("panel_border")
    val slot = source.color("slot")
    val cursor = source.color("cursor")
    val cursorGlow = source.color("cursor_glow")
    val button = intArrayOf(source.color("button"), source.color("button_end"))
    val buttonText = source.color("button_text")
    val buttonBorder = source.color("button_border")
    val back = intArrayOf(source.color("back"), source.color("back_end"))
    val backText = source.color("back_text")
    val card = source.color("card")
    val cardText = source.color("card_text")
    val cardMuted = source.color("card_muted")

    /** The square picture that a game's icon lies on. */
    val tile: Bitmap by lazy { source.tile() }

    fun background(side: Int) = source.background(false, side)

    fun details(side: Int) = source.background(true, side)

    fun sounds() = source.sounds()

    /** One that comes with the app */
    private class BuiltIn(
        context: Context,
        private val entry: Entry,
        private val json: JSONObject
    ) : Source {
        private val assets = context.applicationContext.assets
        private val pictures = "$FOLDER/${json.optString("base", entry.id)}"

        override val style get() = entry.style
        override val dark get() = entry.dark
        override val tileIcon = 372f / 576f

        override fun color(name: String): Int {
            val array = json.optJSONArray(name.removeSuffix("_end"))
                ?: return parseColor(json.getString(name))
            return parseColor(array.getString(if (name.endsWith("_end")) 1 else 0))
        }

        override fun tile() = picture("tile.png", "tile_ramp", TILE_SIDE)

        override fun background(details: Boolean, side: Int) = if (details) {
            picture("details.jpg", "details_ramp", side)
        } else {
            picture("home.jpg", "home_ramp", side)
        }

        override fun sounds() = HomeSound.makeStyle(json.optString("sounds"), json.optInt("key"))

        /** Reads a picture about as large as needed. Themes of one color share grey ones. */
        private fun picture(name: String, ramp: String, side: Int): Bitmap {
            val path = "$pictures/$name"
            val options = BitmapFactory.Options().apply { inJustDecodeBounds = true }
            assets.open(path).use { BitmapFactory.decodeStream(it, null, options) }
            val longest = maxOf(options.outWidth, options.outHeight)
            options.inSampleSize = 1
            while (longest / (options.inSampleSize * 2) >= side) {
                options.inSampleSize *= 2
            }
            options.inJustDecodeBounds = false
            options.inMutable = true
            val bitmap = assets.open(path).use { BitmapFactory.decodeStream(it, null, options)!! }
            json.optJSONArray(ramp)?.let { tint(bitmap, it) }
            return bitmap
        }
    }

    companion object {
        const val FOLDER = "launcher_themes"
        const val PREF_THEME = "HomeTheme"

        private const val TILE_SIDE = 576
        const val DEFAULT = "white"

        /** A theme that comes with the app, its name and how the app's other pages go with it. */
        class Entry(
            val id: String,
            @StringRes val title: Int,
            @StyleRes val style: Int,
            val dark: Boolean = false
        )

        /** So many of them, at the start of the list, are plain colors. */
        const val COLORS = 10

        val ENTRIES = listOf(
            Entry("white", R.string.home_theme_white, R.style.Theme_Fusion_White),
            Entry("grey", R.string.home_theme_grey, R.style.Theme_Fusion_Grey),
            Entry("black", R.string.home_theme_black, R.style.Theme_Fusion_Black, true),
            Entry("red", R.string.home_theme_red, R.style.Theme_Fusion_Red),
            Entry("orange", R.string.home_theme_orange, R.style.Theme_Fusion_Orange),
            Entry("yellow", R.string.home_theme_yellow, R.style.Theme_Fusion_Yellow),
            Entry("green", R.string.home_theme_green, R.style.Theme_Fusion_Green),
            Entry("blue", R.string.home_theme_blue, R.style.Theme_Fusion_Blue),
            Entry("violet", R.string.home_theme_violet, R.style.Theme_Fusion_Violet),
            Entry("pink", R.string.home_theme_pink, R.style.Theme_Fusion_Pink),
            Entry("aero", R.string.home_theme_aero, R.style.Theme_Fusion_Aero),
            Entry("vaporwave", R.string.home_theme_vaporwave, R.style.Theme_Fusion_Vaporwave),
            Entry("wood", R.string.home_theme_wood, R.style.Theme_Fusion_Wood),
            Entry("stone", R.string.home_theme_stone, R.style.Theme_Fusion_Stone, true),
            Entry("cybercore", R.string.home_theme_cybercore, R.style.Theme_Fusion_Cybercore, true),
            Entry(
                "metalheart",
                R.string.home_theme_metalheart,
                R.style.Theme_Fusion_Metalheart,
                true
            )
        )

        private var current: HomeTheme? = null

        /** Null if it is gone or cannot be read. */
        fun load(context: Context, id: String): HomeTheme? {
            UserThemes.open(context, id)?.let { return HomeTheme(id, it) }
            val entry = ENTRIES.firstOrNull { it.id == id } ?: return null
            val text = context.assets.open("$FOLDER/$id/theme.json").bufferedReader()
                .use { it.readText() }
            return HomeTheme(id, BuiltIn(context, entry, JSONObject(text)))
        }

        /** The theme that the player chose. */
        fun current(context: Context): HomeTheme {
            val id = PreferenceManager.getDefaultSharedPreferences(context)
                .getString(PREF_THEME, DEFAULT)!!
            current?.takeIf { it.id == id }?.let { return it }
            val theme = load(context, id) ?: load(context, DEFAULT)!!
            current = theme
            return theme
        }

        fun choose(context: Context, id: String) {
            PreferenceManager.getDefaultSharedPreferences(context).edit {
                putString(PREF_THEME, id)
            }
        }

        private var typeface: Typeface? = null

        fun font(context: Context): Typeface = typeface
            ?: Typeface.createFromAsset(context.assets, "$FOLDER/fonts/Nunito-Bold.ttf")
                .also { typeface = it }

        /** Gives a page the letters of the home screen. */
        fun useFont(view: View) {
            when (view) {
                is TextView -> view.typeface = font(view.context)
                is ViewGroup -> (0 until view.childCount).forEach { useFont(view.getChildAt(it)) }
            }
        }

        /** Alpha comes last in the themes, and first in Android. */
        private fun parseColor(text: String): Int {
            val number = text.drop(1).toLong(16)
            return if (text.length == 9) {
                ((number shr 8) or ((number and 0xFF) shl 24)).toInt()
            } else {
                (number or 0xFF000000).toInt()
            }
        }

        /** Colors a grey picture: each grey value has its place on the ramp. */
        private fun tint(bitmap: Bitmap, ramp: JSONArray) {
            val places = List(ramp.length()) { ramp.getJSONArray(it) }
            val table = IntArray(256) { value ->
                val at = value / 255.0
                val next = (1 until places.size - 1).firstOrNull { at <= places[it].getDouble(1) }
                    ?: (places.size - 1)
                val from = places[next - 1]
                val to = places[next]
                val length = to.getDouble(1) - from.getDouble(1)
                val part = if (length <= 0) 0.0 else (at - from.getDouble(1)) / length
                ColorUtils.blendARGB(
                    parseColor(from.getString(0)),
                    parseColor(to.getString(0)),
                    part.coerceIn(0.0, 1.0).toFloat()
                )
            }
            val row = IntArray(bitmap.width)
            for (y in 0 until bitmap.height) {
                bitmap.getPixels(row, 0, row.size, 0, y, row.size, 1)
                for (x in row.indices) {
                    val pixel = row[x]
                    row[x] = (pixel and 0xFF000000.toInt()) or
                        (table[Color.green(pixel)] and 0x00FFFFFF)
                }
                bitmap.setPixels(row, 0, row.size, 0, y, row.size, 1)
            }
        }
    }
}
