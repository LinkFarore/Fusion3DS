// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

package org.citra.citra_emu.fusion

import android.graphics.Bitmap
import android.view.LayoutInflater
import android.view.ViewGroup
import android.widget.ImageView
import android.widget.TextView
import androidx.annotation.Keep
import androidx.recyclerview.widget.RecyclerView
import com.google.android.material.card.MaterialCardView
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import org.citra.citra_emu.R

/** The faces of the Miis that a game lets the player choose from. */
class MiiFaces(
    private val scope: CoroutineScope,
    private val names: List<String>,
    private val allowed: BooleanArray,
    private val marked: Int,
    private val choose: (Int) -> Unit
) : RecyclerView.Adapter<MiiFaces.Card>() {
    class Card(val card: MaterialCardView) : RecyclerView.ViewHolder(card) {
        val face: ImageView = card.findViewById(R.id.mii_face)
        val name: TextView = card.findViewById(R.id.mii_name)
        var job: Job? = null
    }

    private val faces = arrayOfNulls<Bitmap>(names.size)

    override fun getItemCount() = names.size

    override fun onCreateViewHolder(parent: ViewGroup, viewType: Int) = Card(
        LayoutInflater.from(parent.context)
            .inflate(R.layout.card_mii, parent, false) as MaterialCardView
    )

    override fun onBindViewHolder(holder: Card, position: Int) {
        val density = holder.card.resources.displayMetrics.density
        holder.name.text = names[position]
        holder.card.strokeWidth = ((if (position == marked) 3 else 1) * density).toInt()
        holder.card.isSelected = position == marked // For screen readers
        holder.card.isEnabled = allowed[position]
        holder.card.alpha = if (allowed[position]) 1f else 0.35f
        holder.card.setOnClickListener { choose(position) }
        holder.face.setImageBitmap(faces[position])
        holder.job?.cancel()
        if (faces[position] != null) {
            return
        }
        val size = (112 * density).toInt()
        holder.job = scope.launch {
            val face = withContext(Dispatchers.Default) {
                draw(position, size)?.let {
                    Bitmap.createBitmap(it, size, size, Bitmap.Config.ARGB_8888)
                }
            }
            faces[position] = face
            holder.face.setImageBitmap(face)
        }
    }

    override fun onViewRecycled(holder: Card) {
        holder.job?.cancel()
    }

    @Keep
    companion object {
        /** The pixels of one of the Miis that the game asked for last, as Android has them. */
        @JvmStatic
        private external fun draw(index: Int, size: Int): IntArray?

        // Whose faces the games show
        const val OWN = 0
        const val PLAYERS_FILE = 1
        const val CONSOLE = 2

        @JvmStatic
        external fun source(): Int

        const val DONE = 0
        const val WRONG_FILE = 1
        const val NOT_SAVED = 2

        /** Takes over the faces from a console's file. */
        @JvmStatic
        external fun bring(file: String): Int

        /** Back to our own faces. */
        @JvmStatic
        external fun setAside(): Boolean
    }
}
