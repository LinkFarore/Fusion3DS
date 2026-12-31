// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

package org.citra.citra_emu.fusion

import android.content.ClipboardManager
import android.content.Intent
import android.net.Uri
import android.view.View
import android.widget.CheckBox
import android.widget.LinearLayout
import android.widget.TextView
import androidx.activity.result.ActivityResultLauncher
import androidx.activity.result.contract.ActivityResultContracts
import androidx.annotation.ArrayRes
import androidx.annotation.StringRes
import androidx.appcompat.app.AlertDialog
import androidx.appcompat.app.AppCompatActivity
import androidx.core.widget.NestedScrollView
import androidx.core.widget.doAfterTextChanged
import androidx.lifecycle.DefaultLifecycleObserver
import androidx.lifecycle.LifecycleOwner
import androidx.lifecycle.ViewModelProvider
import androidx.lifecycle.lifecycleScope
import com.google.android.material.dialog.MaterialAlertDialogBuilder
import java.io.IOException
import kotlin.math.roundToInt
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import org.citra.citra_emu.R
import org.citra.citra_emu.databinding.DialogGameProfileBinding
import org.citra.citra_emu.model.Game
import org.citra.citra_emu.utils.Log

/** Where the profile of a game is saved and sent, and where one from somebody else is used. */
class GameProfilePage private constructor(
    private val activity: AppCompatActivity,
    private val profile: GameProfile
) {
    private val binding = DialogGameProfileBinding.inflate(activity.layoutInflater)
    private lateinit var dialog: AlertDialog
    private lateinit var saveFile: ActivityResultLauncher<String>
    private lateinit var openFile: ActivityResultLauncher<Array<String>>
    private val kept = ViewModelProvider(activity)[GameProfileViewModel::class.java]

    /** Closes the page together with the activity, but the next activity opens it again. */
    private val ending = object : DefaultLifecycleObserver {
        override fun onDestroy(owner: LifecycleOwner) {
            dialog.setOnDismissListener(null)
            dialog.dismiss()
        }
    }

    private fun show() {
        binding.profileName.setText(kept.name)
        binding.profileNote.setText(kept.note)
        binding.profileName.doAfterTextChanged { kept.name = it.toString() }
        binding.profileNote.doAfterTextChanged { kept.note = it.toString() }

        // Not bound to the start of the activity, as this opens later. It ends with the dialog. The
        // names are always the same: if the activity was made anew while the player chose a file,
        // the answer comes here at once.
        val registry = activity.activityResultRegistry
        saveFile = registry.register(
            "profile-save",
            ActivityResultContracts.CreateDocument("application/octet-stream")
        ) { uri -> uri?.let { write(it) } }
        openFile = registry.register(
            "profile-open",
            ActivityResultContracts.OpenDocument()
        ) { uri -> uri?.let { read(it) } }

        binding.profileSend.setOnClickListener { withProfile { send(it) } }
        binding.profileSave.setOnClickListener {
            withProfile {
                kept.toSave = it.text
                saveFile.launch(it.fileName)
            }
        }
        // Android does not know this kind of file, so all of them are shown
        binding.profileOpen.setOnClickListener { openFile.launch(arrayOf("*/*")) }
        binding.profilePaste.setOnClickListener { paste() }
        binding.profileBack.setOnClickListener { bringBack() }

        dialog = MaterialAlertDialogBuilder(activity)
            .setTitle(R.string.game_profile)
            .setView(binding.root)
            .setNegativeButton(R.string.game_profile_close, null)
            .setOnDismissListener {
                activity.lifecycle.removeObserver(ending)
                saveFile.unregister()
                openFile.unregister()
                kept.close()
            }
            .show()
        activity.lifecycle.addObserver(ending)
        activity.lifecycleScope.launch {
            val hasOld = withContext(Dispatchers.IO) { profile.hasOldSettings }
            binding.profileBack.visibility = if (hasOld) View.VISIBLE else View.GONE
        }
    }

    private fun say(@StringRes text: Int, vararg parts: Any) {
        binding.profileAnswer.text = activity.getString(text, *parts)
        binding.profileAnswer.visibility = View.VISIBLE
        binding.root.post { binding.root.smoothScrollTo(0, binding.profileAnswer.bottom) }
    }

    private fun withProfile(use: (GameProfile.Made) -> Unit) {
        val name = binding.profileName.text.toString()
        val note = binding.profileNote.text.toString()
        activity.lifecycleScope.launch {
            use(withContext(Dispatchers.IO) { profile.make(name, note) })
        }
    }

    private fun send(made: GameProfile.Made) {
        val intent = Intent(Intent.ACTION_SEND)
            .setType("text/plain")
            .putExtra(Intent.EXTRA_TEXT, made.text)
        activity.startActivity(Intent.createChooser(intent, null))
    }

    private fun write(uri: Uri) {
        val text = kept.toSave
        activity.lifecycleScope.launch {
            val isWritten = withContext(Dispatchers.IO) {
                try {
                    activity.contentResolver.openOutputStream(uri, "wt")!!.use {
                        it.write(text.toByteArray())
                    }
                    true
                } catch (e: Exception) {
                    Log.error("[GameProfilePage] Could not write a profile: ${e.message}")
                    false
                }
            }
            say(if (isWritten) R.string.game_profile_saved else R.string.game_profile_not_saved)
        }
    }

    private fun read(uri: Uri) {
        activity.lifecycleScope.launch {
            val text = withContext(Dispatchers.IO) {
                try {
                    activity.contentResolver.openInputStream(uri)!!.use { stream ->
                        val data = ByteArray(GameProfile.MAX_SIZE + 1)
                        var size = 0
                        while (size < data.size) {
                            val count = stream.read(data, size, data.size - size)
                            if (count <= 0) break
                            size += count
                        }
                        data.copyOf(size)
                    }
                } catch (e: IOException) {
                    Log.error("[GameProfilePage] Could not read a profile: ${e.message}")
                    ByteArray(0)
                } catch (e: SecurityException) {
                    ByteArray(0)
                }
            }
            look(text)
        }
    }

    private fun paste() {
        val clip = activity.getSystemService(ClipboardManager::class.java).primaryClip
        val text = if (clip != null && clip.itemCount > 0) {
            clip.getItemAt(0).coerceToText(activity).toString()
        } else {
            ""
        }
        look(text.take(GameProfile.MAX_SIZE).toByteArray())
    }

    private fun look(text: ByteArray) {
        activity.lifecycleScope.launch {
            val found = withContext(Dispatchers.IO) { profile.read(text) }
            when {
                found.problem == GameProfile.PROBLEM_NEWER -> say(R.string.game_profile_newer)

                found.problem == GameProfile.PROBLEM_EMPTY -> say(R.string.game_profile_empty)

                found.problem != GameProfile.PROBLEM_NONE -> say(R.string.game_profile_none)

                found.fit == GameProfile.FIT_OTHER_GAME ->
                    say(R.string.game_profile_other_game, found.title)

                found.changes.isEmpty() -> say(R.string.game_profile_same)

                else -> showChanges(found)
            }
        }
    }

    private fun showChanges(found: GameProfile.Found) {
        val density = activity.resources.displayMetrics.density
        val list = LinearLayout(activity).apply {
            orientation = LinearLayout.VERTICAL
            val side = (24 * density).roundToInt()
            setPadding(side, (12 * density).roundToInt(), side, 0)
        }
        val about = listOf(
            found.name,
            found.note,
            if (found.madeWith.isEmpty()) {
                ""
            } else {
                activity.getString(R.string.game_profile_made_with, found.madeWith)
            }
        ).filter { it.isNotEmpty() }.joinToString("\n")
        val explanation = listOfNotNull(
            activity.getString(R.string.game_profile_changes),
            if (found.fit == GameProfile.FIT_OTHER_REGION) {
                activity.getString(R.string.game_profile_other_region)
            } else {
                null
            },
            if (found.skipped > 0) {
                activity.getString(R.string.game_profile_skipped, found.skipped)
            } else {
                null
            }
        ).joinToString(" ")
        listOf(about, explanation).filter { it.isNotEmpty() }.forEach {
            list.addView(
                TextView(activity).apply {
                    text = it
                    setPadding(0, 0, 0, (12 * density).roundToInt())
                }
            )
        }
        val boxes = found.changes.map { change ->
            CheckBox(activity).apply {
                text = activity.getString(
                    R.string.game_profile_change,
                    nameOf(change.key),
                    nameOf(change.key, change.value),
                    nameOf(change.key, change.now)
                )
                // A weaker device may need a lower one
                isChecked = change.group != GameProfile.GROUP_RESOLUTION
                list.addView(this)
            }
        }
        val scroll = NestedScrollView(activity).apply { addView(list) }
        MaterialAlertDialogBuilder(activity)
            .setTitle(R.string.game_profile)
            .setView(scroll)
            .setPositiveButton(R.string.game_profile_use) { _, _ ->
                use(found.changes.filterIndexed { i, _ -> boxes[i].isChecked })
            }
            .setNegativeButton(android.R.string.cancel, null)
            .show()
    }

    private fun use(changes: List<GameProfile.Change>) {
        if (changes.isEmpty()) {
            return
        }
        activity.lifecycleScope.launch {
            if (withContext(Dispatchers.IO) { profile.use(changes) }) {
                binding.profileBack.visibility = View.VISIBLE
                say(R.string.game_profile_used)
            } else {
                say(R.string.game_profile_not_used)
            }
        }
    }

    private fun bringBack() {
        activity.lifecycleScope.launch {
            if (withContext(Dispatchers.IO) { profile.bringBackOldSettings() }) {
                dialog.dismiss()
                MaterialAlertDialogBuilder(activity)
                    .setMessage(R.string.game_profile_is_back)
                    .setPositiveButton(android.R.string.ok, null)
                    .show()
            } else {
                say(R.string.game_profile_not_used)
            }
        }
    }

    private fun nameOf(key: String) = names[key]?.let { activity.getString(it) } ?: key

    /** A value as in the files of the settings, in the words of the settings */
    private fun nameOf(key: String, value: String): String {
        val resources = activity.resources
        val number = value.toIntOrNull()
        choices[key]?.let { (texts, numbers) ->
            val all = resources.getStringArray(texts)
            val place = if (numbers == 0) {
                number ?: -1
            } else {
                resources.getIntArray(numbers).indexOf(number ?: -1)
            }
            return all.getOrNull(place)
                ?: activity.getString(R.string.emulation_screen_layout_custom)
        }
        return when {
            value == "true" -> activity.getString(R.string.game_profile_on)

            value == "false" -> activity.getString(R.string.off)

            key == "screen_look" -> activity.getString(
                ScreenLooks.ready.firstOrNull { it.text == ScreenLooks.clean(value) }?.name
                    ?: R.string.screen_look_own
            )

            key == "small_screen_place" -> activity.getString(
                when {
                    value == "usual" -> R.string.game_profile_place_usual
                    value.startsWith("beside=left") -> R.string.game_profile_place_left
                    value.startsWith("beside=right") -> R.string.game_profile_place_right
                    else -> R.string.game_profile_place_free
                }
            )

            key == "screen_pieces" -> {
                val count = Regex("\\b(lower|upper)=").findAll(value).count()
                if (count == 0) activity.getString(R.string.none) else "$count"
            }

            key == "antialiasing" && number != null ->
                if (number == 0) activity.getString(R.string.off) else "${1 shl number}x"

            key == "cpu_clock_percentage" || key == "sun_darkness" -> "$value %"

            key == "sun_direction" || key == "sun_height" -> "$value°"

            key == "delay_game_render_thread_us" -> "$value µs"

            else -> value
        }
    }

    companion object {
        private val names = mapOf(
            "layout_option" to R.string.emulation_switch_screen_layout,
            "swap_screen" to R.string.emulation_swap_screens,
            "upright_screen" to R.string.emulation_rotate_upright,
            "small_screen_position" to R.string.emulation_small_screen_position,
            "small_screen_place" to R.string.game_profile_place,
            "screen_pieces" to R.string.game_profile_pieces,
            "large_screen_proportion" to R.string.large_screen_proportion,
            "screen_gap" to R.string.screen_gap,
            "aspect_ratio" to R.string.emulation_aspect_ratio,
            "use_integer_scaling" to R.string.use_integer_scaling,
            "screen_look" to R.string.screen_look,
            "texture_filter" to R.string.texture_filter_name,
            "texture_sampling" to R.string.texture_sampling_name,
            "filter_mode" to R.string.linear_filtering,
            "smooth_motion" to R.string.smooth_motion,
            "smooth_models" to R.string.smooth_models,
            "widescreen" to R.string.widescreen,
            "ambient_occlusion" to R.string.ambient_occlusion,
            "rim_light" to R.string.rim_light,
            "sun_shadows" to R.string.sun_shadows,
            "sun_direction" to R.string.sun_direction,
            "sun_height" to R.string.sun_height,
            "sun_darkness" to R.string.sun_darkness,
            "antialiasing" to R.string.game_profile_antialiasing,
            "is_new_3ds" to R.string.new_3ds,
            "cpu_clock_percentage" to R.string.cpu_clock_speed,
            "use_hw_shader" to R.string.hw_shaders,
            "shaders_accurate_mul" to R.string.shaders_accurate_mul,
            "disable_right_eye_render" to R.string.disable_right_eye_render,
            "simulate_3ds_gpu_timings" to R.string.simulate_3ds_gpu_timings,
            "delay_game_render_thread_us" to R.string.delay_render_thread,
            "resolution_factor" to R.string.internal_resolution
        )

        private class Choice(@ArrayRes val names: Int, @ArrayRes val values: Int) {
            operator fun component1() = names
            operator fun component2() = values
        }

        /** Without values, the names are in the order of the numbers. */
        private val choices = mapOf(
            "layout_option" to Choice(R.array.landscapeLayouts, R.array.landscapeLayoutValues),
            "small_screen_position" to
                Choice(R.array.smallScreenPositions, R.array.smallScreenPositionValues),
            "aspect_ratio" to Choice(R.array.aspectRatioNames, R.array.aspectRatioValues),
            "texture_filter" to Choice(R.array.textureFilterNames, R.array.textureFilterValues),
            "texture_sampling" to
                Choice(R.array.textureSamplingNames, R.array.textureSamplingValues),
            "widescreen" to Choice(R.array.widescreenNames, R.array.effectValues),
            "ambient_occlusion" to Choice(R.array.effectStrengthNames, R.array.effectValues),
            "rim_light" to Choice(R.array.effectStrengthNames, R.array.effectValues),
            "sun_shadows" to Choice(R.array.effectStrengthNames, R.array.effectValues)
        )

        /** For a new activity: goes on with the page that was open in the one before. */
        fun reopen(activity: AppCompatActivity) {
            ViewModelProvider(activity)[GameProfileViewModel::class.java].game?.let {
                open(activity, it)
            }
        }

        fun open(activity: AppCompatActivity, game: Game) {
            ViewModelProvider(activity)[GameProfileViewModel::class.java].game = game
            activity.lifecycleScope.launch {
                val profile = withContext(Dispatchers.IO) { GameProfile(game) }
                GameProfilePage(activity, profile).show()
            }
        }
    }
}
