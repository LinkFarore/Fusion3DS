// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

package org.citra.citra_emu.fusion

import androidx.lifecycle.SavedStateHandle
import androidx.lifecycle.ViewModel
import org.citra.citra_emu.model.Game

/**
 * What the page with the profile of a game needs if Android makes the activity anew. This happens
 * when the screen turns, also while another app lets the player choose a file.
 */
class GameProfileViewModel(private val state: SavedStateHandle) : ViewModel() {
    /** Whose page is open. Only its number and its title are kept. */
    var game: Game?
        get() = state.get<Long>("id")?.let {
            Game(titleId = it, title = state["title"] ?: "", filename = "")
        }
        set(value) {
            state["id"] = value?.titleId
            state["title"] = value?.title
        }

    var name: String
        get() = state["name"] ?: ""
        set(value) {
            state["name"] = value
        }

    var note: String
        get() = state["note"] ?: ""
        set(value) {
            state["note"] = value
        }

    /** The text for the file that the player is choosing */
    var toSave: String
        get() = state["toSave"] ?: ""
        set(value) {
            state["toSave"] = value
        }

    fun close() {
        game = null
        name = ""
        note = ""
        toSave = ""
    }
}
