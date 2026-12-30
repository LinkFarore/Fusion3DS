// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

package org.citra.citra_emu.fusion

import android.view.View
import android.widget.TextView
import android.widget.Toast
import org.citra.citra_emu.R
import org.citra.citra_emu.model.Game

/** Says in a game whether it runs as recompiled code. Otherwise the player can only guess. */
object RecompiledSign {
    /** The start that the player was told about. The page can be made anew while its game goes on. */
    private var toldRun = 0

    /** The start that the player was told about because another game was being recompiled. */
    private var toldRecompiling = 0

    /** For a game that has begun. `line` is in the menu beside it, and `run` numbers the start. */
    fun show(line: TextView, game: Game, run: Int) {
        val context = line.context
        if (run != 0 && run != toldRecompiling && RecompileWorker.isRunning) {
            toldRecompiling = run
            Toast.makeText(context, R.string.recompile_beside_game, Toast.LENGTH_LONG).show()
        }
        val isRecompiled = Recompiler.isUsed()
        val canBe = Recompiler.canRecompile(context, game) || Recompiler.hasLibrary(game.titleId)
        if (isRecompiled == null || !canBe || run == 0) {
            line.visibility = View.GONE
            return
        }
        val refusal = if (isRecompiled) 0 else Recompiler.whyRefused(game.titleId)
        line.visibility = View.VISIBLE
        line.setText(
            when {
                isRecompiled -> R.string.runs_recompiled
                Recompiler.hasJitTakenOver() -> R.string.runs_faster_emulated
                refusal == Recompiler.REFUSED_FOR_MOD -> R.string.recompiled_modded
                refusal == Recompiler.REFUSED_DOES_NOT_FIT -> R.string.recompiled_refused
                else -> R.string.runs_emulated
            }
        )
        if (toldRun == run) {
            return
        }
        toldRun = run
        if (isRecompiled) {
            Toast.makeText(context, R.string.runs_recompiled, Toast.LENGTH_SHORT).show()
        } else if (refusal == Recompiler.REFUSED_DOES_NOT_FIT) {
            Toast.makeText(context, R.string.recompiled_refused_short, Toast.LENGTH_LONG).show()
        }
    }
}
