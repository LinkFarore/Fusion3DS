// Copyright 2023-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

package org.citra.citra_emu.activities

import android.Manifest.permission
import android.annotation.SuppressLint
import android.content.Intent
import android.content.pm.ActivityInfo
import android.content.pm.PackageManager
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.os.Process
import android.view.InputDevice
import android.view.KeyEvent
import android.view.MotionEvent
import android.view.Window
import android.view.WindowManager
import android.widget.Toast
import androidx.activity.result.contract.ActivityResultContracts
import androidx.activity.viewModels
import androidx.appcompat.app.AppCompatActivity
import androidx.core.net.toUri
import androidx.core.os.BundleCompat
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.WindowInsetsControllerCompat
import androidx.fragment.app.DialogFragment
import androidx.navigation.NavOptions
import androidx.navigation.fragment.NavHostFragment
import org.citra.citra_emu.NativeLibrary
import org.citra.citra_emu.R
import org.citra.citra_emu.camera.StillImageCameraHelper.onFilePickerResult
import org.citra.citra_emu.contracts.OpenFileResultContract
import org.citra.citra_emu.databinding.ActivityEmulationBinding
import org.citra.citra_emu.dialogs.NetPlayDialog
import org.citra.citra_emu.display.ScreenAdjustmentUtil
import org.citra.citra_emu.display.SecondaryDisplay
import org.citra.citra_emu.features.input.GamepadEventHandler
import org.citra.citra_emu.features.input.GamepadHelper
import org.citra.citra_emu.features.settings.model.BooleanSetting
import org.citra.citra_emu.features.settings.model.CitraSettings
import org.citra.citra_emu.features.settings.model.IntSetting
import org.citra.citra_emu.features.settings.utils.SettingsFile
import org.citra.citra_emu.fragments.EmulationFragment
import org.citra.citra_emu.fragments.MessageDialogFragment
import org.citra.citra_emu.fusion.Question
import org.citra.citra_emu.fusion.RecompileWorker
import org.citra.citra_emu.model.Game
import org.citra.citra_emu.ui.main.MainActivity
import org.citra.citra_emu.utils.BuildUtil
import org.citra.citra_emu.utils.DirectoryInitialization
import org.citra.citra_emu.utils.EmulationLifecycleUtil
import org.citra.citra_emu.utils.EmulationMenuSettings
import org.citra.citra_emu.utils.FileBrowserHelper
import org.citra.citra_emu.utils.GameHelper
import org.citra.citra_emu.utils.Log
import org.citra.citra_emu.utils.NetPlayManager
import org.citra.citra_emu.utils.PermissionsHandler
import org.citra.citra_emu.utils.RefreshRateUtil
import org.citra.citra_emu.utils.ThemeUtil
import org.citra.citra_emu.viewmodel.EmulationViewModel

class EmulationActivity : AppCompatActivity() {
    /**
     * Fusion3DS: this page shows a game that was started before, by the number of its start. 0: it
     * starts one itself.
     */
    var runToShow = 0
        private set
    private var game: Game? = null
    val emulationViewModel: EmulationViewModel by viewModels()
    private lateinit var binding: ActivityEmulationBinding
    private lateinit var screenAdjustmentUtil: ScreenAdjustmentUtil
    private lateinit var gamepadEventHandler: GamepadEventHandler
    lateinit var secondaryDisplayManager: SecondaryDisplay

    private val onShutdown = Runnable {
        if (intent.getBooleanExtra("launchedFromShortcut", false)) {
            finishAffinity()
        } else {
            this.finish()
        }
    }

    private val emulationFragment: EmulationFragment
        get() {
            val navHostFragment =
                supportFragmentManager.findFragmentById(R.id.fragment_container) as NavHostFragment
            return navHostFragment.getChildFragmentManager().fragments.last() as EmulationFragment
        }

    /** Fusion3DS: null as long as there is none yet, or no longer. */
    private val emulationFragmentOrNull: EmulationFragment?
        get() = supportFragmentManager.findFragmentById(R.id.fragment_container)
            ?.childFragmentManager?.fragments?.lastOrNull() as? EmulationFragment

    private var isRotationBlocked: Boolean = true
    private var isEmulationRunning: Boolean = false
    private var isEmulationReady: Boolean = false

