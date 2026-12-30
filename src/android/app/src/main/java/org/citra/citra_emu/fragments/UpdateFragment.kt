// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

package org.citra.citra_emu.fragments

import android.app.Dialog
import android.content.ActivityNotFoundException
import android.content.DialogInterface
import android.content.Intent
import android.net.Uri
import android.os.Bundle
import android.os.SystemClock
import android.provider.Settings
import android.view.View
import androidx.appcompat.app.AlertDialog
import androidx.appcompat.widget.LinearLayoutCompat
import androidx.core.os.BundleCompat
import androidx.core.view.isVisible
import androidx.core.view.updateLayoutParams
import androidx.fragment.app.DialogFragment
import androidx.fragment.app.FragmentManager
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.lifecycleScope
import androidx.lifecycle.repeatOnLifecycle
import com.google.android.material.dialog.MaterialAlertDialogBuilder
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.collectLatest
import kotlinx.coroutines.launch
import org.citra.citra_emu.BuildConfig
import org.citra.citra_emu.R
import org.citra.citra_emu.databinding.DialogProgressBarBinding
import org.citra.citra_emu.features.updatechecker.Problem
import org.citra.citra_emu.features.updatechecker.Release
import org.citra.citra_emu.features.updatechecker.UpdateState
import org.citra.citra_emu.features.updatechecker.Updates
import org.citra.citra_emu.fusion.Links

/** The page about an update, from the question to the installation: it shows what [Updates] does */
class UpdateFragment : DialogFragment() {
    private val updater get() = Updates.updater
    private lateinit var progress: DialogProgressBarBinding

    /** When the page got the buttons that it has now */
    private var filledAt = 0L

