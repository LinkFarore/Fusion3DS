// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

package org.citra.citra_emu.fusion

import android.content.Context
import android.view.InputDevice
import android.widget.Toast
import com.google.android.material.dialog.MaterialAlertDialogBuilder
import org.citra.citra_emu.NativeLibrary
import org.citra.citra_emu.R
import org.citra.citra_emu.display.ScreenLayout
import org.citra.citra_emu.features.settings.model.BooleanSetting
import org.citra.citra_emu.features.settings.model.CitraSettings
import org.citra.citra_emu.features.settings.model.IntSetting
import org.citra.citra_emu.features.settings.model.StringSetting
import org.citra.citra_emu.features.settings.utils.SettingsFile
import org.citra.citra_emu.model.Game
import org.citra.citra_emu.utils.EmulationMenuSettings

/**
 * Parts of the lower screen on the big picture, see src/fusion/screens/pieces.h. They are made on a
 * computer and come in a game profile, or with Fusion3DS for some games.
 */
object ScreenPieces {
    private const val NONE = "none"

    /** The pieces that come with Fusion3DS for a game, as a text for the settings, or "none" */
    private external fun readyFor(titleId: Long): String

    /** Whether the running game shows pieces and has more than one page of them */
    external fun hasNextPage(): Boolean

    fun hasReady(titleId: Long) = readyFor(titleId) != NONE

    /** The buttons on the screen would lie on the pieces. */
    private fun hasRoom() = !EmulationMenuSettings.showOverlay ||
        InputDevice.getDeviceIds().any { id ->
            val device = InputDevice.getDevice(id)
            device != null && !device.isVirtual &&
                device.supportsSource(InputDevice.SOURCE_GAMEPAD) &&
                device.supportsSource(InputDevice.SOURCE_JOYSTICK)
        }

    /**
     * Before the player's game opens. Asks once for each game that has ready-made pieces. "No" is
     * kept as "none", which is a choice of its own for this game.
     */
    fun beforeStart(context: Context, game: Game, start: () -> Unit) {
        val ready = readyFor(game.titleId)
        if (ready == NONE || !hasRoom()) {
            start()
            return
        }
        val settings = CitraSettings()
        SettingsFile.loadGlobalSettings(settings)
        SettingsFile.loadCustomSettings(settings, String.format("%016X", game.titleId))
        if (settings.hasOverride(StringSetting.SCREEN_PIECES)) {
            start()
            return
        }
        MaterialAlertDialogBuilder(context)
            .setTitle(R.string.ready_pieces_title)
            .setMessage(R.string.ready_pieces_question)
            .setPositiveButton(R.string.ready_pieces_yes) { _, _ ->
                keep(context, settings, ready)
                start()
            }
            .setNegativeButton(R.string.ready_pieces_no) { _, _ ->
                keep(context, settings, NONE)
                start()
            }
            .show()
    }

    /** For the running game */
    fun useReady(context: Context, titleId: Long) {
        val settings = CitraSettings.activeSettings
        val ready = readyFor(titleId)
        val now = settings.get(StringSetting.SCREEN_PIECES)
        val use = {
            keep(context, settings, ready)
            NativeLibrary.reloadSettings()
            NativeLibrary.showScreenPage(0)
        }
        if (now == NONE || now == ready) {
            use()
            return
        }
        MaterialAlertDialogBuilder(context)
            .setTitle(R.string.ready_pieces)
            .setMessage(R.string.ready_pieces_replace)
            .setPositiveButton(R.string.ready_pieces_yes) { _, _ -> use() }
            .setNegativeButton(R.string.ready_pieces_no, null)
            .show()
    }

    private fun keep(context: Context, settings: CitraSettings, pieces: String) {
        settings.setOverride(StringSetting.SCREEN_PIECES, pieces)
        if (pieces != NONE) {
            settings.setOverride(IntSetting.SCREEN_LAYOUT, ScreenLayout.OVERLAY.int)
            settings.setOverride(BooleanSetting.SWAP_SCREEN, false)
            EmulationMenuSettings.swapScreens = false
        }
        if (!SettingsFile.saveCustomFile(settings)) {
            Toast.makeText(context, R.string.ready_pieces_not_saved, Toast.LENGTH_LONG).show()
        }
    }
}
