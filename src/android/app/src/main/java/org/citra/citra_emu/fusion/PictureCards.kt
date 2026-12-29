// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

package org.citra.citra_emu.fusion

import android.widget.LinearLayout
import android.widget.LinearLayout.LayoutParams
import androidx.annotation.DrawableRes
import androidx.annotation.StringRes
import androidx.core.view.isVisible
import androidx.core.view.updateLayoutParams
import kotlin.math.roundToInt
import org.citra.citra_emu.R
import org.citra.citra_emu.databinding.CardPictureChoiceBinding
import org.citra.citra_emu.databinding.ViewPictureChoiceBinding

/** The cards for [PictureChoice], in the setup and in the options. */
class PictureCards(
    private val binding: ViewPictureChoiceBinding,
    private val onChoose: (PictureChoice) -> Unit
) {
    private val cards = mapOf(
        PictureChoice.OWN to binding.keep,
        PictureChoice.ORIGINAL to binding.original,
        PictureChoice.ENHANCED to binding.enhanced
    )

    init {
        fill(binding.keep, R.string.picture_keep, R.string.picture_keep_text)
        fill(
            binding.original,
            R.string.picture_original,
            R.string.picture_original_text,
            R.drawable.choice_original,
            R.string.picture_original_seen
        )
        fill(
            binding.enhanced,
            R.string.picture_enhanced,
            R.string.picture_enhanced_text,
            R.drawable.choice_enhanced_android,
            R.string.picture_enhanced_seen
        )
        cards.forEach { (choice, card) ->
            card.root.setOnClickListener {
                mark(choice)
                onChoose(choice)
            }
        }
    }

    /** `canKeep` shows the card that leaves everything as it is. */
    fun show(chosen: PictureChoice?, canKeep: Boolean) {
        binding.keep.root.isVisible = canKeep
        arrange(canKeep)
        mark(chosen)
    }

    private fun mark(chosen: PictureChoice?) = cards.forEach { (choice, card) ->
        card.root.isChecked = choice == chosen
        card.root.strokeWidth = (density() * if (choice == chosen) 3 else 1).roundToInt()
    }

    private fun fill(
        card: CardPictureChoiceBinding,
        @StringRes title: Int,
        @StringRes text: Int,
        @DrawableRes picture: Int = 0,
        @StringRes seen: Int = 0
    ) {
        card.title.setText(title)
        card.text.setText(text)
        card.picture.isVisible = picture != 0
        if (picture != 0) {
            card.picture.setImageResource(picture)
            card.picture.contentDescription = card.root.context.getString(seen)
        }
    }

    /**
     * Side by side if both get enough room for their text. The pictures become lower on a small
     * screen, so that both can be seen at once. With large letters the page has to be scrolled.
     */
    private fun arrange(canKeep: Boolean) {
        val configuration = binding.root.resources.configuration
        val beside = configuration.screenWidthDp >= BESIDE * configuration.fontScale
        binding.pair.orientation = if (beside) LinearLayout.HORIZONTAL else LinearLayout.VERTICAL

        val lines = (if (beside) 1 else 2) * TEXT + if (canKeep) KEEP else 0
        val room = configuration.screenHeightDp - AROUND - lines * configuration.fontScale
        val height = if (beside) room else room / 2
        // All of the picture is seen at five thirds. The sheet is not wider than 640.
        val width = configuration.screenWidthDp.coerceAtMost(WIDEST) / if (beside) 2 else 1
        val shown = height.coerceIn(LOWEST, maxOf(LOWEST, width * 0.6f))

        listOf(binding.original, binding.enhanced).forEach { card ->
            card.picture.updateLayoutParams { this.height = (shown * density()).roundToInt() }
            card.root.updateLayoutParams<LayoutParams> {
                this.width = if (beside) 0 else LayoutParams.MATCH_PARENT
                this.height = if (beside) LayoutParams.MATCH_PARENT else LayoutParams.WRAP_CONTENT
                weight = if (beside) 1f else 0f
            }
        }
    }

    private fun density() = binding.root.resources.displayMetrics.density

    /** Sizes in dp */
    private companion object {
        const val BESIDE = 560
        const val WIDEST = 900
        const val LOWEST = 96f

        /** Titles, buttons and edges */
        const val AROUND = 150

        /** The text of a card */
        const val TEXT = 105
        const val KEEP = 80
    }
}
