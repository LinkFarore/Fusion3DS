// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

package org.citra.citra_emu.fusion

import android.os.Bundle
import android.view.LayoutInflater
import android.view.View
import android.view.ViewGroup
import android.widget.Toast
import androidx.core.view.WindowCompat
import androidx.core.view.isVisible
import androidx.fragment.app.FragmentManager
import com.google.android.material.bottomsheet.BottomSheetBehavior
import com.google.android.material.bottomsheet.BottomSheetDialog
import com.google.android.material.bottomsheet.BottomSheetDialogFragment
import com.google.android.material.color.MaterialColors
import org.citra.citra_emu.R
import org.citra.citra_emu.databinding.SheetPictureChoiceBinding

/** Asks for Original or Enhanced for all games. Nothing changes before "Apply". */
class PictureChoiceSheet : BottomSheetDialogFragment() {
    private var chosen: PictureChoice? = null

    override fun onCreateView(
        inflater: LayoutInflater,
        container: ViewGroup?,
        savedInstanceState: Bundle?
    ): View {
        val binding = SheetPictureChoiceBinding.inflate(inflater, container, false)
        val now = PictureChoice.inFolder()
        chosen = savedInstanceState?.getString(KEY_CHOSEN)?.let { PictureChoice.valueOf(it) }
            ?: now.takeIf { it != PictureChoice.OWN }

        binding.own.isVisible = now == PictureChoice.OWN
        binding.buttonApply.isEnabled = chosen != null
        PictureCards(binding.choice) {
            chosen = it
            binding.buttonApply.isEnabled = true
        }.show(chosen, canKeep = false)

        binding.buttonCancel.setOnClickListener { dismiss() }
        binding.buttonApply.setOnClickListener {
            val choice = chosen
            if (choice != null && PictureChoice.apply(requireContext(), choice)) {
                val name = if (choice == PictureChoice.ENHANCED) {
                    R.string.picture_enhanced
                } else {
                    R.string.picture_original
                }
                Toast.makeText(
                    requireContext(),
                    getString(R.string.picture_choice_done, getString(name)),
                    Toast.LENGTH_SHORT
                ).show()
                dismiss()
            }
        }
        return binding.root
    }

    override fun onStart() {
        super.onStart()
        (dialog as BottomSheetDialog).behavior.apply {
            skipCollapsed = true
            state = BottomSheetBehavior.STATE_EXPANDED
        }
        // Where the sheet reaches below the buttons of the system. Material only thinks of the bar
        // at the top.
        val window = dialog?.window
        if (window != null && resources.getBoolean(R.bool.small_layout)) {
            val surface = MaterialColors.getColor(
                requireView(),
                com.google.android.material.R.attr.colorSurface
            )
            WindowCompat.getInsetsController(window, window.decorView)
                .isAppearanceLightNavigationBars = MaterialColors.isColorLight(surface)
        }
    }

    override fun onSaveInstanceState(outState: Bundle) {
        super.onSaveInstanceState(outState)
        outState.putString(KEY_CHOSEN, chosen?.name)
    }

    companion object {
        private const val TAG = "PictureChoiceSheet"
        private const val KEY_CHOSEN = "Chosen"

        fun show(manager: FragmentManager) {
            if (!manager.isStateSaved && manager.findFragmentByTag(TAG) == null) {
                PictureChoiceSheet().show(manager, TAG)
            }
        }
    }
}
