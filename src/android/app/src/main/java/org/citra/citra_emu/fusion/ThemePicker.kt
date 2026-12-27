// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

package org.citra.citra_emu.fusion

import android.content.Intent
import android.graphics.Bitmap
import android.net.Uri
import android.view.LayoutInflater
import android.view.View
import android.view.ViewGroup
import android.widget.ImageView
import android.widget.TextView
import androidx.appcompat.app.AppCompatActivity
import androidx.lifecycle.lifecycleScope
import androidx.recyclerview.widget.GridLayoutManager
import androidx.recyclerview.widget.RecyclerView
import com.google.android.material.bottomsheet.BottomSheetBehavior
import com.google.android.material.bottomsheet.BottomSheetDialog
import com.google.android.material.card.MaterialCardView
import com.google.android.material.dialog.MaterialAlertDialogBuilder
import com.google.android.material.slider.Slider
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import org.citra.citra_emu.R
import org.citra.citra_emu.ui.main.MainActivity
import org.citra.citra_emu.utils.ThemeUtil

/** Shows the themes of the home screen as small pictures, and how loud their sounds are. */
class ThemePicker private constructor(
    private val activity: AppCompatActivity,
    private val sheet: BottomSheetDialog,
    private val add: () -> Unit
) : RecyclerView.Adapter<RecyclerView.ViewHolder>() {
    private sealed interface Item
    private object Volumes : Item
    private class Header(val title: Int, val yours: Boolean = false) : Item
    private class Theme(val id: String, val name: String, val yours: Boolean = false) : Item

    private class Plain(view: View) : RecyclerView.ViewHolder(view)

    private class Card(val card: MaterialCardView) : RecyclerView.ViewHolder(card) {
        val picture: ImageView = card.findViewById(R.id.theme_picture)
        val name: TextView = card.findViewById(R.id.theme_name)
        var job: Job? = null
    }

    private val chosen = HomeTheme.current(activity).id
    private var items = list()

    private fun list(): List<Item> {
        val own = HomeTheme.ENTRIES.map { Theme(it.id, activity.getString(it.title)) }
        val yours = UserThemes.list(activity).map { Theme(it.id, it.name, true) }
        return listOf(Volumes, Header(R.string.home_themes_colors)) + own.take(HomeTheme.COLORS) +
            Header(R.string.home_themes_styles) + own.drop(HomeTheme.COLORS) +
            Header(R.string.home_themes_yours, true) + yours
    }

    override fun getItemCount() = items.size

    override fun getItemViewType(position: Int) = when (items[position]) {
        is Volumes -> R.layout.header_volumes
        is Header -> R.layout.header_themes
        is Theme -> R.layout.card_theme
    }

    override fun onCreateViewHolder(parent: ViewGroup, viewType: Int): RecyclerView.ViewHolder {
        val view = LayoutInflater.from(parent.context).inflate(viewType, parent, false)
        return if (view is MaterialCardView) Card(view) else Plain(view)
    }

    override fun onBindViewHolder(holder: RecyclerView.ViewHolder, position: Int) {
        when (val item = items[position]) {
            is Volumes -> {
                bind(
                    holder.itemView.findViewById(R.id.music_volume),
                    HomeSound.PREF_MUSIC,
                    HomeSound.musicVolume(activity)
                )
                bind(
                    holder.itemView.findViewById(R.id.effects_volume),
                    HomeSound.PREF_EFFECTS,
                    HomeSound.effectsVolume(activity)
                )
            }

            is Header -> {
                holder.itemView.findViewById<TextView>(R.id.themes_title).setText(item.title)
                val visibility = if (item.yours) View.VISIBLE else View.GONE
                holder.itemView.findViewById<TextView>(R.id.themes_text).apply {
                    setText(R.string.home_themes_yours_description)
                    this.visibility = visibility
                }
                holder.itemView.findViewById<View>(R.id.themes_add).apply {
                    this.visibility = visibility
                    setOnClickListener {
                        sheet.dismiss()
                        add()
                    }
                }
            }

            is Theme -> bind(holder as Card, item)
        }
    }

    private fun bind(slider: Slider, name: String, percent: Int) {
        slider.clearOnChangeListeners()
        slider.clearOnSliderTouchListeners()
        slider.value = percent.toFloat()
        slider.addOnChangeListener { _, value, fromUser ->
            if (fromUser) {
                HomeSound.changeVolume(activity, name, value.toInt())
            }
        }
        if (name == HomeSound.PREF_EFFECTS) {
            slider.addOnSliderTouchListener(object : Slider.OnSliderTouchListener {
                override fun onStartTrackingTouch(slider: Slider) = Unit

                override fun onStopTrackingTouch(slider: Slider) =
                    HomeSound.play(HomeSound.Effect.OPEN)
            })
        }
    }

    private fun bind(holder: Card, item: Theme) {
        holder.name.text = item.name
        holder.name.typeface = HomeTheme.font(activity)
        holder.card.isChecked = item.id == chosen
        holder.picture.setImageDrawable(null)
        holder.name.background = null
        holder.job?.cancel()
        holder.job = activity.lifecycleScope.launch {
            val (theme, picture) = withContext(Dispatchers.IO) { preview(item.id) } ?: return@launch
            holder.picture.setImageBitmap(picture)
            holder.name.setBackgroundColor(theme.bar or 0xFF000000.toInt())
            holder.name.setTextColor(theme.barText)
        }
        holder.card.setOnClickListener {
            sheet.dismiss()
            if (item.id != chosen) {
                use(activity, item.id)
            }
        }
        if (item.yours) {
            holder.card.setOnLongClickListener {
                askToRemove(item)
                true
            }
        } else {
            holder.card.setOnLongClickListener(null)
            holder.card.isLongClickable = false
        }
    }

    private fun preview(id: String): Pair<HomeTheme, Bitmap>? {
        val theme = HomeTheme.load(activity, id) ?: return null
        return theme to HomePaint.preview(theme, PREVIEW_WIDTH, PREVIEW_HEIGHT)
    }

    private fun askToRemove(item: Theme) {
        MaterialAlertDialogBuilder(activity)
            .setMessage(activity.getString(R.string.home_themes_remove, item.name))
            .setPositiveButton(android.R.string.ok) { _, _ ->
                UserThemes.delete(activity, item.id)
                if (item.id == chosen) {
                    sheet.dismiss()
                    use(activity, HomeTheme.DEFAULT)
                } else {
                    items = list()
                    notifyDataSetChanged()
                }
            }
            .setNegativeButton(android.R.string.cancel, null)
            .show()
    }

    companion object {
        private const val PREVIEW_WIDTH = 480
        private const val PREVIEW_HEIGHT = 288

        private fun use(activity: AppCompatActivity, id: String) {
            HomeTheme.choose(activity, id)
            ThemeUtil.applyNightMode(activity)
            // recreate() would do, but Android 13 then keeps the old color of the clock
            activity.startActivity(
                Intent(activity, MainActivity::class.java)
                    .putExtra(MainActivity.EXTRA_PAGE, R.id.homeSettingsFragment)
            )
            activity.finish()
            @Suppress("DEPRECATION")
            activity.overridePendingTransition(android.R.anim.fade_in, android.R.anim.fade_out)
        }

        /** The last argument lets the player pick files, which then go to import(). */
        fun show(activity: AppCompatActivity, add: () -> Unit) {
            val sheet = BottomSheetDialog(activity)
            sheet.setContentView(R.layout.dialog_themes)
            sheet.findViewById<RecyclerView>(R.id.themes)!!.apply {
                val metrics = resources.displayMetrics
                val columns = (metrics.widthPixels / metrics.density / 170).toInt().coerceIn(2, 4)
                val picker = ThemePicker(activity, sheet, add)
                layoutManager = GridLayoutManager(activity, columns).apply {
                    spanSizeLookup = object : GridLayoutManager.SpanSizeLookup() {
                        override fun getSpanSize(position: Int) =
                            if (picker.items[position] is Theme) 1 else columns
                    }
                }
                adapter = picker
            }
            sheet.behavior.skipCollapsed = true
            sheet.behavior.state = BottomSheetBehavior.STATE_EXPANDED
            sheet.show()
        }

        fun import(activity: AppCompatActivity, files: List<Uri>) {
            if (files.isEmpty()) {
                return
            }
            activity.lifecycleScope.launch {
                val result = withContext(Dispatchers.IO) { UserThemes.import(activity, files) }
                val names = UserThemes.list(activity).filter { it.id in result.added }
                val lines = listOfNotNull(
                    names.joinToString { it.name }.takeIf { it.isNotEmpty() }
                        ?.let { activity.getString(R.string.home_themes_added, it) },
                    line(activity, R.string.home_themes_there, result.alreadyThere),
                    line(activity, R.string.home_themes_encrypted, result.encrypted),
                    line(activity, R.string.home_themes_unreadable, result.unreadable)
                )
                val dialog = MaterialAlertDialogBuilder(activity)
                    .setTitle(R.string.home_theme)
                    .setMessage(lines.joinToString("\n"))
                // The first one is used at once: that is what it was added for
                if (names.isNotEmpty()) {
                    dialog.setOnDismissListener { use(activity, result.added.first()) }
                }
                dialog.setPositiveButton(android.R.string.ok, null).show()
            }
        }

        private fun line(activity: AppCompatActivity, text: Int, count: Int) =
            if (count > 0) activity.getString(text, count) else null
    }
}
