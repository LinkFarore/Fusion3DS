// Copyright 2023-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

package org.citra.citra_emu.fragments

import android.annotation.SuppressLint
import android.app.ActivityManager
import android.content.Context
import android.content.DialogInterface
import android.content.Intent
import android.content.IntentFilter
import android.content.SharedPreferences
import android.content.res.Configuration
import android.net.Uri
import android.os.BatteryManager
import android.os.Build
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.os.ParcelFileDescriptor
import android.os.SystemClock
import android.text.Editable
import android.text.TextWatcher
import android.view.Gravity
import android.view.LayoutInflater
import android.view.MotionEvent
import android.view.Surface
import android.view.SurfaceHolder
import android.view.View
import android.view.ViewGroup
import android.widget.ImageView
import android.widget.PopupMenu
import android.widget.TextView
import android.widget.Toast
import androidx.activity.OnBackPressedCallback
import androidx.appcompat.app.AlertDialog
import androidx.coordinatorlayout.widget.CoordinatorLayout
import androidx.core.content.res.ResourcesCompat
import androidx.core.view.ViewCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.get
import androidx.drawerlayout.widget.DrawerLayout
import androidx.drawerlayout.widget.DrawerLayout.DrawerListener
import androidx.fragment.app.Fragment
import androidx.fragment.app.activityViewModels
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.lifecycleScope
import androidx.lifecycle.repeatOnLifecycle
import androidx.navigation.findNavController
import androidx.navigation.fragment.navArgs
import androidx.preference.PreferenceManager
import com.google.android.material.dialog.MaterialAlertDialogBuilder
import com.google.android.material.slider.Slider
import java.io.File
import kotlinx.coroutines.flow.collectLatest
import kotlinx.coroutines.launch
import org.citra.citra_emu.CitraApplication
import org.citra.citra_emu.EmulationNavigationDirections
import org.citra.citra_emu.NativeLibrary
import org.citra.citra_emu.R
import org.citra.citra_emu.activities.EmulationActivity
import org.citra.citra_emu.databinding.DialogCheckboxBinding
import org.citra.citra_emu.databinding.DialogSliderBinding
import org.citra.citra_emu.databinding.FragmentEmulationBinding
import org.citra.citra_emu.display.PortraitScreenLayout
import org.citra.citra_emu.display.ScreenAdjustmentUtil
import org.citra.citra_emu.display.ScreenLayout
import org.citra.citra_emu.display.SecondaryDisplayLayout
import org.citra.citra_emu.features.input.Hotkey
import org.citra.citra_emu.features.settings.model.BooleanSetting
import org.citra.citra_emu.features.settings.model.CitraSettings
import org.citra.citra_emu.features.settings.model.IntSetting
import org.citra.citra_emu.features.settings.ui.SettingsActivity
import org.citra.citra_emu.features.settings.utils.SettingsFile
import org.citra.citra_emu.fusion.LowerScreen
import org.citra.citra_emu.fusion.NewGames
import org.citra.citra_emu.fusion.Question
import org.citra.citra_emu.fusion.RecompiledSign
import org.citra.citra_emu.fusion.ScreenPieces
import org.citra.citra_emu.fusion.SlowGameWatch
import org.citra.citra_emu.fusion.SmallScreen
import org.citra.citra_emu.model.Game
import org.citra.citra_emu.utils.DirectoryInitialization
import org.citra.citra_emu.utils.DirectoryInitialization.DirectoryInitializationState
import org.citra.citra_emu.utils.DiskShaderCacheProgress
import org.citra.citra_emu.utils.EmulationLifecycleUtil
import org.citra.citra_emu.utils.EmulationMenuSettings
import org.citra.citra_emu.utils.GameHelper
import org.citra.citra_emu.utils.GameIconUtils
import org.citra.citra_emu.utils.Log
import org.citra.citra_emu.utils.TurboHelper
import org.citra.citra_emu.utils.ViewUtils
import org.citra.citra_emu.viewmodel.EmulationViewModel