    private class Choice(val text: Int, val isEnabled: Boolean = true, val action: () -> Unit)

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        if (savedInstanceState != null) {
            BundleCompat.getParcelable(savedInstanceState, KEY_RELEASE, Release::class.java)?.let {
                updater.restore(it, savedInstanceState.getBoolean(KEY_WAITED_FOR_PERMISSION))
            }
        }
        lifecycleScope.launch {
            repeatOnLifecycle(Lifecycle.State.RESUMED) {
                updater.isSeen.value = true
                try {
                    updater.state.collectLatest { show(it) }
                } finally {
                    updater.isSeen.value = false
                }
            }
        }
    }

    override fun onSaveInstanceState(outState: Bundle) {
        super.onSaveInstanceState(outState)
        val state = updater.state.value
        outState.putParcelable(KEY_RELEASE, state.release)
        outState.putBoolean(KEY_WAITED_FOR_PERMISSION, state is UpdateState.Permission)
    }

    override fun onCreateDialog(savedInstanceState: Bundle?): Dialog {
        progress = DialogProgressBarBinding.inflate(layoutInflater)
        progress.root.keepScreenOn = true
        // The dialog only has a place for what is not empty here
        return MaterialAlertDialogBuilder(requireContext())
            .setTitle(" ")
            .setMessage(" ")
            .setView(progress.root)
            .setPositiveButton(" ", null)
            .setNeutralButton(" ", null)
            .setNegativeButton(" ", null)
            .create()
            .apply { setCanceledOnTouchOutside(false) }
    }

    /** Back is the same as the button that ends it. */
    override fun onStart() {
        super.onStart()
        // On a low screen with large letters the text gives way, and not the buttons
        requireDialog().findViewById<View>(R.id.contentPanel)
            .updateLayoutParams<LinearLayoutCompat.LayoutParams> { weight = 1f }
    }

    override fun onCancel(dialog: DialogInterface) {
        super.onCancel(dialog)
        updater.cancel()
    }

    private suspend fun show(state: UpdateState) {
        val cancel = Choice(android.R.string.cancel) { updater.cancel() }
        val close = Choice(R.string.close) { updater.cancel() }
        when (state) {
            UpdateState.Idle -> dismiss()

            UpdateState.Asking -> {
                fill(
                    getString(R.string.update_check),
                    getString(R.string.update_asking),
                    no = cancel
                )
                showProgress(null)
            }

            UpdateState.Newest -> fill(
                getString(R.string.update_check),
                getString(R.string.update_newest, BuildConfig.GIT_VERSION),
                no = close
            )

            is UpdateState.Offer -> showOffer(state.release)

            is UpdateState.Downloading -> {
                fill(
                    getString(R.string.update_downloading, state.release.version),
                    getString(R.string.update_downloading_text),
                    no = cancel,
                    canGoBack = false
                )
                state.done.collect { done ->
                    showProgress(done, state.release.size)
                    delay(100)
                }
            }

            is UpdateState.Preparing -> {
                fill(
                    getString(R.string.update_preparing, state.release.version),
                    getString(R.string.update_preparing_text),
                    no = cancel,
                    canGoBack = false
                )
                showProgress(null)
            }

            is UpdateState.Permission -> {
                fill(
                    getString(R.string.update_permission),
                    getString(R.string.update_permission_text),
                    yes = Choice(R.string.continue_button) { openPermission() },
                    no = cancel
                )
                updater.goOnIfAllowed()
            }

            is UpdateState.Question -> updater.takeQuestion()?.let { startActivity(it) }

            is UpdateState.Installing -> {
                fill(
                    getString(R.string.update_installing, state.release.version),
                    getString(R.string.update_installing_text),
                    // Up to Android 13 a tap beside the question closes it, and nobody is told
                    yes = Choice(R.string.update_try_again) { updater.start(state.release) },
                    no = cancel
                )
                showProgress(null)
            }

            is UpdateState.Failed -> fill(
                getString(
                    if (state.release == null) R.string.update_check else R.string.update_failed
                ),
                getString(state.problem.text),
                yes = Choice(R.string.update_try_again) {
                    // If the file does not fit, GitHub may have another one by now
                    if (state.release == null || state.problem == Problem.WRONG_FILE ||
                        state.problem == Problem.BAD_ANSWER
                    ) {
                        updater.ask(Updates.withPrereleases)
                    } else {
                        updater.start(state.release)
                    }
                }.takeIf { state.problem != Problem.BAD_PACKAGE },
                other = Choice(R.string.update_downloads) {
                    Links.open(
                        requireContext(),
                        getString(R.string.prerelease_channel_update_link)
                    )
                },
                no = close
            )
        }
    }

    private suspend fun showOffer(release: Release) {
        Updates.offered = release.version
        val later = Choice(R.string.update_later) { updater.cancel() }
        val openPage = { Links.open(requireContext(), release.page) }
        var text = getString(R.string.update_offer, release.version, BuildConfig.GIT_VERSION)
        if (updater.isOurs) {
            text += "\n\n" + getString(R.string.update_offer_keeps)
        }
        if (!updater.canInstall(release)) {
            val why = if (updater.isOurs) R.string.update_only_page else R.string.update_other_key
            fill(
                getString(R.string.update_available),
                "$text\n\n${getString(why)}",
                yes = Choice(R.string.update_downloads, action = openPage),
                no = later
            )
            return
        }
        text += "\n\n" + getString(R.string.update_size, release.size / 1_000_000)
        while (true) {
            // The game or the recompiler may end while the page is open
            val obstacle = updater.obstacle
            fill(
                getString(R.string.update_available),
                if (obstacle == null) text else "$text\n\n${getString(obstacle)}",
                yes = Choice(R.string.update_now, obstacle == null) { updater.start(release) },
                other = Choice(R.string.whats_new, action = openPage),
                no = later
            )
            while (updater.obstacle == obstacle) {
                delay(1000)
            }
        }
    }

    private fun fill(
        title: String,
        message: String,
        yes: Choice? = null,
        other: Choice? = null,
        no: Choice,
        canGoBack: Boolean = true
    ) {
        val dialog = requireDialog() as AlertDialog
        dialog.setTitle(title)
        dialog.setMessage(message)
        setProgressVisible(false)
        isCancelable = canGoBack
        filledAt = SystemClock.elapsedRealtime()
        mapOf(
            DialogInterface.BUTTON_POSITIVE to yes,
            DialogInterface.BUTTON_NEUTRAL to other,
            DialogInterface.BUTTON_NEGATIVE to no
        ).forEach { (which, choice) ->
            dialog.getButton(which).apply {
                isVisible = choice != null
                if (choice != null) {
                    setText(choice.text)
                    isEnabled = choice.isEnabled
                    // This way a button does not close the dialog by itself
                    setOnClickListener {
                        // The second one of two fast presses was not meant for these buttons
                        if (SystemClock.elapsedRealtime() - filledAt >= 500) {
                            choice.action()
                        }
                    }
                }
            }
        }
    }

    private fun setProgressVisible(isVisible: Boolean) {
        // With the place around it, which is high even if it is empty
        requireDialog().findViewById<View>(R.id.customPanel)?.isVisible = isVisible
    }

    /** Null: nobody knows how long it takes. */
    private fun showProgress(done: Long?, size: Long = 0) {
        setProgressVisible(true)
        progress.progressText.isVisible = done != null
        progress.progressBar.isIndeterminate = done == null
        if (done != null) {
            progress.progressBar.max = 1000
            progress.progressBar.progress = (done * 1000 / size).toInt()
            progress.progressText.text =
                getString(R.string.update_amount, done / 1_000_000, size / 1_000_000)
        }
    }

    private fun openPermission() {
        try {
            startActivity(
                Intent(
                    Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES,
                    Uri.fromParts("package", requireContext().packageName, null)
                )
            )
        } catch (_: ActivityNotFoundException) {
            Links.open(requireContext(), getString(R.string.prerelease_channel_update_link))
        }
    }

    companion object {
        private const val TAG = "UpdateFragment"
        private const val KEY_RELEASE = "Release"
        private const val KEY_WAITED_FOR_PERMISSION = "WaitedForPermission"

        /** Offers a release that was found. */
        fun offer(manager: FragmentManager, release: Release) =
            open(manager) { Updates.updater.offer(release) }

        /** The player wants to know whether there is one. */
        fun ask(manager: FragmentManager) =
            open(manager) { Updates.updater.ask(Updates.withPrereleases) }

        private fun open(manager: FragmentManager, begin: () -> Unit) {
            if (!manager.isStateSaved && manager.findFragmentByTag(TAG) == null) {
                begin()
                UpdateFragment().show(manager, TAG)
            }
        }
    }
}
