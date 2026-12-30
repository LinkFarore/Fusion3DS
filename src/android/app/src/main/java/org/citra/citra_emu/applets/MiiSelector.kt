// Copyright 2023-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

package org.citra.citra_emu.applets

import androidx.annotation.Keep
import java.io.Serializable
import org.citra.citra_emu.activities.EmulationActivity
import org.citra.citra_emu.fragments.MiiSelectorDialogFragment
import org.citra.citra_emu.fusion.Question

@Keep
object MiiSelector {
    lateinit var data: MiiSelectorData

    /** False if Android has started the app again and only the dialog is still there. */
    val isAsking get() = ::data.isInitialized

    private fun executeImpl(emulationActivity: EmulationActivity, config: MiiSelectorConfig) {
        val fragment = MiiSelectorDialogFragment.newInstance(config)
        fragment.show(emulationActivity.supportFragmentManager, "mii_selector")
    }

    @JvmStatic
    fun execute(config: MiiSelectorConfig): MiiSelectorData {
        data = MiiSelectorData(0, 0)
        Question.ask { executeImpl(it, config) }
        return data
    }

    @Keep
    class MiiSelectorConfig : Serializable {
        var enableCancelButton = false
        var title: String? = null
        var initiallySelectedMiiIndex: Long = 0

        // List of Miis to display. The Standard Mii is the last one and has no name yet
        lateinit var miiNames: Array<String>
        lateinit var miiAllowed: BooleanArray
    }

    class MiiSelectorData(var returnCode: Long, var index: Int)
}