class EmulationFragment :
    Fragment(),
    SurfaceHolder.Callback {
    private val preferences: SharedPreferences
        get() = PreferenceManager.getDefaultSharedPreferences(CitraApplication.appContext)

    private lateinit var emulationState: EmulationState
    private var perfStatsUpdater: Runnable? = null

    private val emulationActivity: EmulationActivity
        get() = (requireActivity() as EmulationActivity)

    private var _binding: FragmentEmulationBinding? = null
    private val binding get() = _binding!!

    private val args by navArgs<EmulationFragmentArgs>()

    private lateinit var game: Game
    private lateinit var screenAdjustmentUtil: ScreenAdjustmentUtil

    private val emulationViewModel: EmulationViewModel by activityViewModels()
    private val activeSettings get() = CitraSettings.activeSettings

    private val onPause = Runnable {
        // Fusion3DS: there can be a second page behind this one
        if (isResumed) {
            togglePause()
        }
    }
    private val onShutdown = Runnable { emulationState.stop() }
    private val onFastForward = Runnable { showFastForward() }
    private val onLowerScreen = Runnable { _binding?.surfaceInputOverlay?.forgetTouch() }

    /** Fusion3DS: asks what to do when "Enhanced" makes the game slow */
    private var slowGameWatch: SlowGameWatch? = null

    // Fusion3DS: a paused game goes on after loading a save state. The player saw nothing of it.
    private val onLoadState = Runnable {
        slowGameWatch?.restart()
        if (emulationState.isPaused) {
            togglePause()
        }
    }

    /** Fusion3DS: the question whether to close the game */
    private var exitDialog: AlertDialog? = null

    /** Fusion3DS: which start of a game this page shows. 0: it did not start, or was closed. */
    val run: Int
        get() = if (!::emulationState.isInitialized || emulationState.isClosed) {
            0
        } else {
            emulationState.run
        }

    override fun onAttach(context: Context) {
        super.onAttach(context)
        if (context is EmulationActivity) {
            NativeLibrary.setEmulationActivity(context)
        } else {
            throw IllegalStateException("EmulationFragment must have EmulationActivity parent")
        }
    }

    /**
     * Initialize anything that doesn't depend on the layout / views in here.
     */
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)

        // The game should have already been resolved and parsed by the Game Activity and stored in
        // the companion object, but otherwise parse it again
        val resolvedGame =
            EmulationActivity.processGame
                ?: GameHelper.getGameFromIntent(requireActivity(), requireActivity().intent)
        if (resolvedGame == null) {
            abortLaunch()
            return
        }
        game = resolvedGame

        // A cached fd:// path points at a descriptor the activity already closed, so open a live one
        // Fusion3DS: a game that goes on has its own
        val runToShow = emulationActivity.runToShow
        val uri = GameHelper.getLaunchUri(requireActivity().intent)
        var launchPath = game.path
        var gameFd: Int? = null
        if (runToShow == 0 && launchPath.startsWith("fd://")) {
            gameFd = uri?.let {
                requireContext().contentResolver.openFileDescriptor(it, "r")?.detachFd()
            }
            if (gameFd == null) {
                abortLaunch()
                return
            }
            launchPath = "fd://$gameFd"
        }

        val insertedCartridge = preferences.getString("insertedCartridge", "")
        NativeLibrary.setInsertedCartridge(insertedCartridge ?: "")

        if (runToShow == 0) {
            Log.info("[EmulationFragment] Starting application " + launchPath)
        }

        // So this fragment doesn't restart on configuration changes; i.e. rotation.
        retainInstance = true
        emulationState = EmulationState(launchPath, gameFd, uri, runToShow)
        screenAdjustmentUtil =
            ScreenAdjustmentUtil(
                requireContext(),
                requireActivity().windowManager
            )
        EmulationLifecycleUtil.addPauseResumeHook(onPause)
        EmulationLifecycleUtil.addShutdownHook(onShutdown)
    }

    private fun abortLaunch() {
        Toast.makeText(requireContext(), R.string.no_game_present, Toast.LENGTH_SHORT).show()
        requireActivity().finish()
    }

    override fun onCreateView(
        inflater: LayoutInflater,
        container: ViewGroup?,
        savedInstanceState: Bundle?
    ): View {
        _binding = FragmentEmulationBinding.inflate(inflater)
        binding.inGameMenu.menu.findItem(R.id.menu_secondary_screen_layout).isVisible =
            emulationActivity.secondaryDisplayManager.availableDisplays.isNotEmpty()
        binding.inGameMenu.menu.findItem(R.id.menu_landscape_screen_layout).isVisible =
            CitraApplication.appContext.resources.configuration.orientation !=
            Configuration.ORIENTATION_PORTRAIT
        binding.inGameMenu.menu.findItem(R.id.menu_portrait_screen_layout).isVisible =
            CitraApplication.appContext.resources.configuration.orientation ==
            Configuration.ORIENTATION_PORTRAIT
        return binding.root
    }

    // This is using the correct scope, lint is just acting up
    @SuppressLint("UnsafeRepeatOnLifecycleDetector")
    override fun onViewCreated(view: View, savedInstanceState: Bundle?) {
        super.onViewCreated(view, savedInstanceState)
        if (requireActivity().isFinishing) {
            return
        }
        binding.surfaceEmulation.holder.addCallback(this)
        binding.doneControlConfig.setOnClickListener {
            binding.doneControlConfig.visibility = View.GONE
            binding.surfaceInputOverlay.setIsInEditMode(false)
        }

        // Show/hide the "Stats" overlay
        updateShowPerformanceOverlay()

        val position = activeSettings.get(IntSetting.PERFORMANCE_OVERLAY_POSITION)
        updateStatsPosition(position)

        slowGameWatch = SlowGameWatch(binding.coordinatorLayout) {
            val isSeen = isResumed && emulationState.isRunning && !binding.drawerLayout.isOpen
            if (isSeen) run else 0
        }

        binding.drawerLayout.setDrawerLockMode(DrawerLayout.LOCK_MODE_LOCKED_CLOSED)
        binding.drawerLayout.addDrawerListener(object : DrawerListener {
            override fun onDrawerSlide(drawerView: View, slideOffset: Float) {
                binding.surfaceInputOverlay.dispatchTouchEvent(
                    MotionEvent.obtain(
                        SystemClock.uptimeMillis(),
                        SystemClock.uptimeMillis() + 100,
                        MotionEvent.ACTION_CANCEL,
                        0f,
                        0f,
                        0
                    )
                )
            }

            override fun onDrawerOpened(drawerView: View) {
                binding.drawerLayout.setDrawerLockMode(DrawerLayout.LOCK_MODE_UNLOCKED)
                binding.surfaceInputOverlay.isClickable = false
                binding.surfaceInputOverlay.isFocusable = false
                binding.surfaceInputOverlay.isFocusableInTouchMode = false
                showRecompiledSign()
            }

            override fun onDrawerClosed(drawerView: View) {
                binding.drawerLayout.setDrawerLockMode(EmulationMenuSettings.drawerLockMode)
                binding.surfaceInputOverlay.isClickable = true
                binding.surfaceInputOverlay.isFocusable = true
                binding.surfaceInputOverlay.isFocusableInTouchMode = true
                binding.surfaceInputOverlay.requestFocus()
            }

            override fun onDrawerStateChanged(newState: Int) {
                if (newState != DrawerLayout.STATE_IDLE && !binding.drawerLayout.isOpen) {
                    showGameEntries()
                }
            }
        })
        binding.inGameMenu.menu.findItem(R.id.menu_lock_drawer).apply {
            val titleId =
                if (EmulationMenuSettings.drawerLockMode == DrawerLayout.LOCK_MODE_LOCKED_CLOSED) {
                    R.string.unlock_drawer
                } else {
                    R.string.lock_drawer
                }
            val iconId =
                if (EmulationMenuSettings.drawerLockMode == DrawerLayout.LOCK_MODE_UNLOCKED) {
                    R.drawable.ic_unlocked
                } else {
                    R.drawable.ic_lock
                }

            title = getString(titleId)
            icon = ResourcesCompat.getDrawable(
                resources,
                iconId,
                requireContext().theme
            )
        }

        binding.inGameMenu.getHeaderView(0).apply {
            val titleView = findViewById<TextView>(R.id.text_game_title)
            val iconView = findViewById<ImageView>(R.id.game_icon)

            titleView.text = game.title

            GameIconUtils.loadGameIcon(requireActivity(), game, iconView)
        }

        binding.pausedSign.setOnClickListener { togglePause() }
        TurboHelper.onChange = onFastForward
        LowerScreen.onChange = onLowerScreen
        showFastForward()
        binding.inGameMenu.setNavigationItemSelectedListener {
            when (it.itemId) {
                R.id.menu_emulation_pause -> {
                    togglePause()
                    true
                }

                R.id.menu_fast_forward -> {
                    TurboHelper.toggleTurbo(true)
                    true
                }

                R.id.menu_emulation_savestates -> {
                    showSavestateMenu()
                    true
                }

                R.id.menu_overlay_options -> {
                    showOverlayMenu()
                    true
                }

                R.id.menu_amiibo -> {
                    showAmiiboMenu()
                    true
                }

                R.id.menu_landscape_screen_layout -> {
                    showLandscapeScreenLayoutMenu()
                    true
                }

                R.id.menu_portrait_screen_layout -> {
                    showPortraitScreenLayoutMenu()
                    true
                }

                R.id.menu_secondary_screen_layout -> {
                    showSecondaryScreenLayoutMenu()
                    true
                }

                R.id.menu_swap_screens -> {
                    screenAdjustmentUtil.swapScreen()
                    true
                }

                R.id.menu_rotate_upright -> {
                    screenAdjustmentUtil.toggleScreenUpright()
                    true
                }

                R.id.menu_lock_drawer -> {
                    when (EmulationMenuSettings.drawerLockMode) {
                        DrawerLayout.LOCK_MODE_UNLOCKED -> {
                            EmulationMenuSettings.drawerLockMode =
                                DrawerLayout.LOCK_MODE_LOCKED_CLOSED
                            it.title = resources.getString(R.string.unlock_drawer)
                            it.icon = ResourcesCompat.getDrawable(
                                resources,
                                R.drawable.ic_lock,
                                requireContext().theme
                            )
                        }

                        DrawerLayout.LOCK_MODE_LOCKED_CLOSED -> {
                            EmulationMenuSettings.drawerLockMode = DrawerLayout.LOCK_MODE_UNLOCKED
                            it.title = resources.getString(R.string.lock_drawer)
                            it.icon = ResourcesCompat.getDrawable(
                                resources,
                                R.drawable.ic_unlocked,
                                requireContext().theme
                            )
                        }
                    }
                    true
                }

                R.id.menu_cheats -> {
                    val action = EmulationNavigationDirections
                        .actionGlobalCheatsActivity(NativeLibrary.getRunningTitleId())
                    binding.root.findNavController().navigate(action)
                    true
                }

                R.id.menu_settings -> {
                    SettingsActivity.launch(
                        requireContext(),
                        SettingsFile.FILE_NAME_CONFIG,
                        null,
                        null
                    )

                    true
                }

                R.id.menu_application_settings -> {
                    val titleId = NativeLibrary.getRunningTitleId()

                    val gameId = String.format("%016X", titleId)
                    SettingsActivity.launch(
                        requireContext(),
                        SettingsFile.FILE_NAME_CONFIG,
                        gameId,
                        game.title
                    )

                    true
                }

                R.id.menu_multiplayer -> {
                    emulationActivity.displayMultiplayerDialog()
                    true
                }

                R.id.menu_exit -> {
                    // Fusion3DS: if the player had paused the game, it stays paused after Cancel
                    val wasPaused = emulationState.isPaused
                    if (!wasPaused) {
                        emulationState.pause()
                    }
                    exitDialog = MaterialAlertDialogBuilder(requireContext())
                        .setTitle(R.string.emulation_close_game)
                        .setMessage(R.string.emulation_close_game_message)
                        .setPositiveButton(android.R.string.ok) { _: DialogInterface?, _: Int ->
                            EmulationLifecycleUtil.closeGame()
                        }
                        .setNegativeButton(android.R.string.cancel) { d: DialogInterface, _: Int ->
                            d.cancel()
                        }
                        .setOnCancelListener {
                            if (!wasPaused) {
                                emulationState.unpause()
                            }
                        }
                        .show()
                    true
                }

                else -> true
            }
        }

        requireActivity().onBackPressedDispatcher.addCallback(
            viewLifecycleOwner,
            object : OnBackPressedCallback(true) {
                override fun handleOnBackPressed() {
                    if (!emulationViewModel.emulationStarted.value) {
                        return
                    }

                    if (binding.drawerLayout.isOpen) {
                        binding.drawerLayout.close()
                    } else {
                        binding.drawerLayout.open()
                    }
                }
            }
        )

        GameIconUtils.loadGameIcon(requireActivity(), game, binding.loadingImage)
        binding.loadingTitle.text = game.title

        viewLifecycleOwner.lifecycleScope.apply {
            launch {
                repeatOnLifecycle(Lifecycle.State.CREATED) {
                    emulationViewModel.shaderProgress.collectLatest {
                        if (it > 0 && it != emulationViewModel.totalShaders.value) {
                            binding.loadingProgressIndicator.isIndeterminate = false
                            binding.loadingProgressText.visibility = View.VISIBLE
                            binding.loadingProgressText.text = String.format(
                                "%d/%d",
                                emulationViewModel.shaderProgress.value,
                                emulationViewModel.totalShaders.value
                            )

                            if (it < binding.loadingProgressIndicator.max) {
                                binding.loadingProgressIndicator.progress = it
                            }
                        }

                        if (it == emulationViewModel.totalShaders.value) {
                            binding.loadingText.setText(R.string.loading)
                            binding.loadingProgressIndicator.isIndeterminate = true
                            binding.loadingProgressText.visibility = View.GONE
                        }
                    }
                }
            }
            launch {
                repeatOnLifecycle(Lifecycle.State.CREATED) {
                    emulationViewModel.totalShaders.collectLatest {
                        binding.loadingProgressIndicator.max = it
                    }
                }
            }
            launch {
                repeatOnLifecycle(Lifecycle.State.CREATED) {
                    emulationViewModel.shaderMessage.collectLatest {
                        if (it != "") {
                            binding.loadingText.text = it
                        }
                    }
                }
            }
            launch {
                repeatOnLifecycle(Lifecycle.State.CREATED) {
                    emulationViewModel.emulationStarted.collectLatest { started ->
                        if (started) {
                            ViewUtils.hideView(binding.loadingIndicator)
                            ViewUtils.showView(binding.surfaceInputOverlay)
                            binding.inGameMenu.menu.findItem(R.id.menu_emulation_savestates)
                                .setVisible(NativeLibrary.getSavestateInfo() != null)
                            binding.inGameMenu.menu.findItem(
                                R.id.menu_application_settings
                            ).isVisible =
                                NativeLibrary.getRunningTitleId() != 0L
                            showRecompiledSign()
                            NewGames.afterStart(requireContext(), game, run)
                            binding.drawerLayout.setDrawerLockMode(
                                EmulationMenuSettings.drawerLockMode
                            )
                        }
                    }
                }
            }
        }

        setInsets()
    }

    /** Fusion3DS: whether the game runs as recompiled code */
    private fun showRecompiledSign() {
        val line: TextView = binding.inGameMenu.getHeaderView(0).findViewById(R.id.text_game_runs)
        RecompiledSign.show(line, game, run)
    }

    fun isDrawerOpen(): Boolean = binding.drawerLayout.isOpen

    /** Fusion3DS: the page is about to show another game. */
    fun closeGame() {
        if (::emulationState.isInitialized) {
            emulationState.stop()
        }
    }

    private fun togglePause() {
        if (emulationState.isPaused) {
            emulationState.unpause()
        } else {
            emulationState.pause()
        }
        showPaused()
    }

    /** Fusion3DS: the menu and a sign on the screen show whether the game is paused. */
    private fun showPaused() {
        val paused = emulationState.isPaused
        binding.pausedSign.visibility = if (paused) View.VISIBLE else View.GONE
        binding.inGameMenu.menu.findItem(R.id.menu_emulation_pause)?.let { menuItem ->
            menuItem.setTitle(if (paused) R.string.resume_emulation else R.string.pause_emulation)
            menuItem.setIcon(if (paused) R.drawable.ic_play else R.drawable.ic_pause)
        }
    }

    /**
     * Fusion3DS: while a save state loads, nobody can say which game runs. If the screen is turned
     * then, the new menu begins without these two, so it asks again when it opens.
     */
    private fun showGameEntries() {
        val menu = binding.inGameMenu.menu
        val saveStates = menu.findItem(R.id.menu_emulation_savestates)
        if (!saveStates.isVisible) {
            saveStates.isVisible = NativeLibrary.getSavestateInfo() != null
        }
        val gameSettings = menu.findItem(R.id.menu_application_settings)
        if (!gameSettings.isVisible) {
            gameSettings.isVisible = NativeLibrary.getRunningTitleId() != 0L
        }
    }

    /** Fusion3DS: the menu offers the other speed, also after the touch button or a hotkey. */
    private fun showFastForward() {
        val menuItem = _binding?.inGameMenu?.menu?.findItem(R.id.menu_fast_forward) ?: return
        menuItem.setTitle(
            if (TurboHelper.isTurboSpeedEnabled()) {
                R.string.fast_forward_stop
            } else {
                R.string.fast_forward_start
            }
        )
    }

    override fun onResume() {
        super.onResume()
        if (!::emulationState.isInitialized) return
        NativeLibrary.setEmulationActivity(emulationActivity)
        EmulationLifecycleUtil.onLoadState = onLoadState
        if (!emulationState.isStopped) {
            // Fusion3DS: also a game that is still loading. If it is over, this does nothing, and
            // the activity closes the page.
            emulationState.resume()

            // Fusion3DS: it was through with loading while Android had taken the page away
            if (emulationState.isRunning && DiskShaderCacheProgress.isComplete &&
                !emulationViewModel.emulationStarted.value
            ) {
                emulationActivity.onEmulationStarted()
            }

            // If the overlay is enabled, we need to update the position if changed
            val position = activeSettings.get(IntSetting.PERFORMANCE_OVERLAY_POSITION)
            updateStatsPosition(position)

            showPaused()
            return
        }

        if (DirectoryInitialization.areCitraDirectoriesReady()) {
            emulationState.resume()
        } else {
            setupCitraDirectoriesThenStartEmulation()
        }
    }

    override fun onPause() {
        if (::emulationState.isInitialized) {
            emulationState.leave()
        }
        super.onPause()
    }

    override fun onDestroyView() {
        perfStatsUpdater?.let { perfStatsUpdateHandler.removeCallbacks(it) }
        perfStatsUpdater = null
        slowGameWatch?.stop()
        slowGameWatch = null
        if (TurboHelper.onChange === onFastForward) {
            TurboHelper.onChange = null
        }
        if (LowerScreen.onChange === onLowerScreen) {
            LowerScreen.onChange = null
        }
        // Fusion3DS: its OK would close the next game
        exitDialog?.dismiss()
        exitDialog = null
        super.onDestroyView()
    }

    override fun onDetach() {
        if (!isRemoving) {
            NativeLibrary.clearEmulationActivity(emulationActivity)
        }
        super.onDetach()
    }

    override fun onDestroy() {
        if (::emulationState.isInitialized && requireActivity().isFinishing) {
            emulationState.stop()
        }
        EmulationLifecycleUtil.removeHook(onPause)
        EmulationLifecycleUtil.removeHook(onShutdown)
        if (EmulationLifecycleUtil.onLoadState === onLoadState) {
            EmulationLifecycleUtil.onLoadState = null
        }
        if (::emulationState.isInitialized) {
            emulationState.closeUnusedFile()
        }
        super.onDestroy()
    }

    private fun setupCitraDirectoriesThenStartEmulation() {
        val directoryInitializationState = DirectoryInitialization.start()
        if (directoryInitializationState ===
            DirectoryInitializationState.CITRA_DIRECTORIES_INITIALIZED
        ) {
            emulationState.resume()
        } else if (directoryInitializationState ===
            DirectoryInitializationState.EXTERNAL_STORAGE_PERMISSION_NEEDED
        ) {
            Toast.makeText(context, R.string.write_permission_needed, Toast.LENGTH_SHORT)
                .show()
        } else if (directoryInitializationState ===
            DirectoryInitializationState.CANT_FIND_EXTERNAL_STORAGE
        ) {
            Toast.makeText(
                context,
                R.string.external_storage_not_mounted,
                Toast.LENGTH_SHORT
            ).show()
        }
    }

    private fun showSavestateMenu() {
        val popupMenu = PopupMenu(
            requireContext(),
            binding.inGameMenu.findViewById(R.id.menu_emulation_savestates)
        )

        popupMenu.menuInflater.inflate(R.menu.menu_savestates, popupMenu.menu)

        popupMenu.setOnMenuItemClickListener {
            when (it.itemId) {
                R.id.menu_emulation_save_state -> {
                    showStateSubmenu(true)
                    true
                }

                R.id.menu_emulation_load_state -> {
                    showStateSubmenu(false)
                    true
                }

                else -> true
            }
        }

        popupMenu.show()
    }

    private fun showStateSubmenu(isSaving: Boolean) {
        val savestates = NativeLibrary.getSavestateInfo()

        val popupMenu = PopupMenu(
            requireContext(),
            binding.inGameMenu.findViewById(R.id.menu_emulation_savestates)
        )

        popupMenu.menu.apply {
            for (i in 0 until NativeLibrary.SAVESTATE_SLOT_COUNT) {
                val slot = i
                var enableClick = isSaving
                val text = if (slot == NativeLibrary.QUICKSAVE_SLOT) {
                    getString(R.string.emulation_quicksave_slot)
                } else {
                    getString(R.string.emulation_empty_state_slot, slot)
                }

                add(text).setEnabled(enableClick).setOnMenuItemClickListener {
                    if (isSaving) {
                        val isTaken = NativeLibrary.saveState(slot)
                        Toast.makeText(
                            context,
                            getString(if (isTaken) R.string.saving else R.string.save_load_error),
                            Toast.LENGTH_SHORT
                        ).show()
                    } else {
                        NativeLibrary.loadState(slot)
                        onLoadState.run()
                        binding.drawerLayout.close()
                        Toast.makeText(
                            context,
                            getString(R.string.loading),
                            Toast.LENGTH_SHORT
                        ).show()
                    }
                    true
                }
            }
        }

        savestates?.forEach {
            var text: String
            if (it.slot == NativeLibrary.QUICKSAVE_SLOT) {
                text = getString(R.string.emulation_occupied_quicksave_slot, it.time)
            } else {
                text = getString(R.string.emulation_occupied_state_slot, it.slot, it.time)
            }
            popupMenu.menu.getItem(it.slot).setTitle(text).setEnabled(true)
        }

        popupMenu.show()
    }

    private fun showLoadStateSubmenu() {
        val savestates = NativeLibrary.getSavestateInfo()

        val popupMenu = PopupMenu(
            requireContext(),
            binding.inGameMenu.findViewById(R.id.menu_emulation_savestates)
        )

        popupMenu.menu.apply {
            for (i in 0 until NativeLibrary.SAVESTATE_SLOT_COUNT) {
                val slot = i + 1
                val text = getString(R.string.emulation_empty_state_slot, slot)
                add(text).setEnabled(false).setOnMenuItemClickListener {
                    NativeLibrary.loadState(slot)
                    true
                }
            }
        }

        savestates?.forEach {
            val text = getString(R.string.emulation_occupied_state_slot, it.slot, it.time)
            popupMenu.menu[it.slot - 1].setTitle(text).setEnabled(true)
        }

        popupMenu.show()
    }

    private fun displaySavestateWarning() {
        if (preferences.getBoolean("savestateWarningShown", false)) {
            return
        }

        val dialogCheckboxBinding = DialogCheckboxBinding.inflate(layoutInflater)
        MaterialAlertDialogBuilder(requireContext())
            .setTitle(R.string.savestates)
            .setMessage(R.string.savestate_warning_message)
            .setView(dialogCheckboxBinding.root)
            .setPositiveButton(android.R.string.ok) { _: DialogInterface?, _: Int ->
                preferences.edit()
                    .putBoolean("savestateWarningShown", dialogCheckboxBinding.checkBox.isChecked)
                    .apply()
            }
            .show()
    }

    private fun showOverlayMenu() {
        val popupMenu = PopupMenu(
            requireContext(),
            binding.inGameMenu.findViewById(R.id.menu_overlay_options)
        )

        popupMenu.menuInflater.inflate(R.menu.menu_overlay_options, popupMenu.menu)

        popupMenu.menu.apply {
            findItem(R.id.menu_show_overlay).isChecked = EmulationMenuSettings.showOverlay
            findItem(R.id.menu_performance_overlay_show).isChecked =
                activeSettings.get(BooleanSetting.PERF_OVERLAY_ENABLE)
            findItem(R.id.menu_haptic_feedback).isChecked = EmulationMenuSettings.hapticFeedback
            findItem(R.id.menu_emulation_joystick_rel_center).isChecked =
                EmulationMenuSettings.joystickRelCenter
            findItem(R.id.menu_emulation_dpad_slide_enable).isChecked =
                EmulationMenuSettings.dpadSlide
        }

        popupMenu.setOnMenuItemClickListener {
            when (it.itemId) {
                R.id.menu_show_overlay -> {
                    EmulationMenuSettings.showOverlay = !EmulationMenuSettings.showOverlay
                    binding.surfaceInputOverlay.refreshControls()
                    true
                }

                R.id.menu_performance_overlay_show -> {
                    activeSettings.setByCurrentState(
                        BooleanSetting.PERF_OVERLAY_ENABLE,
                        !activeSettings.get(BooleanSetting.PERF_OVERLAY_ENABLE)
                    )
                    SettingsFile.saveSetting(BooleanSetting.PERF_OVERLAY_ENABLE, activeSettings)
                    updateShowPerformanceOverlay()
                    true
                }

                R.id.menu_haptic_feedback -> {
                    EmulationMenuSettings.hapticFeedback = !EmulationMenuSettings.hapticFeedback
                    true
                }

                R.id.menu_emulation_edit_layout -> {
                    editControlsPlacement()
                    binding.drawerLayout.close()
                    true
                }

                R.id.menu_emulation_toggle_controls -> {
                    showToggleControlsDialog()
                    true
                }

                R.id.menu_emulation_adjust_scale_reset_all -> {
                    resetAllScales()
                    true
                }

                R.id.menu_emulation_adjust_scale -> {
                    showAdjustScaleDialog("controlScale")
                    true
                }

                R.id.menu_emulation_adjust_scale_button_a -> {
                    showAdjustScaleDialog("controlScale-" + NativeLibrary.ButtonType.BUTTON_A)
                    true
                }

                R.id.menu_emulation_adjust_scale_button_b -> {
                    showAdjustScaleDialog("controlScale-" + NativeLibrary.ButtonType.BUTTON_B)
                    true
                }

                R.id.menu_emulation_adjust_scale_button_x -> {
                    showAdjustScaleDialog("controlScale-" + NativeLibrary.ButtonType.BUTTON_X)
                    true
                }

                R.id.menu_emulation_adjust_scale_button_y -> {
                    showAdjustScaleDialog("controlScale-" + NativeLibrary.ButtonType.BUTTON_Y)
                    true
                }

                R.id.menu_emulation_adjust_scale_button_l -> {
                    showAdjustScaleDialog("controlScale-" + NativeLibrary.ButtonType.TRIGGER_L)
                    true
                }

                R.id.menu_emulation_adjust_scale_button_r -> {
                    showAdjustScaleDialog("controlScale-" + NativeLibrary.ButtonType.TRIGGER_R)
                    true
                }

                R.id.menu_emulation_adjust_scale_button_zl -> {
                    showAdjustScaleDialog("controlScale-" + NativeLibrary.ButtonType.BUTTON_ZL)
                    true
                }

                R.id.menu_emulation_adjust_scale_button_zr -> {
                    showAdjustScaleDialog("controlScale-" + NativeLibrary.ButtonType.BUTTON_ZR)
                    true
                }

                R.id.menu_emulation_adjust_scale_button_start -> {
                    showAdjustScaleDialog("controlScale-" + NativeLibrary.ButtonType.BUTTON_START)
                    true
                }

                R.id.menu_emulation_adjust_scale_button_select -> {
                    showAdjustScaleDialog("controlScale-" + NativeLibrary.ButtonType.BUTTON_SELECT)
                    true
                }

                R.id.menu_emulation_adjust_scale_controller_dpad -> {
                    showAdjustScaleDialog("controlScale-" + NativeLibrary.ButtonType.DPAD)
                    true
                }

                R.id.menu_emulation_adjust_scale_controller_circlepad -> {
                    showAdjustScaleDialog("controlScale-" + NativeLibrary.ButtonType.STICK_LEFT)
                    true
                }

                R.id.menu_emulation_adjust_scale_controller_c -> {
                    showAdjustScaleDialog("controlScale-" + NativeLibrary.ButtonType.STICK_C)
                    true
                }

                R.id.menu_emulation_adjust_scale_button_home -> {
                    showAdjustScaleDialog("controlScale-" + NativeLibrary.ButtonType.BUTTON_HOME)
                    true
                }

                R.id.menu_emulation_adjust_scale_button_swap -> {
                    showAdjustScaleDialog("controlScale-" + NativeLibrary.ButtonType.BUTTON_SWAP)
                    true
                }

                R.id.menu_emulation_adjust_scale_button_turbo -> {
                    showAdjustScaleDialog("controlScale-" + NativeLibrary.ButtonType.BUTTON_TURBO)
                    true
                }

                R.id.menu_emulation_adjust_scale_button_combo -> {
                    showAdjustScaleDialog("controlScale-" + Hotkey.COMBO_BUTTON.button)
                    true
                }

                R.id.menu_emulation_adjust_scale_button_lower_screen -> {
                    showAdjustScaleDialog("controlScale-" + Hotkey.LOWER_SCREEN_HOLD.button)
                    true
                }

                R.id.menu_emulation_adjust_opacity -> {
                    showAdjustOpacityDialog()
                    true
                }

                R.id.menu_emulation_joystick_rel_center -> {
                    EmulationMenuSettings.joystickRelCenter =
                        !EmulationMenuSettings.joystickRelCenter
                    true
                }

                R.id.menu_emulation_button_sliding -> {
                    showButtonSlidingMenu()
                    true
                }

                R.id.menu_emulation_dpad_slide_enable -> {
                    EmulationMenuSettings.dpadSlide = !EmulationMenuSettings.dpadSlide
                    true
                }

                R.id.menu_emulation_reset_overlay -> {
                    showResetOverlayDialog()
                    true
                }

                else -> true
            }
        }

        popupMenu.show()
    }

    private fun showAmiiboMenu() {
        val popupMenu = PopupMenu(
            requireContext(),
            binding.inGameMenu.findViewById(R.id.menu_amiibo)
        )

        popupMenu.menuInflater.inflate(R.menu.menu_amiibo_options, popupMenu.menu)

        popupMenu.setOnMenuItemClickListener {
            when (it.itemId) {
                R.id.menu_emulation_amiibo_load -> {
                    emulationActivity.openAmiiboFileLauncher.launch(false)
                    true
                }

                R.id.menu_emulation_amiibo_remove -> {
                    NativeLibrary.removeAmiibo()
                    true
                }

                else -> true
            }
        }

        popupMenu.show()
    }

    private fun showButtonSlidingMenu() {
        val editor = preferences.edit()

        val buttonSlidingModes = mutableListOf<String>()
        buttonSlidingModes.add(getString(R.string.emulation_button_sliding_disabled))
        buttonSlidingModes.add(getString(R.string.emulation_button_sliding_enabled))
        buttonSlidingModes.add(getString(R.string.emulation_button_sliding_alternative))

        MaterialAlertDialogBuilder(requireContext())
            .setTitle(R.string.emulation_button_sliding)
            .setSingleChoiceItems(
                buttonSlidingModes.toTypedArray(),
                EmulationMenuSettings.buttonSlide
            ) { _: DialogInterface?, which: Int ->
                EmulationMenuSettings.buttonSlide = which
            }
            .setPositiveButton(android.R.string.ok) { _: DialogInterface?, _: Int ->
                editor.apply()
            }
            .show()
    }

    private fun showLandscapeScreenLayoutMenu() {
        val popupMenu = PopupMenu(
            requireContext(),
            binding.inGameMenu.findViewById(R.id.menu_landscape_screen_layout)
        )

        popupMenu.menuInflater.inflate(R.menu.menu_landscape_screen_layout, popupMenu.menu)

        val layoutOptionMenuItem = when (activeSettings.get(IntSetting.SCREEN_LAYOUT)) {
            ScreenLayout.ORIGINAL.int ->
                R.id.menu_screen_layout_original

            ScreenLayout.SINGLE_SCREEN.int ->
                R.id.menu_screen_layout_single

            ScreenLayout.SIDE_SCREEN.int ->
                R.id.menu_screen_layout_sidebyside

            ScreenLayout.HYBRID_SCREEN.int ->
                R.id.menu_screen_layout_hybrid

            ScreenLayout.CUSTOM_LAYOUT.int ->
                R.id.menu_screen_layout_custom

            ScreenLayout.OVERLAY.int ->
                R.id.menu_screen_layout_overlay

            else -> R.id.menu_screen_layout_largescreen
        }
        popupMenu.menu.findItem(layoutOptionMenuItem).setChecked(true)
        val titleId = NativeLibrary.getRunningTitleId()
        popupMenu.menu.findItem(R.id.menu_ready_pieces).isVisible = ScreenPieces.hasReady(titleId)
        popupMenu.menu.findItem(R.id.menu_next_screen_page).isVisible = ScreenPieces.hasNextPage()

        popupMenu.setOnMenuItemClickListener {
            when (it.itemId) {
                R.id.menu_screen_layout_largescreen -> {
                    screenAdjustmentUtil.changeScreenOrientation(ScreenLayout.LARGE_SCREEN.int)
                    true
                }

                R.id.menu_screen_layout_single -> {
                    screenAdjustmentUtil.changeScreenOrientation(ScreenLayout.SINGLE_SCREEN.int)
                    true
                }

                R.id.menu_screen_layout_sidebyside -> {
                    screenAdjustmentUtil.changeScreenOrientation(ScreenLayout.SIDE_SCREEN.int)
                    true
                }

                R.id.menu_screen_layout_hybrid -> {
                    screenAdjustmentUtil.changeScreenOrientation(ScreenLayout.HYBRID_SCREEN.int)
                    true
                }

                R.id.menu_screen_layout_overlay -> {
                    screenAdjustmentUtil.changeScreenOrientation(ScreenLayout.OVERLAY.int)
                    true
                }

                R.id.menu_screen_layout_original -> {
                    screenAdjustmentUtil.changeScreenOrientation(ScreenLayout.ORIGINAL.int)
                    true
                }

                R.id.menu_screen_layout_custom -> {
                    Toast.makeText(
                        requireContext(),
                        R.string.emulation_adjust_custom_layout,
                        Toast.LENGTH_LONG
                    ).show()
                    screenAdjustmentUtil.changeScreenOrientation(ScreenLayout.CUSTOM_LAYOUT.int)
                    true
                }

                R.id.menu_ready_pieces -> {
                    ScreenPieces.useReady(requireContext(), titleId)
                    true
                }

                R.id.menu_next_screen_page -> {
                    NativeLibrary.showScreenPage(-1)
                    true
                }

                else -> true
            }
        }

        popupMenu.show()
    }

    private fun showPortraitScreenLayoutMenu() {
        val popupMenu = PopupMenu(
            requireContext(),
            binding.inGameMenu.findViewById(R.id.menu_portrait_screen_layout)
        )

        popupMenu.menuInflater.inflate(R.menu.menu_portrait_screen_layout, popupMenu.menu)

        val layoutOptionMenuItem = when (activeSettings.get(IntSetting.PORTRAIT_SCREEN_LAYOUT)) {
            PortraitScreenLayout.TOP_FULL_WIDTH.int ->
                R.id.menu_portrait_layout_top_full

            PortraitScreenLayout.ORIGINAL.int ->
                R.id.menu_portrait_layout_original

            PortraitScreenLayout.CUSTOM_PORTRAIT_LAYOUT.int ->
                R.id.menu_portrait_layout_custom

            else ->
                R.id.menu_portrait_layout_top_full
        }

        popupMenu.menu.findItem(layoutOptionMenuItem).setChecked(true)

        popupMenu.setOnMenuItemClickListener {
            when (it.itemId) {
                R.id.menu_portrait_layout_top_full -> {
                    screenAdjustmentUtil.changePortraitOrientation(
                        PortraitScreenLayout.TOP_FULL_WIDTH.int
                    )
                    true
                }

                R.id.menu_portrait_layout_original -> {
                    screenAdjustmentUtil.changePortraitOrientation(
                        PortraitScreenLayout.ORIGINAL.int
                    )
                    true
                }

                R.id.menu_portrait_layout_custom -> {
                    Toast.makeText(
                        requireContext(),
                        R.string.emulation_adjust_custom_layout,
                        Toast.LENGTH_LONG
                    ).show()
                    screenAdjustmentUtil.changePortraitOrientation(
                        PortraitScreenLayout.CUSTOM_PORTRAIT_LAYOUT.int
                    )
                    true
                }

                else -> true
            }
        }

        popupMenu.show()
    }

    private fun showSecondaryScreenLayoutMenu() {
        val popupMenu = PopupMenu(
            requireContext(),
            binding.inGameMenu.findViewById(R.id.menu_secondary_screen_layout)
        )
        popupMenu.menuInflater.inflate(R.menu.menu_secondary_screen_layout, popupMenu.menu)

        val selectedLayout = activeSettings.get(IntSetting.SECONDARY_DISPLAY_LAYOUT)
        val chooserMenu = popupMenu.menu.findItem(R.id.menu_secondary_choose)
        val enableSecondaryCheckbox = popupMenu.menu.findItem(R.id.menu_enable_secondary_layout)
        chooserMenu?.subMenu?.removeGroup(R.id.menu_secondary_management_display_group)
        val displays =
            emulationActivity.secondaryDisplayManager.availableDisplays

        if (selectedLayout == SecondaryDisplayLayout.NONE.int ||
            !activeSettings.get(BooleanSetting.ENABLE_SECONDARY_DISPLAY)
        ) {
            activeSettings.setByCurrentState(BooleanSetting.ENABLE_SECONDARY_DISPLAY, false)
            enableSecondaryCheckbox.isChecked = false
            chooserMenu.isVisible = false
            popupMenu.menu.setGroupEnabled(R.id.menu_secondary_layout_group, false)
        } else {
            popupMenu.menu.setGroupEnabled(R.id.menu_secondary_layout_group, true)
            chooserMenu.isVisible = (displays.size > 1)
        }
        val layoutOptionMenuItem = when (selectedLayout) {
            SecondaryDisplayLayout.NONE.int ->
                R.id.menu_secondary_layout_opposite

            SecondaryDisplayLayout.REVERSE_PRIMARY.int ->
                R.id.menu_secondary_layout_opposite

            SecondaryDisplayLayout.TOP_SCREEN.int ->
                R.id.menu_secondary_layout_top

            SecondaryDisplayLayout.BOTTOM_SCREEN.int ->
                R.id.menu_secondary_layout_bottom

            SecondaryDisplayLayout.HYBRID.int ->
                R.id.menu_secondary_layout_hybrid

            SecondaryDisplayLayout.LARGE_SCREEN.int ->
                R.id.menu_secondary_layout_largescreen

            SecondaryDisplayLayout.ORIGINAL.int ->
                R.id.menu_secondary_layout_original

            else ->
                R.id.menu_secondary_layout_side_by_side
        }
        popupMenu.menu.findItem(layoutOptionMenuItem).isChecked = true
        // Add the available secondary displays to the display chooser list
        // Use the display ID as the menu ID - since generated menu IDs are all > 1,000,000 this
        // *should* result in unique ids
        if (displays.size > 1 && selectedLayout != SecondaryDisplayLayout.NONE.int) {
            val current = emulationActivity.secondaryDisplayManager.currentDisplayId
            chooserMenu.isVisible = true
            displays.forEachIndexed { index, display ->
                chooserMenu?.subMenu?.add(
                    R.id.menu_secondary_management_display_group,
                    display.displayId,
                    index,
                    "Display ${display.displayId} - ${display.name}"
                )?.apply {
                    isChecked = (display.displayId == current)
                }
            }
            chooserMenu.subMenu?.setGroupCheckable(
                R.id.menu_secondary_management_display_group,
                true,
                true
            )
        }

        popupMenu.setOnMenuItemClickListener {
            when (it.itemId) {
                R.id.menu_enable_secondary_layout -> {
                    if (!it.isChecked) {
                        screenAdjustmentUtil.enableSecondaryDisplay(selectedLayout)
                    } else {
                        screenAdjustmentUtil.disableSecondaryDisplay()
                    }
                    emulationActivity.secondaryDisplayManager.updateDisplay()
                    showSecondaryScreenLayoutMenu() // reopen menu to get new behaviors
                    true
                }

                R.id.menu_secondary_layout_opposite -> {
                    screenAdjustmentUtil.changeSecondaryOrientation(
                        SecondaryDisplayLayout.REVERSE_PRIMARY.int
                    )
                    true
                }

                R.id.menu_secondary_layout_top -> {
                    screenAdjustmentUtil.changeSecondaryOrientation(
                        SecondaryDisplayLayout.TOP_SCREEN.int
                    )
                    true
                }

                R.id.menu_secondary_layout_bottom -> {
                    screenAdjustmentUtil.changeSecondaryOrientation(
                        SecondaryDisplayLayout.BOTTOM_SCREEN.int
                    )
                    true
                }

                R.id.menu_secondary_layout_side_by_side -> {
                    screenAdjustmentUtil.changeSecondaryOrientation(
                        SecondaryDisplayLayout.SIDE_BY_SIDE.int
                    )
                    true
                }

                R.id.menu_secondary_layout_hybrid -> {
                    screenAdjustmentUtil.changeSecondaryOrientation(
                        SecondaryDisplayLayout.HYBRID.int
                    )
                    true
                }

                R.id.menu_secondary_layout_original -> {
                    screenAdjustmentUtil.changeSecondaryOrientation(
                        SecondaryDisplayLayout.ORIGINAL.int
                    )
                    true
                }

                R.id.menu_secondary_layout_largescreen -> {
                    screenAdjustmentUtil.changeSecondaryOrientation(
                        SecondaryDisplayLayout.LARGE_SCREEN.int
                    )
                    true
                }

                R.id.menu_secondary_choose -> {
                    true
                }

                else -> {
                    // display ID selection
                    // If we are clicking on a menu item that isn't one of the options above, it must
                    // be one of the dynamically generated menu items added to the secondary display
                    // choice list.
                    emulationActivity.secondaryDisplayManager.preferredDisplayId = it.itemId
                    emulationActivity.secondaryDisplayManager.updateDisplay()
                    true
                }
            }
        }
        popupMenu.show()
    }

    private fun editControlsPlacement() {
        if (binding.surfaceInputOverlay.isInEditMode) {
            binding.doneControlConfig.visibility = View.GONE
            binding.surfaceInputOverlay.setIsInEditMode(false)
        } else {
            binding.doneControlConfig.visibility = View.VISIBLE
            binding.surfaceInputOverlay.setIsInEditMode(true)
        }
    }

    private fun showToggleControlsDialog() {
        val editor = preferences.edit()
        val enabledButtons = BooleanArray(18)
        enabledButtons.forEachIndexed { i: Int, _: Boolean ->
            // Buttons that are disabled by default
            var defaultValue = true
            when (i) {
                // TODO: Remove these magic numbers
                6, 7, 12, 13, 14, 15, 16, 17 -> defaultValue = false
            }
            enabledButtons[i] = preferences.getBoolean("buttonToggle$i", defaultValue)
        }

        val dialog = MaterialAlertDialogBuilder(requireContext())
            .setTitle(R.string.emulation_toggle_controls)
            .setMultiChoiceItems(
                R.array.n3dsButtons,
                enabledButtons
            ) { _: DialogInterface?, indexSelected: Int, isChecked: Boolean ->
                editor.putBoolean("buttonToggle$indexSelected", isChecked)
            }
            .setPositiveButton(android.R.string.ok) { _: DialogInterface?, _: Int ->
                editor.apply()
                binding.surfaceInputOverlay.refreshControls()
            }
            .show()

        // Band-aid fix for strange dialog flickering issue
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            val displayMetrics = requireActivity().windowManager.currentWindowMetrics
            val displayHeight = displayMetrics.bounds.height()
            // The layout visually breaks if we try to set the height directly rather than like this.
            // Why? Fuck you, that's why!
            val newAttributes = dialog.window?.attributes
            newAttributes?.height = (displayHeight * 0.85f).toInt()
            dialog.window?.attributes = newAttributes
        }
    }

    private fun showAdjustScaleDialog(target: String) {
        val sliderBinding = DialogSliderBinding.inflate(layoutInflater)

        sliderBinding.apply {
            val sliderStart = 50
            val sliderMin = 0
            val sliderMax = 150
            slider.valueFrom = sliderMin.toFloat()
            slider.valueTo = sliderMax.toFloat()
            slider.value = preferences.getInt(target, sliderStart)
                .toFloat()
                .coerceIn(slider.valueFrom..slider.valueTo)
            @SuppressLint("SetTextI18n")
            textValue.setText((slider.value + sliderStart).toInt().toString())
            textValue.addTextChangedListener(object : TextWatcher {
                override fun afterTextChanged(s: Editable) {
                    val value = s.toString().toIntOrNull()
                    val realValue = value?.minus(sliderStart)
                    if (realValue == null || realValue < sliderMin || realValue > sliderMax) {
                        textInput.error = "Inappropriate Value"
                    } else {
                        textInput.error = null
                        slider.value = realValue.toFloat()
                    }
                }

                override fun beforeTextChanged(p0: CharSequence?, p1: Int, p2: Int, p3: Int) {}
                override fun onTextChanged(p0: CharSequence?, p1: Int, p2: Int, p3: Int) {}
            })
            slider.addOnChangeListener(
                Slider.OnChangeListener {
                        slider: Slider,
                        progress: Float,
                        _: Boolean
                    ->
                    if (textValue.text.toString() !=
                        (slider.value + sliderStart).toInt().toString()
                    ) {
                        textValue.setText((slider.value + sliderStart).toInt().toString())
                        textValue.setSelection(textValue.length())
                        setControlScale(slider.value.toInt(), target)
                    }
                }
            )
            textInput.suffixText = "%"
        }
        val previousProgress = sliderBinding.slider.value.toInt()

        MaterialAlertDialogBuilder(requireContext())
            .setTitle(R.string.emulation_control_scale)
            .setView(sliderBinding.root)
            .setNegativeButton(android.R.string.cancel) { _: DialogInterface?, _: Int ->
                setControlScale(previousProgress, target)
            }
            .setPositiveButton(android.R.string.ok) { _: DialogInterface?, _: Int ->
                setControlScale(sliderBinding.slider.value.toInt(), target)
            }
            .setNeutralButton(R.string.slider_default) { _: DialogInterface?, _: Int ->
                setControlScale(50, target)
            }
            .show()
    }

    private fun showAdjustOpacityDialog() {
        val sliderBinding = DialogSliderBinding.inflate(layoutInflater)

        sliderBinding.apply {
            slider.valueFrom = 0f
            slider.valueTo = 100f
            slider.value = preferences.getInt("controlOpacity", 50).toFloat()
            textValue.setText(slider.value.toInt().toString())

            textValue.addTextChangedListener(object : TextWatcher {
                override fun afterTextChanged(s: Editable) {
                    val value = s.toString().toIntOrNull()
                    if (value == null || value < slider.valueFrom || value > slider.valueTo) {
                        textInput.error = "Inappropriate Value"
                    } else {
                        textInput.error = null
                        slider.value = value.toFloat()
                    }
                }

                override fun beforeTextChanged(p0: CharSequence?, p1: Int, p2: Int, p3: Int) {}
                override fun onTextChanged(p0: CharSequence?, p1: Int, p2: Int, p3: Int) {}
            })

            slider.addOnChangeListener { _: Slider, value: Float, _: Boolean ->

                if (textValue.text.toString() != slider.value.toInt().toString()) {
                    textValue.setText(slider.value.toInt().toString())
                    textValue.setSelection(textValue.length())
                    setControlOpacity(slider.value.toInt())
                }
            }

            textInput.suffixText = "%"
        }
        val previousProgress = sliderBinding.slider.value.toInt()

        MaterialAlertDialogBuilder(requireContext())
            .setTitle(R.string.emulation_control_opacity)
            .setView(sliderBinding.root)
            .setNegativeButton(android.R.string.cancel) { _: DialogInterface?, _: Int ->
                setControlOpacity(previousProgress)
            }
            .setPositiveButton(android.R.string.ok) { _: DialogInterface?, _: Int ->
                setControlOpacity(sliderBinding.slider.value.toInt())
            }
            .setNeutralButton(R.string.slider_default) { _: DialogInterface?, _: Int ->
                setControlOpacity(50)
            }
            .show()
    }

    private fun setControlScale(scale: Int, target: String) {
        preferences.edit()
            .putInt(target, scale)
            .apply()
        binding.surfaceInputOverlay.refreshControls()
    }

    private fun resetScale(target: String) {
        preferences.edit().putInt(
            target,
            50
        ).apply()
    }

    private fun resetAllScales() {
        resetScale("controlScale")
        resetScale("controlScale-" + NativeLibrary.ButtonType.BUTTON_A)
        resetScale("controlScale-" + NativeLibrary.ButtonType.BUTTON_B)
        resetScale("controlScale-" + NativeLibrary.ButtonType.BUTTON_X)
        resetScale("controlScale-" + NativeLibrary.ButtonType.BUTTON_Y)
        resetScale("controlScale-" + NativeLibrary.ButtonType.TRIGGER_L)
        resetScale("controlScale-" + NativeLibrary.ButtonType.TRIGGER_R)
        resetScale("controlScale-" + NativeLibrary.ButtonType.BUTTON_ZL)
        resetScale("controlScale-" + NativeLibrary.ButtonType.BUTTON_ZR)
        resetScale("controlScale-" + NativeLibrary.ButtonType.BUTTON_START)
        resetScale("controlScale-" + NativeLibrary.ButtonType.BUTTON_SELECT)
        resetScale("controlScale-" + NativeLibrary.ButtonType.DPAD)
        resetScale("controlScale-" + NativeLibrary.ButtonType.STICK_LEFT)
        resetScale("controlScale-" + NativeLibrary.ButtonType.STICK_C)
        resetScale("controlScale-" + NativeLibrary.ButtonType.BUTTON_HOME)
        resetScale("controlScale-" + NativeLibrary.ButtonType.BUTTON_SWAP)
        resetScale("controlScale-" + NativeLibrary.ButtonType.BUTTON_TURBO)
        resetScale("controlScale-" + Hotkey.COMBO_BUTTON.button)
        resetScale("controlScale-" + Hotkey.LOWER_SCREEN_HOLD.button)
        binding.surfaceInputOverlay.refreshControls()
    }

    private fun setControlOpacity(opacity: Int) {
        preferences.edit()
            .putInt("controlOpacity", opacity)
            .apply()
        binding.surfaceInputOverlay.refreshControls()
    }

    private fun showResetOverlayDialog() {
        MaterialAlertDialogBuilder(requireContext())
            .setTitle(getString(R.string.emulation_touch_overlay_reset))
            .setPositiveButton(android.R.string.ok) { _: DialogInterface?, _: Int ->
                resetInputOverlay()
            }
            .setNegativeButton(android.R.string.cancel, null)
            .show()
    }

    private fun resetInputOverlay() {
        resetAllScales()
        preferences.edit()
            .putInt("controlOpacity", 50)
            .apply()

        val editor = preferences.edit()
        // TODO: This code sucks balls. We need to do this differently. -OS
        for (i in 0 until 18) {
            var defaultValue = true
            when (i) {
                6, 7, 12, 13, 14, 15, 16, 17 -> defaultValue = false
            }
            editor.putBoolean("buttonToggle$i", defaultValue)
        }
        editor.apply()

        binding.surfaceInputOverlay.resetButtonPlacement()
        SmallScreen.reset()
    }

    fun updateShowPerformanceOverlay() {
        if (perfStatsUpdater != null) {
            perfStatsUpdateHandler.removeCallbacks(perfStatsUpdater!!)
        }

        if (activeSettings.get(BooleanSetting.PERF_OVERLAY_ENABLE)) {
            @Suppress("UnusedVariable")
            val systemFps = 0
            val fps = 1
            val speed = 2
            val frametime = 3
            val timeSvc = 4
            val timeIpc = 5
            val timeGpu = 6
            val timeSwap = 7
            val timeRem = 8
            perfStatsUpdater = Runnable {
                val sb = StringBuilder()
                val perfStats = NativeLibrary.getPerfStats()
                val dividerString = "\u00A0\u2502 "
                if (perfStats[fps] > 0) {
                    if (activeSettings.get(BooleanSetting.PERF_OVERLAY_SHOW_FPS)) {
                        sb.append(String.format("FPS:\u00A0%d", (perfStats[fps] + 0.5).toInt()))
                    }

                    if (activeSettings.get(BooleanSetting.PERF_OVERLAY_SHOW_FRAMETIME)) {
                        if (sb.isNotEmpty()) sb.append(dividerString)
                        sb.append(
                            String.format(
                                "Frame:\u00A0%.1fms (GPU: [CMD:\u00A0%.1fms SWP:\u00A0%.1fms] IPC:\u00A0%.1fms SVC:\u00A0%.1fms Rem:\u00A0%.1fms)",
                                (perfStats[frametime] * 1000.0f).toFloat(),
                                (perfStats[timeGpu] * 1000.0f).toFloat(),
                                (perfStats[timeSwap] * 1000.0f).toFloat(),
                                (perfStats[timeIpc] * 1000.0f).toFloat(),
                                (perfStats[timeSvc] * 1000.0f).toFloat(),
                                (perfStats[timeRem] * 1000.0f).toFloat()
                            )
                        )
                    }

                    if (activeSettings.get(BooleanSetting.PERF_OVERLAY_SHOW_SPEED)) {
                        if (sb.isNotEmpty()) sb.append(dividerString)
                        sb.append(
                            String.format(
                                "Speed:\u00A0%d%%",
                                (perfStats[speed] * 100.0 + 0.5).toInt()
                            )
                        )
                    }

                    if (activeSettings.get(BooleanSetting.PERF_OVERLAY_SHOW_APP_RAM_USAGE)) {
                        if (sb.isNotEmpty()) sb.append(dividerString)
                        val appRamUsage =
                            File("/proc/self/statm").readLines()[0].split(' ')[1].toLong() * 4096 /
                                1000000
                        sb.append("Process\u00A0RAM:\u00A0$appRamUsage\u00A0MB")
                    }

                    if (activeSettings.get(BooleanSetting.PERF_OVERLAY_SHOW_AVAILABLE_RAM)) {
                        if (sb.isNotEmpty()) sb.append(dividerString)
                        context?.let { ctx ->
                            val activityManager =
                                ctx.getSystemService(Context.ACTIVITY_SERVICE) as ActivityManager
                            val memInfo = ActivityManager.MemoryInfo()
                            activityManager.getMemoryInfo(memInfo)
                            val megabyteBytes = 1048576L
                            val availableRam = memInfo.availMem / megabyteBytes
                            sb.append("Available\u00A0RAM:\u00A0$availableRam\u00A0MB")
                        }
                    }

                    if (activeSettings.get(BooleanSetting.PERF_OVERLAY_SHOW_BATTERY_TEMP)) {
                        if (sb.isNotEmpty()) sb.append(dividerString)
                        val batteryTemp = getBatteryTemperature()
                        val tempF = celsiusToFahrenheit(batteryTemp)
                        sb.append(String.format("%.1f°C/%.1f°F", batteryTemp, tempF))
                    }

                    if (activeSettings.get(BooleanSetting.PERF_OVERLAY_BACKGROUND)) {
                        binding.performanceOverlayShowText.setBackgroundResource(
                            R.color.transparent_black
                        )
                    } else {
                        binding.performanceOverlayShowText.setBackgroundResource(0)
                    }

                    binding.performanceOverlayShowText.text = sb.toString()
                }
                perfStatsUpdateHandler.postDelayed(perfStatsUpdater!!, 1000)
            }
            perfStatsUpdateHandler.post(perfStatsUpdater!!)
            binding.performanceOverlayShowText.visibility = View.VISIBLE
        } else {
            binding.performanceOverlayShowText.visibility = View.GONE
        }
    }

    private fun updateStatsPosition(position: Int) {
        val params =
            binding.performanceOverlayShowText.layoutParams as CoordinatorLayout.LayoutParams
        val padding = (20 * resources.displayMetrics.density).toInt() // 20dp
        params.setMargins(padding, 0, padding, 0)

        when (position) {
            0 -> {
                params.gravity = (Gravity.TOP or Gravity.START)
            }

            1 -> {
                params.gravity = (Gravity.TOP or Gravity.CENTER_HORIZONTAL)
            }

            2 -> {
                params.gravity = (Gravity.TOP or Gravity.END)
            }

            3 -> {
                params.gravity = (Gravity.BOTTOM or Gravity.START)
            }

            4 -> {
                params.gravity = (Gravity.BOTTOM or Gravity.CENTER_HORIZONTAL)
            }

            5 -> {
                params.gravity = (Gravity.BOTTOM or Gravity.END)
            }
        }

        binding.performanceOverlayShowText.layoutParams = params
    }

    private fun getBatteryTemperature(): Float {
        try {
            val batteryIntent =
                requireContext().registerReceiver(null, IntentFilter(Intent.ACTION_BATTERY_CHANGED))
            // Temperature in tenths of a degree Celsius
            val temperature = batteryIntent?.getIntExtra(BatteryManager.EXTRA_TEMPERATURE, 0) ?: 0
            // Convert to degrees Celsius
            return temperature / 10.0f
        } catch (e: Exception) {
            return 0.0f
        }
    }

    private fun celsiusToFahrenheit(celsius: Float): Float = (celsius * 9 / 5) + 32

    override fun surfaceCreated(holder: SurfaceHolder) {
        // We purposely don't do anything here.
        // All work is done in surfaceChanged, which we are guaranteed to get even for surface creation.
    }

    override fun surfaceChanged(holder: SurfaceHolder, format: Int, width: Int, height: Int) {
        Log.debug("[EmulationFragment] Surface changed. Resolution: " + width + "x" + height)
        emulationState.newSurface(holder.surface)
    }

    override fun surfaceDestroyed(holder: SurfaceHolder) {
        emulationState.clearSurface()
    }

    private val applyCutoutInsets: (View, WindowInsetsCompat) -> WindowInsetsCompat = {
            v,
            windowInsets
        ->
        val cutout = windowInsets.displayCutout
        val mlp = v.layoutParams as ViewGroup.MarginLayoutParams?
        mlp?.setMargins(
            cutout?.safeInsetLeft ?: 0,
            cutout?.safeInsetTop ?: 0,
            cutout?.safeInsetRight ?: 0,
            cutout?.safeInsetBottom ?: 0
        )
        windowInsets
    }

    private fun setInsets() {
        if (!activeSettings.get(BooleanSetting.EXPAND_TO_CUTOUT_AREA)) {
            ViewCompat.setOnApplyWindowInsetsListener(binding.surfaceEmulation, applyCutoutInsets)
        }
        ViewCompat.setOnApplyWindowInsetsListener(binding.surfaceInputOverlay, applyCutoutInsets)
        ViewCompat.setOnApplyWindowInsetsListener(
            binding.performanceOverlayShowText,
            applyCutoutInsets
        )
        ViewCompat.setOnApplyWindowInsetsListener(binding.inGameMenu, applyCutoutInsets)
    }

    private class EmulationState(
        private val gamePath: String,
        /** Fusion3DS: the open file of an fd:// path. The thread of the game closes it. */
        private var gameFd: Int?,
        private val launchUri: Uri?,
        run: Int
    ) {
        /** Fusion3DS: which start of a game it is, see NativeLibrary.prepareRun. 0: none yet */
        @get:Synchronized
        var run = run
            private set

        // Fusion3DS: a page that Android made anew takes over the game, which pauses meanwhile.
        private var state = if (run == 0) State.STOPPED else State.PAUSED
        private var surface: Surface? = null

        /**
         * Fusion3DS: a game only starts or goes on while its page is in front. A surface can come
         * when the player is just leaving.
         */
        private var isInFront = false

        @get:Synchronized
        val isStopped: Boolean
            get() = state == State.STOPPED

        @get:Synchronized
        val isPaused: Boolean
            // Getters for the current state
            get() = state == State.PAUSED

        @get:Synchronized
        val isRunning: Boolean
            get() = state == State.RUNNING

        /** Fusion3DS: this page has closed its game. Nothing starts it again. */
        @get:Synchronized
        val isClosed: Boolean
            get() = state == State.CLOSED

        /** Fusion3DS: the same, or the game ended, or another page has started one. */
        private val isOver: Boolean
            get() = isClosed || (!isStopped && !NativeLibrary.isRunWanted(run))

        @Synchronized
        fun stop() {
            if (isOver) {
                Log.warning("[EmulationFragment] Stop called while already stopped.")
            } else {
                Log.debug("[EmulationFragment] Stopping emulation.")
            }
            state = State.CLOSED
            NativeLibrary.stopEmulation(run)
            Question.giveUp()
        }

        // State changing methods
        @Synchronized
        fun pause() {
            if (state != State.RUNNING) {
                Log.warning("[EmulationFragment] Pause called while not running.")
                return
            }
            state = State.PAUSED
            if (!isOver) {
                Log.debug("[EmulationFragment] Pausing emulation.")

                NativeLibrary.pauseEmulation(run)
                NativeLibrary.playTimeManagerStop()
            }
        }

        @Synchronized
        fun unpause() {
            if (state != State.PAUSED || isOver) {
                Log.warning("[EmulationFragment] Unpause called while not paused.")
                return
            }
            state = State.RUNNING
            Log.debug("[EmulationFragment] Unpausing emulation.")

            NativeLibrary.unPauseEmulation(run)
            NativeLibrary.playTimeManagerStart(NativeLibrary.playTimeManagerGetCurrentTitleId())
        }

        /** Fusion3DS: the page has come to the front. The game starts, or goes on. */
        @Synchronized
        fun resume() {
            isInFront = true
            if (isStopped) {
                // If the surface is set, run now. Otherwise, wait for it to get set.
                surface?.let(::start)
            } else {
                unpause()
            }
        }

        /** Fusion3DS: the player leaves the page. A game that is still loading begins paused. */
        @Synchronized
        fun leave() {
            isInFront = false
            if (state == State.RUNNING) {
                pause()
            }
        }

        // Surface callbacks
        @Synchronized
        fun newSurface(surface: Surface?) {
            this.surface = surface
            // Fusion3DS: only the game of this page may draw on it
            if (surface == null || isOver) {
                return
            }
            if (!isStopped) {
                handOver(surface)
            } else if (isInFront) {
                start(surface)
            }
        }

        private fun handOver(surface: Surface) {
            surfaceOwner = this
            NativeLibrary.surfaceChanged(surface)
        }

        @Synchronized
        fun clearSurface() {
            if (surface == null) {
                Log.warning("[EmulationFragment] clearSurface called, but surface already null.")
            } else {
                surface = null
                Log.debug("[EmulationFragment] Surface destroyed.")
                // Fusion3DS: also after a stop, as the game may still be loading a save state. The
                // next game may have handed over its own surface already.
                if (surfaceOwner === this) {
                    surfaceOwner = null
                    NativeLibrary.surfaceDestroyed()
                }
            }
        }

        private fun start(surface: Surface) {
            state = State.RUNNING
            TurboHelper.setTurboEnabled(false, false)
            LowerScreen.close()
            DiskShaderCacheProgress.isComplete = false

            // Fusion3DS: this closes the game before, which may be waiting for an answer
            run = NativeLibrary.prepareRun()
            Question.giveUp()
            EmulationActivity.lastStart = EmulationActivity.Start(run, launchUri)
            handOver(surface)

            val run = this.run
            val fd = gameFd
            gameFd = null
            Thread({
                Log.debug("[EmulationFragment] Starting emulation thread.")
                Question.runOfThread.set(run)
                NativeLibrary.run(gamePath, run)
                closeFile(fd)
            }, "NativeEmulation").start()
        }

        /** Fusion3DS: if the game never started */
        @Synchronized
        fun closeUnusedFile() {
            closeFile(gameFd)
            gameFd = null
        }

        private fun closeFile(fd: Int?) {
            if (fd != null) {
                ParcelFileDescriptor.adoptFd(fd).close()
            }
        }

        private enum class State {
            STOPPED, // Fusion3DS: not started yet
            RUNNING,
            PAUSED,
            CLOSED
        }

        companion object {
            /** Whose surface the native code has now. */
            private var surfaceOwner: EmulationState? = null
        }
    }

    companion object {
        private val perfStatsUpdateHandler = Handler(Looper.myLooper()!!)
    }
}
