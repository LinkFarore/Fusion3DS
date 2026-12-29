// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

package org.citra.citra_emu.fusion

import android.app.Dialog
import android.content.Context
import android.view.View
import android.widget.TextView
import android.widget.Toast
import androidx.appcompat.app.AppCompatActivity
import androidx.lifecycle.Observer
import androidx.work.WorkInfo
import androidx.work.WorkManager
import com.google.android.material.button.MaterialButton
import com.google.android.material.dialog.MaterialAlertDialogBuilder
import org.citra.citra_emu.R
import org.citra.citra_emu.model.Game

/** The button of a game's sheet that recompiles it and shows how far that is. */
object RecompileButton {
    fun setUp(
        activity: AppCompatActivity,
        sheet: Dialog,
        button: MaterialButton,
        state: TextView,
        game: Game
    ) {
        if (!Recompiler.canRecompile(activity, game)) {
            button.visibility = View.GONE
            state.visibility = View.GONE
            return
        }

        val works = WorkManager.getInstance(activity)
            .getWorkInfosByTagLiveData(Recompiler.tag(game.titleId))
        val observer = Observer<List<WorkInfo>> { infos ->
            show(activity, button, state, game, infos)
            state.text = describe(activity, game, infos)
        }
        works.observe(activity, observer)
        sheet.setOnDismissListener { works.removeObserver(observer) }
    }

    private fun unfinished(context: Context, infos: List<WorkInfo>) =
        infos.firstOrNull { !it.state.isFinished && !Recompiler.isStopped(context, it.id) }

    private fun describe(context: Context, game: Game, infos: List<WorkInfo>): String {
        val state = describeLibrary(context, game)
        // The notification may be turned off, and then nothing else tells what went wrong
        val error = infos.filter { it.state.isFinished }
            .maxByOrNull { it.outputData.getLong(Recompiler.KEY_TIME, 0) }
            ?.outputData?.getString(Recompiler.KEY_ERROR)
        if (error.isNullOrEmpty() || unfinished(context, infos) != null) {
            return state
        }
        val failed = context.getString(R.string.recompile_failed, game.title, error)
        return if (Recompiler.hasLibrary(game.titleId)) "$failed\n$state" else failed
    }

    private fun describeLibrary(context: Context, game: Game): String {
        if (!Recompiler.hasLibrary(game.titleId)) {
            return context.getString(R.string.game_page_emulated)
        }
        val refusal = Recompiler.whyRefused(game.titleId)
        return context.getString(
            when {
                refusal == Recompiler.REFUSED_FOR_MOD -> R.string.recompiled_modded
                refusal == Recompiler.REFUSED_DOES_NOT_FIT -> R.string.recompiled_refused
                Recompiler.isLibraryOld(game.titleId) -> R.string.recompiled_before
                else -> R.string.runs_recompiled
            }
        )
    }

    private fun show(
        activity: AppCompatActivity,
        button: MaterialButton,
        state: TextView,
        game: Game,
        infos: List<WorkInfo>
    ) {
        val work = unfinished(activity, infos)
        if (work == null) {
            val exists = Recompiler.hasLibrary(game.titleId)
            button.setText(if (exists) R.string.recompile_again else R.string.recompile)
            button.setOnClickListener { ask(activity, button, state, game, exists) }
            return
        }

        val total = work.progress.getInt(Recompiler.KEY_TOTAL, 0)
        val done = work.progress.getInt(Recompiler.KEY_DONE, 0)
        button.text = when {
            work.state != WorkInfo.State.RUNNING -> activity.getString(R.string.recompile_waiting)
            total == 0 -> activity.getString(R.string.recompile_starting)
            else -> activity.getString(R.string.recompile_percent, done * 100 / total)
        }
        button.setOnClickListener {
            MaterialAlertDialogBuilder(activity)
                .setTitle(activity.getString(R.string.recompile_running, game.title))
                .setPositiveButton(R.string.recompile_stop) { _, _ ->
                    Recompiler.stop(activity, work.id)
                    // One that waits stays in the line until its turn, and nothing tells of that
                    show(activity, button, state, game, infos)
                }
                .setNegativeButton(android.R.string.cancel, null)
                .show()
        }
    }

    private fun ask(
        activity: AppCompatActivity,
        button: MaterialButton,
        state: TextView,
        game: Game,
        exists: Boolean
    ) {
        val text = if (exists) R.string.recompile_exists else R.string.recompile_description
        val dialog = MaterialAlertDialogBuilder(activity)
            .setTitle(if (exists) R.string.recompile_again else R.string.recompile)
            .setMessage(activity.getString(text, game.title))
            .setPositiveButton(R.string.recompile_start) { _, _ ->
                if (Recompiler.hasSpace(activity)) {
                    Recompiler.start(activity, game)
                } else {
                    Toast.makeText(activity, R.string.recompile_no_space, Toast.LENGTH_LONG).show()
                }
            }
            .setNegativeButton(android.R.string.cancel, null)
        if (exists) {
            dialog.setNeutralButton(R.string.recompile_delete) { _, _ ->
                Recompiler.deleteLibrary(game.titleId)
                show(activity, button, state, game, emptyList())
                state.setText(R.string.game_page_emulated)
            }
        }
        dialog.show()
    }
}
