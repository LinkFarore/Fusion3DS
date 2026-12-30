// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

package org.citra.citra_emu.fusion

import org.citra.citra_emu.features.settings.model.AbstractSetting
import org.citra.citra_emu.features.settings.model.CitraSettings
import org.citra.citra_emu.features.settings.utils.SettingsFile
import org.citra.citra_emu.model.Game

/**
 * The settings of a game as a small text to send to others, see src/fusion/profile/game_profile.h.
 * It reads and writes files, and is not for the main thread.
 */
class GameProfile(private val game: Game) {
    /** The values are as in the files of the settings. `now` is empty for a custom layout. */
    class Change(val key: String, val value: String, val now: String, val group: Int)

    class Found(
        val problem: Int,
        val fit: Int,
        val skipped: Int,
        val title: String,
        val name: String,
        val note: String,
        val madeWith: String,
        val changes: List<Change>
    )

    /** A name for a file, and the text for it */
    class Made(val fileName: String, val text: String)

    private val gameId = String.format("%016X", game.titleId)

    private val settings = CitraSettings().also {
        SettingsFile.loadGlobalSettings(it)
        SettingsFile.loadCustomSettings(it, gameId)
    }

    val hasOldSettings get() = hasOld(gameId)

    fun make(name: String, note: String): Made {
        val (fileName, text) = make(game.titleId, game.title, name, note, stored())
        return Made(fileName, text)
    }

    fun read(text: ByteArray): Found {
        val parts = read(text, game.titleId, game.title, stored())
        val changes = parts.drop(HEAD).chunked(4).map { (key, value, now, group) ->
            Change(key, value, now, group.toInt())
        }
        val (known, unknown) = changes.partition { SettingsFile.findSettingByKey(it.key) != null }
        return Found(
            parts[0].toInt(),
            parts[1].toInt(),
            parts[2].toInt() + unknown.size,
            parts[3],
            parts[4],
            parts[5],
            parts[6],
            known
        )
    }

    /** Only for this game. False if they could not be written, and then nothing has changed. */
    fun use(changes: List<Change>): Boolean {
        if (!keepOld(gameId)) {
            return false
        }
        changes.forEach { change ->
            SettingsFile.findSettingByKey(change.key)?.let { set(it, change.value) }
        }
        return SettingsFile.saveCustomFile(settings)
    }

    fun bringBackOldSettings() = bringBackOld(gameId)

    private fun <T> set(setting: AbstractSetting<T>, value: String) {
        setting.valueFromString(value)?.let { settings.setOverride(setting, it) }
    }

    private fun <T> valueOf(setting: AbstractSetting<T>) =
        setting.valueToString(settings.get(setting))

    private fun stored(): Array<String> = keys().flatMap { key ->
        SettingsFile.findSettingByKey(key)?.let { listOf(key, valueOf(it)) } ?: emptyList()
    }.toTypedArray()

    companion object {
        const val EXTENSION = "fusionprofile"
        const val MAX_SIZE = 64 * 1024

        // As in game_profile.h
        const val PROBLEM_NONE = 0
        const val PROBLEM_NEWER = 2
        const val PROBLEM_EMPTY = 3
        const val FIT_OTHER_REGION = 1
        const val FIT_OTHER_GAME = 2
        const val GROUP_RESOLUTION = 4

        /** How many texts read() gives before the changes */
        private const val HEAD = 7
    }

    private external fun keys(): Array<String>

    private external fun make(
        game: Long,
        title: String,
        name: String,
        note: String,
        stored: Array<String>
    ): Array<String>

    private external fun read(
        text: ByteArray,
        game: Long,
        title: String,
        now: Array<String>
    ): Array<String>

    private external fun keepOld(name: String): Boolean

    private external fun hasOld(name: String): Boolean

    private external fun bringBackOld(name: String): Boolean
}