    private fun ensureUserDirectoryReady(): Boolean {
        if (DirectoryInitialization.areCitraDirectoriesReady()) return true
        if (!PermissionsHandler.hasWriteAccess(applicationContext)) return false
        return DirectoryInitialization.start() ==
            DirectoryInitialization.DirectoryInitializationState.CITRA_DIRECTORIES_INITIALIZED
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        requestWindowFeature(Window.FEATURE_NO_TITLE)

        RefreshRateUtil.enforceRefreshRate(this, sixtyHz = true)

        ThemeUtil.setTheme(this)

        if (!ensureUserDirectoryReady()) {
            super.onCreate(null) // null: don't restore fragments into an activity we're killing
            secondaryDisplayManager = SecondaryDisplay(this)
            startActivity(
                Intent(this, MainActivity::class.java).apply {
                    addFlags(Intent.FLAG_ACTIVITY_CLEAR_TASK or Intent.FLAG_ACTIVITY_NEW_TASK)
                }
            )
            finish()
            return
        }

        screenAdjustmentUtil = ScreenAdjustmentUtil(this, windowManager)

        // Block orientation until emulation is ready to prevent unneccesary
        // surface recreation until the renderer is ready.
        isRotationBlocked = true
        requestedOrientation = ActivityInfo.SCREEN_ORIENTATION_LOCKED

        // Fusion3DS: all this before super.onCreate, which may bring back the fragment
        if (savedInstanceState != null) {
            restoreIntent(savedInstanceState)
        }
        runToShow = findRunToShow(savedInstanceState)
        // If there is another page, this is its game
        if (runToShow == 0 || instance != null) processGame = null

        super.onCreate(savedInstanceState)

        if (runToShow == 0) closeDialogs()
        if (savedInstanceState == null && runToShow != 0) Question.showAgain()

        processGame = processGame ?: GameHelper.getGameFromIntent(this, intent)
        val game = processGame
        this.game = game

        loadGameSettings(game)

        secondaryDisplayManager = SecondaryDisplay(this)
        secondaryDisplayManager.updateDisplay()

        NativeLibrary.initMultiplayer()

        binding = ActivityEmulationBinding.inflate(layoutInflater)
        gamepadEventHandler = GamepadEventHandler(screenAdjustmentUtil, this)
        setContentView(binding.root)

        val navHostFragment =
            supportFragmentManager.findFragmentById(R.id.fragment_container) as NavHostFragment
        val navController = navHostFragment.navController
        navController.setGraph(R.navigation.emulation_navigation, intent.extras)

        // Set these options now so that the SurfaceView the game renders into is the right size.
        enableFullscreenImmersive()

        // Override Citra core INI with the one set by our in game menu
        val displayRotation = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            display.rotation
        } else {
            @Suppress("DEPRECATION")
            windowManager.defaultDisplay.rotation
        }
        NativeLibrary.swapScreens(
            EmulationMenuSettings.swapScreens,
            displayRotation
        )

        EmulationLifecycleUtil.addShutdownHook(onShutdown)

        isEmulationRunning = true
        instance = this

        applyOrientationSettings() // Check for orientation settings at startup

