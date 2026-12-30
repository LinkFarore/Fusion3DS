// Copyright 2023-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

package org.citra.citra_emu.viewmodel

import android.content.res.Resources
import android.net.Uri
import androidx.fragment.app.FragmentActivity
import androidx.lifecycle.LiveData
import androidx.lifecycle.MutableLiveData
import androidx.lifecycle.ViewModel
import androidx.lifecycle.ViewModelProvider
import androidx.lifecycle.viewModelScope
import androidx.preference.PreferenceManager
import kotlinx.coroutines.async
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.asStateFlow
import org.citra.citra_emu.CitraApplication
import org.citra.citra_emu.R
import org.citra.citra_emu.features.settings.model.CitraSettings
import org.citra.citra_emu.features.settings.utils.SettingsFile
import org.citra.citra_emu.features.updatechecker.Updates
import org.citra.citra_emu.fragments.CitraDirectoryDialogFragment
import org.citra.citra_emu.fusion.PictureChoice
import org.citra.citra_emu.utils.GameHelper
import org.citra.citra_emu.utils.Log
import org.citra.citra_emu.utils.PermissionsHandler

class HomeViewModel : ViewModel() {
    val navigationVisible get() = _navigationVisible.asStateFlow()
    private val _navigationVisible = MutableStateFlow(Pair(false, false))

    val statusBarShadeVisible get() = _statusBarShadeVisible.asStateFlow()
    private val _statusBarShadeVisible = MutableStateFlow(true)

    val isPickingUserDir get() = _isPickingUserDir.asStateFlow()
    private val _isPickingUserDir = MutableStateFlow(false)

    val userDir get() = _userDir.asStateFlow()
    private val _userDir = MutableStateFlow(
        Uri.parse(
            PreferenceManager.getDefaultSharedPreferences(CitraApplication.appContext)
                .getString(PermissionsHandler.CITRA_DIRECTORY, "")
        ).path ?: ""
    )

    val gamesDir get() = _gamesDir.asStateFlow()
    private val _gamesDir = MutableStateFlow(
        Uri.parse(
            PreferenceManager.getDefaultSharedPreferences(CitraApplication.appContext)
                .getString(GameHelper.KEY_GAME_PATH, "")
        ).path ?: ""
    )

    var directoryListener: CitraDirectoryDialogFragment.Listener? = null

    val dirProgress get() = _dirProgress.asStateFlow()
    private val _dirProgress = MutableStateFlow(0)

    val maxDirProgress get() = _maxDirProgress.asStateFlow()
    private val _maxDirProgress = MutableStateFlow(0)

    val messageText get() = _messageText.asStateFlow()
    private val _messageText = MutableStateFlow("")

    val copyComplete get() = _copyComplete.asStateFlow()
    private val _copyComplete = MutableStateFlow(false)

    var copyInProgress = false

    var navigatedToSetup = false

    var setupCurrentPage = 0

    /** Fusion3DS: what the player chose in the setup, which uses it at its end. Null: nothing. */
    var pictureChoice: PictureChoice? = null

    private val _selectedCitraDirectory = MutableLiveData<Uri?>()
    val selectedCitraDirectoryLiveData: LiveData<Uri?> = _selectedCitraDirectory
    var selectedCitraDirectory: Uri?
        get() = _selectedCitraDirectory.value
        set(value) {
            _selectedCitraDirectory.value = value
        }

    private val _selectedGamesDirectory = MutableLiveData<Uri?>()
    val selectedGamesDirectoryLiveData: LiveData<Uri?> = _selectedGamesDirectory
    var selectedGamesDirectory: Uri?
        get() = _selectedGamesDirectory.value
        set(value) {
            _selectedGamesDirectory.value = value
        }

    var updatePromptShown = false

    /** Fusion3DS: asks GitHub once, as soon as somebody wants to know. */
    val newRelease by lazy {
        viewModelScope.async { Updates.updater.findAtStart(Updates.withPrereleases) }
    }

    fun setNavigationVisibility(visible: Boolean, animated: Boolean) {
        if (_navigationVisible.value.first == visible) {
            return
        }
        _navigationVisible.value = Pair(visible, animated)
    }

    fun setStatusBarShadeVisibility(visible: Boolean) {
        if (_statusBarShadeVisible.value == visible) {
            return
        }
        _statusBarShadeVisible.value = visible
    }

    fun setPickingUserDir(picking: Boolean) {
        _isPickingUserDir.value = picking
    }

    /**
     * Fusion3DS: the app still has the settings of the folder before, or none if it could not get
     * into that one. The next setting that is changed would write all of them into the new folder.
     */
    private fun readSettingsOfFolder() {
        try {
            val settings = CitraSettings()
            SettingsFile.loadGlobalSettings(settings)
            CitraSettings.activeSettings.mergeSettings(settings)
        } catch (e: Exception) {
            Log.error("[HomeViewModel] The folder has no settings: ${e.message}")
        }
    }

    fun setUserDir(activity: FragmentActivity, dir: String) {
        readSettingsOfFolder()
        ViewModelProvider(activity)[GamesViewModel::class.java].reloadGames(true)
        _userDir.value = dir
    }

    fun setGamesDir(activity: FragmentActivity, dir: String) {
        ViewModelProvider(activity)[GamesViewModel::class.java].reloadGames(true)
        _gamesDir.value = dir
    }

    fun clearCopyInfo() {
        _messageText.value = ""
        _dirProgress.value = 0
        _maxDirProgress.value = 0
        _copyComplete.value = false
        copyInProgress = false
    }

    fun onUpdateSearchProgress(resources: Resources, directoryName: String) {
        _messageText.value = resources.getString(R.string.searching_directory, directoryName)
    }

    fun onUpdateCopyProgress(resources: Resources, filename: String, progress: Int, max: Int) {
        _messageText.value = resources.getString(R.string.copy_file_name, filename)
        _dirProgress.value = progress
        _maxDirProgress.value = max
    }

    fun setCopyComplete(complete: Boolean) {
        _copyComplete.value = complete
    }
}
