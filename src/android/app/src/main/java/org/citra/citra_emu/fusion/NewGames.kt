// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

package org.citra.citra_emu.fusion

import android.app.ActivityManager
import android.content.Context
import android.os.BatteryManager
import android.os.Handler
import android.os.Looper
import android.os.PowerManager
import android.widget.Toast
import com.google.android.material.dialog.MaterialAlertDialogBuilder
import org.citra.citra_emu.NativeLibrary
import org.citra.citra_emu.R
import org.citra.citra_emu.features.settings.model.CitraSettings
import org.citra.citra_emu.features.settings.model.IntSetting
import org.citra.citra_emu.features.settings.utils.SettingsFile
import org.citra.citra_emu.model.Game

/**
 * A game that is played for the first time is recompiled meanwhile, and changes over to its new code
 * by itself. The player is asked once whether to do that.
 */
object NewGames {
    /** The values of IntSetting.RECOMPILE_NEW_GAMES, as in UISettings::RecompileNewGames */
    private const val ASK = 0
    private const val YES = 1
    private const val NO = 2

    /** A game and a compiler side by side need more than small devices have. */
    private const val MEMORY_NEEDED = 5_000_000_000L

    private const val BATTERY_NEEDED = 40

    /** The start of a game has enough to do by itself. */
    private const val DELAY_MS = 10_000L

    /** The start that this was already done for. The page can be made anew while its game goes on. */
    private var knownRun = 0

    private fun choice() = CitraSettings.activeSettings.getGlobalOrDefault(
        IntSetting.RECOMPILE_NEW_GAMES
    )

    private fun isPossible(context: Context, game: Game) =
        Recompiler.canRecompile(context, game) && Recompiler.canBeMadeByItself(game.titleId) &&
            memory(context) >= MEMORY_NEEDED

    private fun memory(context: Context) = ActivityManager.MemoryInfo().also {
        context.getSystemService(ActivityManager::class.java).getMemoryInfo(it)
    }.totalMem

    private fun hasPower(context: Context): Boolean {
        val battery = context.getSystemService(BatteryManager::class.java)
        val level = battery.getIntProperty(BatteryManager.BATTERY_PROPERTY_CAPACITY)
        val saves = context.getSystemService(PowerManager::class.java).isPowerSaveMode
        return battery.isCharging || (level >= BATTERY_NEEDED && !saves)
    }

    /** Before the player's game opens. Asks if this is the first that could be recompiled. */
    fun beforeStart(context: Context, game: Game, start: () -> Unit) {
        if (choice() != ASK || !isPossible(context, game)) {
            start()
            return
        }
        MaterialAlertDialogBuilder(context)
            .setTitle(R.string.recompile_new_games_title)
            .setMessage(R.string.recompile_new_games_question)
            .setPositiveButton(R.string.recompile_new_games_yes) { _, _ ->
                save(context, YES)
                start()
            }
            .setNegativeButton(R.string.recompile_new_games_no) { _, _ ->
                save(context, NO)
                start()
            }
            .show()
    }

    private fun save(context: Context, value: Int) {
        val setting = IntSetting.RECOMPILE_NEW_GAMES
        val isSaved = runCatching {
            val settings = CitraSettings().also { SettingsFile.loadGlobalSettings(it) }
            settings.setGlobal(setting, value)
            SettingsFile.saveGlobalSettings(listOf(setting), settings)
        }.getOrDefault(false)
        if (!isSaved) {
            val text = R.string.recompile_new_games_not_saved
            Toast.makeText(context, text, Toast.LENGTH_LONG).show()
        }
        CitraSettings.activeSettings.setGlobal(setting, value)
    }

    /** For a game that has begun. `run` numbers the start. */
    fun afterStart(context: Context, game: Game, run: Int) {
        if (run == 0 || run == knownRun) {
            return
        }
        knownRun = run
        val app = context.applicationContext
        Handler(Looper.getMainLooper()).postDelayed({
            if (NativeLibrary.isRunWanted(run) && choice() == YES && !RecompileWorker.isRunning &&
                isPossible(app, game) && hasPower(app) && Recompiler.hasSpace(app)
            ) {
                Recompiler.start(app, game, isByItself = true)
            }
        }, DELAY_MS)
    }
}