        // TODO: all 3dsx homebrew will have titleId = 0, so make this use something different
        if (game != null && game.titleId != 0L) NativeLibrary.playTimeManagerStart(game.titleId)
    }

    /**
     * Fusion3DS: after a second game was opened on this page, Android would bring back the first
     * one if it has to make the page anew.
     */
    private fun restoreIntent(savedInstanceState: Bundle) {
        val saved =
            BundleCompat.getParcelable(savedInstanceState, SAVED_INTENT, Intent::class.java)
                ?: return
        saved.setExtrasClassLoader(classLoader)
        intent = saved
    }

    private fun findRunToShow(savedInstanceState: Bundle?): Int {
        // Android made the page anew while its game goes on. Or the player opened the same game a
        // second time, while there is something else on top of its page.
        val uri = GameHelper.getLaunchUri(intent)
        lastStart?.let {
            if (uri != null && uri == it.launchUri && NativeLibrary.isRunWanted(it.run)) {
                return it.run
            }
        }
        // The game of this page is over. If the app was closed meanwhile, the page starts it again.
        // If not, the player has opened another one, and checkGame() closes the page.
        if (savedInstanceState != null &&
            savedInstanceState.getLong(SAVED_PROCESS) == Process.getStartElapsedRealtime()
        ) {
            return savedInstanceState.getInt(SAVED_RUN)
        }
        return 0
    }

    /** Fusion3DS: what a game before has asked or told, or one of a process that is gone. */
    private fun closeDialogs() {
        supportFragmentManager.executePendingTransactions()
        supportFragmentManager.beginTransaction().apply {
            supportFragmentManager.fragments.filterIsInstance<DialogFragment>().forEach(::remove)
        }.commitNow()
    }

    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        val launchUri = GameHelper.getLaunchUri(intent)
        // Fusion3DS: the game of this page can be over, because another page has started one or
        // because of an error. Then it starts again.
        val run = emulationFragmentOrNull?.run ?: 0
        val isOver = run != 0 && !NativeLibrary.isRunWanted(run)
        if (!isOver && launchUri != null && launchUri != Uri.EMPTY &&
            launchUri == GameHelper.getLaunchUri(this.intent)
        ) {
            Log.info("[EmulationActivity] Ignoring relaunch of the running game")
            return
        }
        setIntent(intent)

        emulationFragmentOrNull?.closeGame()
        NativeLibrary.playTimeManagerStop()
        closeDialogs()
        runToShow = findRunToShow(null)
        if (runToShow != 0) Question.showAgain()

        isEmulationReady = false
        isRotationBlocked = true
        requestedOrientation = ActivityInfo.SCREEN_ORIENTATION_LOCKED
        emulationViewModel.setEmulationStarted(false)

        processGame = GameHelper.getGameFromIntent(this, intent)
        val game = processGame
        this.game = game
        loadGameSettings(game)

        if (game != null && game.titleId != 0L) {
            NativeLibrary.playTimeManagerStart(game.titleId)
        }

        enableFullscreenImmersive()

        val navHostFragment =
            supportFragmentManager.findFragmentById(R.id.fragment_container) as NavHostFragment
        navHostFragment.navController.navigate(
            R.id.emulationFragment,
            intent.extras,
            NavOptions.Builder().setPopUpTo(R.id.emulationFragment, true).build()
        )
        isEmulationRunning = true
        instance = this
    }

    private fun loadGameSettings(game: Game?) {
        if (!CitraSettings.defaultsSynced) {
            CitraSettings.syncDefaultsToNative()
            NativeLibrary.reloadSettings()
        }

        // load global settings from file if this is a fresh launch from a launcher
        if (CitraSettings.activeSettings.getAllGlobal().isEmpty()) {
            SettingsFile.loadGlobalSettings(CitraSettings.activeSettings)
        }
        val gameId = if (game == null ||
            game.titleId == 0L
        ) {
            null
        } else {
            String.format("%016X", game.titleId)
        }

        // if activeSettings already matches our current game, skip this
        if (CitraSettings.activeSettings.gameId != gameId) {
            CitraSettings.activeSettings.changeToGlobalContext()
            GamepadHelper.migrateGamepadSharedPrefsToActiveSettings()
            if (gameId != null) {
                CitraSettings.activeSettings.gameId = gameId
                SettingsFile.loadCustomSettings(
                    CitraSettings.activeSettings,
                    gameId
                )
            }
        }
    }

    // On some devices, the system bars will not disappear on first boot or after some
    // rotations. Here we set full screen immersive repeatedly in onResume and in
    // onWindowFocusChanged to prevent the unwanted status bar state.
    override fun onResume() {
        // Fusion3DS: another page was there meanwhile, and could not start its game
        if (instance !== this) {
            instance = this
            processGame = game
            loadGameSettings(game)
        }
        enableFullscreenImmersive()
        if (isEmulationReady) {
            // If emulation is ready then unblock rotation
            isRotationBlocked = false
            applyOrientationSettings()
            emulationViewModel.setEmulationStarted(true)
        } else {
            if (!isRotationBlocked) {
                applyOrientationSettings()
            }
        }
        super.onResume()
    }

    override fun onPostResume() {
        super.onPostResume()
        checkGame()
    }

    /**
     * Fusion3DS: if the game of this page is over, the page closes, or tells the player about an
     * error first. If the game waits for an answer, the page asks. The game may come to that while
     * the page is in the background, or while Android has taken it away, so each page looks when it
     * comes to the front.
     */
    fun checkGame() {
        val run = emulationFragmentOrNull?.run ?: 0
        if (run == 0 || isFinishing) return

        val canShowDialogs = !supportFragmentManager.isStateSaved
        if (NativeLibrary.isRunWanted(run)) {
            if (canShowDialogs) Question.show(this)
            return
        }

        val error = NativeLibrary.getError(run)
        val tag = NativeLibrary.EmulationErrorDialogFragment.TAG
        if (error == null) {
            finish()
        } else if (canShowDialogs && supportFragmentManager.findFragmentByTag(tag) == null) {
            NativeLibrary.EmulationErrorDialogFragment.newInstance(error)
                .showNow(supportFragmentManager, tag)
        }
    }

    override fun onStart() {
        super.onStart()
        RecompileWorker.onGameShown()
    }

    override fun onStop() {
        RecompileWorker.onGameHidden()
        secondaryDisplayManager.releasePresentation()
        super.onStop()
    }

    override fun onPause() {
        gamepadEventHandler.reset()
        super.onPause()
    }

    override fun onWindowFocusChanged(hasFocus: Boolean) {
        enableFullscreenImmersive()
        super.onWindowFocusChanged(hasFocus)
    }

    public override fun onRestart() {
        super.onRestart()
        secondaryDisplayManager.updateDisplay()
        NativeLibrary.reloadCameraDevices()
    }

    override fun onSaveInstanceState(outState: Bundle) {
        super.onSaveInstanceState(outState)
        outState.putBoolean("isEmulationRunning", isEmulationRunning)
        outState.putBoolean("isEmulationReady", isEmulationReady)
        outState.putBoolean("isRotationBlocked", isRotationBlocked)
        outState.putParcelable(SAVED_INTENT, intent)
        outState.putInt(SAVED_RUN, emulationFragmentOrNull?.run ?: 0)
        outState.putLong(SAVED_PROCESS, Process.getStartElapsedRealtime())
    }

    override fun onRestoreInstanceState(savedInstanceState: Bundle) {
        super.onRestoreInstanceState(savedInstanceState)
        isEmulationRunning = savedInstanceState.getBoolean("isEmulationRunning", false)
        // Fusion3DS: a game that starts again shows how far it is with loading
        isEmulationReady =
            runToShow != 0 && savedInstanceState.getBoolean("isEmulationReady", false)
        isRotationBlocked = savedInstanceState.getBoolean("isRotationBlocked", isRotationBlocked)
    }

    override fun onDestroy() {
        EmulationLifecycleUtil.removeHook(onShutdown)
        isEmulationRunning = false
        secondaryDisplayManager.releasePresentation()
        secondaryDisplayManager.releaseVD()

        // Fusion3DS: Android can destroy a page long after the next one was opened. If it finishes,
        // its fragment stops the game, and only that one.
        if (instance === this) {
            NativeLibrary.playTimeManagerStop()
            instance = null
            if (isFinishing) {
                CitraSettings.activeSettings.changeToGlobalContext()
                processGame = null
            }
        }

        super.onDestroy()
    }

    override fun onRequestPermissionsResult(
        requestCode: Int,
        permissions: Array<String>,
        grantResults: IntArray
    ) {
        // Fusion3DS: empty if the question was interrupted
        val isGranted = grantResults.firstOrNull() == PackageManager.PERMISSION_GRANTED
        when (requestCode) {
            NativeLibrary.REQUEST_CODE_NATIVE_CAMERA -> {
                if (!isGranted &&
                    shouldShowRequestPermissionRationale(permission.CAMERA)
                ) {
                    MessageDialogFragment.newInstance(
                        R.string.camera,
                        R.string.camera_permission_needed
                    ).show(supportFragmentManager, MessageDialogFragment.TAG)
                }
                NativeLibrary.cameraPermissionResult(isGranted)
            }

            NativeLibrary.REQUEST_CODE_NATIVE_MIC -> {
                if (!isGranted &&
                    shouldShowRequestPermissionRationale(permission.RECORD_AUDIO)
                ) {
                    MessageDialogFragment.newInstance(
                        R.string.microphone,
                        R.string.microphone_permission_needed
                    ).show(supportFragmentManager, MessageDialogFragment.TAG)
                }
                NativeLibrary.micPermissionResult(isGranted)
            }

            else -> super.onRequestPermissionsResult(requestCode, permissions, grantResults)
        }
    }

    fun onEmulationStarted() {
        emulationViewModel.setEmulationStarted(true)
        isEmulationReady = true
        if (isRotationBlocked) {
            isRotationBlocked = false
            applyOrientationSettings()
        }
        Toast.makeText(
            applicationContext,
            getString(R.string.emulation_menu_help),
            Toast.LENGTH_LONG
        ).show()
    }

    fun displayMultiplayerDialog() {
        val dialog = NetPlayDialog(this)
        dialog.show()
    }

    fun addNetPlayMessages(type: Int, msg: String) {
        NetPlayManager.addNetPlayMessage(type, msg)
    }

    private fun enableFullscreenImmersive() {
        val attributes = window.attributes

        attributes.layoutInDisplayCutoutMode =
            if (CitraSettings.activeSettings.get(BooleanSetting.EXPAND_TO_CUTOUT_AREA)) {
                WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES
            } else {
                WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_NEVER
            }

        window.attributes = attributes

        WindowCompat.setDecorFitsSystemWindows(window, false)

        WindowInsetsControllerCompat(window, window.decorView).let { controller ->
            controller.hide(WindowInsetsCompat.Type.systemBars())
            controller.systemBarsBehavior =
                WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
        }
    }

    fun applyOrientationSettings() {
        requestedOrientation = CitraSettings.activeSettings.get(IntSetting.ORIENTATION_OPTION)
    }

    // Gets button presses
    @Suppress("DEPRECATION")
    @SuppressLint("GestureBackNavigation")
    override fun dispatchKeyEvent(event: KeyEvent): Boolean {
        // TODO: Move this check into native code - prevents crash if input pressed before starting emulation
        if (!NativeLibrary.isRunning()) {
            return false
        }

        if (emulationFragment.isDrawerOpen()) {
            return super.dispatchKeyEvent(event)
        }

        when (event.action) {
            KeyEvent.ACTION_DOWN -> {
                // On some devices, the back gesture / button press is not intercepted by androidx
                // and fails to open the emulation menu. So we're stuck running deprecated code to
                // cover for either a fault on androidx's side or in OEM skins (MIUI at least)

                if (event.keyCode == KeyEvent.KEYCODE_BACK) {
                    // If the hotkey is pressed, we don't want to open the drawer
                    if (!gamepadEventHandler.hotkeyIsPressed) {
                        onBackPressed()
                        return true
                    }
                }
                return gamepadEventHandler.handleKeyPress(event)
            }

            KeyEvent.ACTION_UP -> {
                return gamepadEventHandler.handleKeyRelease(event)
            }

            else -> {
                return false
            }
        }
    }

    private fun onAmiiboSelected(selectedFile: String) {
        val success = NativeLibrary.loadAmiibo(selectedFile)
        if (!success) {
            Log.error("[EmulationActivity] Failed to load Amiibo file: $selectedFile")
            MessageDialogFragment.newInstance(
                R.string.amiibo_load_error,
                R.string.amiibo_load_error_message
            ).show(supportFragmentManager, MessageDialogFragment.TAG)
        }
    }

    override fun dispatchGenericMotionEvent(event: MotionEvent): Boolean {
        // TODO: Move this check into native code - prevents crash if input pressed before starting emulation
        if (!NativeLibrary.isRunning() ||
            (event.source and InputDevice.SOURCE_CLASS_JOYSTICK == 0) ||
            emulationFragment.isDrawerOpen()
        ) {
            return super.dispatchGenericMotionEvent(event)
        }

        return gamepadEventHandler.handleMotionEvent(event)
    }

    val openAmiiboFileLauncher =
        registerForActivityResult(OpenFileResultContract()) { result: Intent? ->
            if (result == null) return@registerForActivityResult
            val selectedFiles = FileBrowserHelper.getSelectedFiles(
                result,
                applicationContext,
                listOf<String>("bin")
            ) ?: return@registerForActivityResult
            if (BuildUtil.isGooglePlayBuild) {
                onAmiiboSelected(selectedFiles[0])
            } else {
                val fileUri = selectedFiles[0].toUri()
                val nativePath = "!" + NativeLibrary.getNativePath(fileUri)
                onAmiiboSelected(nativePath)
            }
        }

    val openImageLauncher =
        registerForActivityResult(ActivityResultContracts.PickVisualMedia()) { result: Uri? ->
            onFilePickerResult(result?.toString())
        }

    /** Fusion3DS: the start of a game, by its number and by what it was opened with. */
    class Start(val run: Int, val launchUri: Uri?)

    companion object {
        private const val SAVED_INTENT = "intent"
        private const val SAVED_RUN = "run"
        private const val SAVED_PROCESS = "process"

        private var instance: EmulationActivity? = null
        var processGame: Game? = null

        /** Fusion3DS: the last one in this process. */
        var lastStart: Start? = null

        // Fusion3DS: Android may have destroyed the page behind the settings, and not its game
        fun isRunning(): Boolean = instance?.isEmulationRunning
            ?: lastStart?.let { NativeLibrary.isRunWanted(it.run) }
            ?: false
    }
}
