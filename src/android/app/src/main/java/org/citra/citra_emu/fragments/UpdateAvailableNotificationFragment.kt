// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

package org.citra.citra_emu.fragments

import android.app.Dialog
import android.content.DialogInterface
import android.content.Intent
import android.net.Uri
import android.os.Bundle
import androidx.core.os.bundleOf
import androidx.fragment.app.DialogFragment
import com.google.android.material.dialog.MaterialAlertDialogBuilder
import org.citra.citra_emu.R
import org.citra.citra_emu.utils.BuildUtil

class UpdateAvailableNotificationFragment : DialogFragment() {
    override fun onCreateDialog(savedInstanceState: Bundle?): Dialog {
        BuildUtil.assertNotGooglePlay()

        isCancelable = false

        val updateNotificationDescription =
            getString(R.string.update_available_description, requireArguments().getString(VERSION))

        return MaterialAlertDialogBuilder(requireContext())
            .setTitle(R.string.update_available)
            .setMessage(updateNotificationDescription)
            .setPositiveButton(android.R.string.ok) { _: DialogInterface, _: Int ->
                val intent = Intent(
                    Intent.ACTION_VIEW,
                    Uri.parse(getString(R.string.prerelease_channel_update_link))
                )
                startActivity(intent)
            }
            .setNegativeButton(android.R.string.cancel, null)
            .show()
    }

    companion object {
        const val TAG = "UpdateAvailableNotificationFragment"

        private const val VERSION = "version"

        // Android makes it anew itself at times, and needs it without parameters for that
        fun newInstance(version: String): UpdateAvailableNotificationFragment {
            BuildUtil.assertNotGooglePlay()
            return UpdateAvailableNotificationFragment().apply {
                arguments = bundleOf(VERSION to version)
            }
        }
    }
}
