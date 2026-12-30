// Copyright 2023-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

package org.citra.citra_emu.fragments

import android.app.Dialog
import android.os.Bundle
import androidx.fragment.app.DialogFragment
import androidx.lifecycle.lifecycleScope
import androidx.recyclerview.widget.GridLayoutManager
import androidx.recyclerview.widget.RecyclerView
import com.google.android.material.dialog.MaterialAlertDialogBuilder
import org.citra.citra_emu.R
import org.citra.citra_emu.applets.MiiSelector
import org.citra.citra_emu.fusion.MiiFaces
import org.citra.citra_emu.fusion.Question
import org.citra.citra_emu.utils.SerializableHelper.serializable

class MiiSelectorDialogFragment : DialogFragment() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        if (!MiiSelector.isAsking) {
            // The game that wanted an answer has ended with the app.
            showsDialog = false
            dismissAllowingStateLoss()
        }
    }

    override fun onCreateDialog(savedInstanceState: Bundle?): Dialog {
        val config = requireArguments().serializable<MiiSelector.MiiSelectorConfig>(CONFIG)!!

        val names = config.miiNames.toMutableList()
        names[names.lastIndex] = getString(R.string.standard_mii)
        val marked = config.initiallySelectedMiiIndex.toInt()

        val activity = requireActivity()
        val columns = (activity.resources.configuration.screenWidthDp / 150).coerceIn(2, 5)
        val grid = RecyclerView(activity).apply {
            layoutManager = GridLayoutManager(activity, columns)
            adapter = MiiFaces(activity.lifecycleScope, names, config.miiAllowed, marked) {
                finish(0, it)
            }
            val space = (12 * resources.displayMetrics.density).toInt()
            setPadding(space, space, space, space)
            clipToPadding = false
            scrollToPosition(marked)
        }
        val builder = MaterialAlertDialogBuilder(activity)
            .setTitle(
                if (config.title!!.isEmpty()) getString(R.string.mii_selector) else config.title
            )
            .setView(grid)
        if (config.enableCancelButton) {
            builder.setNegativeButton(android.R.string.cancel) { _, _ -> finish(1, marked) }
        }
        isCancelable = false
        return builder.create()
    }

    private fun finish(returnCode: Long, index: Int) {
        MiiSelector.data.returnCode = returnCode
        MiiSelector.data.index = index
        Question.answer()
        dismissAllowingStateLoss()
    }

    companion object {
        const val TAG = "MiiSelectorDialogFragment"

        const val CONFIG = "config"

        fun newInstance(config: MiiSelector.MiiSelectorConfig): MiiSelectorDialogFragment {
            val frag = MiiSelectorDialogFragment()
            val args = Bundle()
            args.putSerializable(CONFIG, config)
            frag.arguments = args
            return frag
        }
    }
}
