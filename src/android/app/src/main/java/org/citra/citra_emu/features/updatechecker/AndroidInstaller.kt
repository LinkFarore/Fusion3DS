// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

package org.citra.citra_emu.features.updatechecker

import android.app.NotificationManager
import android.app.PendingIntent
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.pm.PackageInfo
import android.content.pm.PackageInstaller
import android.content.pm.PackageManager
import android.os.Build
import android.os.storage.StorageManager
import androidx.core.app.NotificationCompat
import androidx.core.content.IntentCompat
import java.io.File
import java.io.OutputStream
import java.net.HttpURLConnection
import java.net.URL
import java.security.MessageDigest
import kotlinx.coroutines.currentCoroutineContext
import kotlinx.coroutines.ensureActive
import org.citra.citra_emu.BuildConfig
import org.citra.citra_emu.CitraApplication
import org.citra.citra_emu.R
import org.citra.citra_emu.activities.EmulationActivity
import org.citra.citra_emu.features.settings.model.CitraSettings
import org.citra.citra_emu.features.settings.model.IntSetting
import org.citra.citra_emu.fusion.RecompileWorker
import org.citra.citra_emu.utils.BuildUtil
import org.citra.citra_emu.utils.CiaInstallWorker
import org.citra.citra_emu.utils.Log

/** The update of this process */
object Updates {
    /** The SHA-256 of the certificate that all our downloads are signed with */
    var key = "77cd4e28825c0fc5f70ccfa8d84d27e3de15cf6ed4454bea0ff57f790f4b56a8"

    // Nothing in the app changes these two. The build type "updateTest" brings code that does.
    var open: (URL) -> HttpURLConnection = { it.openConnection() as HttpURLConnection }

    /** The version that the player was asked about since the app started, or null */
    var offered: String? = null

    /** What the player chose in the settings */
    val withPrereleases
        get() = CitraSettings.activeSettings.get(IntSetting.UPDATE_CHECK_CHANNEL) == 1

    private val context get() = CitraApplication.appContext

    // Not in the cache, which Android empties when storage runs low, also during a download
    private val folder get() = File(context.noBackupFilesDir, "update")
    private val notifications get() = context.getSystemService(NotificationManager::class.java)
    private const val INSTALLED_ID = 0xF3D50003.toInt()

    val updater by lazy {
        BuildUtil.assertNotGooglePlay()
        Updater(
            AndroidInstaller(context, key),
            UpdateDownload(open),
            folder,
            BuildConfig.GIT_VERSION
        )
    }

    /** For the start of the app: nothing is left of what was going on when the player closed it. */
    fun cleanUp() {
        notifications.cancel(INSTALLED_ID)
        updater.cancel()
    }

    /** This is the new version. Android does not let it open itself, so the player has to. */
    fun onReplaced() {
        // Only there if the app has replaced itself, and not the player
        if (!folder.exists()) {
            return
        }
        folder.deleteRecursively()
        val start = context.packageManager.getLaunchIntentForPackage(context.packageName) ?: return
        notifications.notify(
            INSTALLED_ID,
            NotificationCompat.Builder(
                context,
                context.getString(R.string.app_notification_channel_id)
            )
                .setSmallIcon(R.drawable.ic_stat_notification_logo)
                .setContentTitle(context.getString(R.string.update_done, BuildConfig.GIT_VERSION))
                .setContentText(context.getString(R.string.update_done_open))
                .setContentIntent(
                    PendingIntent.getActivity(context, 0, start, PendingIntent.FLAG_IMMUTABLE)
                )
                .setAutoCancel(true)
                .build()
        )
    }
}

class AndroidInstaller(private val context: Context, private val key: String) : UpdateInstaller {
    private val packages get() = context.packageManager

    override val isOurs by lazy { facts(installed()).signers == setOf(key) }

    override val obstacle
        get() = when {
            EmulationActivity.isRunning() -> R.string.update_close_game
            RecompileWorker.isRunning -> R.string.update_wait_recompiling
            CiaInstallWorker.isRunning -> R.string.update_wait_installing
            else -> null
        }

    override val isAllowed get() = packages.canRequestPackageInstalls()

    override fun room(folder: File): Long {
        val storage = context.getSystemService(StorageManager::class.java)
        return storage.getAllocatableBytes(storage.getUuidForPath(folder))
    }

    @Volatile
    override var session: Int? = null
        private set

    override fun check(file: File) {
        val new = packages.getPackageArchiveInfo(file.path, WITH_SIGNERS)
            ?: throw UpdateException(Problem.BAD_PACKAGE, "Android cannot read it")
        val faults = UpdateChecker.faults(facts(installed()), facts(new))
        if (faults.isNotEmpty()) {
            throw UpdateException(Problem.BAD_PACKAGE, faults.joinToString())
        }
    }

    private fun installed() = packages.getPackageInfo(context.packageName, WITH_SIGNERS)

    override suspend fun install(file: File) {
        val installer = packages.packageInstaller
        val parameters =
            PackageInstaller.SessionParams(PackageInstaller.SessionParams.MODE_FULL_INSTALL)
        parameters.setAppPackageName(context.packageName)
        parameters.setSize(file.length())
        parameters.setInstallReason(PackageManager.INSTALL_REASON_USER)
        val id = installer.createSession(parameters)
        session = id
        installer.openSession(id).use { open ->
            open.openWrite(file.name, 0, file.length()).use { out ->
                copy(file, out)
                open.fsync(out)
            }
            open.commit(answersTo(id))
        }
    }

    private suspend fun copy(file: File, out: OutputStream) = file.inputStream().use {
        val buffer = ByteArray(1 shl 16)
        while (true) {
            currentCoroutineContext().ensureActive()
            val count = it.read(buffer)
            if (count < 0) {
                break
            }
            out.write(buffer, 0, count)
        }
    }

    private fun answersTo(id: Int) = PendingIntent.getBroadcast(
        context,
        id,
        Intent(context, UpdateReceiver::class.java),
        // Android puts its answer into it
        PendingIntent.FLAG_UPDATE_CURRENT or
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) PendingIntent.FLAG_MUTABLE else 0
    ).intentSender

    override fun giveUp() {
        session = null
        try {
            val installer = packages.packageInstaller
            installer.mySessions.forEach { installer.abandonSession(it.sessionId) }
        } catch (e: Exception) {
            // Such as one that has ended meanwhile. This runs at each start, so it must not fail.
            log("Not given up: $e")
        }
    }

    override fun log(message: String) = Log.info("[Updater] $message")

    companion object {
        // Android 10 only reads the certificates of a file if it is asked in the old way as well
        @Suppress("DEPRECATION")
        private const val WITH_SIGNERS =
            PackageManager.GET_SIGNING_CERTIFICATES or PackageManager.GET_SIGNATURES

        @Suppress("DEPRECATION")
        fun facts(app: PackageInfo) = AppFacts(
            app.packageName,
            app.longVersionCode,
            (app.signingInfo?.apkContentsSigners ?: app.signatures).orEmpty().map {
                UpdateDownload.toHex(
                    MessageDigest.getInstance("SHA-256").digest(it.toByteArray())
                )
            }.toSet()
        )
    }
}

/** What Android says about an installation, and that a new version of the app is there */
class UpdateReceiver : BroadcastReceiver() {
    override fun onReceive(context: Context, intent: Intent) {
        if (intent.action == Intent.ACTION_MY_PACKAGE_REPLACED) {
            Updates.onReplaced()
            return
        }
        val id = intent.getIntExtra(PackageInstaller.EXTRA_SESSION_ID, -1)
        val status =
            intent.getIntExtra(PackageInstaller.EXTRA_STATUS, PackageInstaller.STATUS_FAILURE)
        val message = intent.getStringExtra(PackageInstaller.EXTRA_STATUS_MESSAGE)
        Log.info("[Updater] Session $id: $status, $message")
        // Android says the same if it refuses an app, such as for Play Protect, as if the player
        // does. Only the message tells.
        val isRefused = when {
            intent.hasExtra(PackageInstaller.EXTRA_DEVELOPER_VERIFICATION_FAILURE_REASON) -> true
            status != PackageInstaller.STATUS_FAILURE_ABORTED || message == null -> false
            else -> !message.startsWith("INSTALL_FAILED_ABORTED")
        }
        Updates.updater.onStatus(
            id,
            if (isRefused) PackageInstaller.STATUS_FAILURE_BLOCKED else status,
            IntentCompat.getParcelableExtra(intent, Intent.EXTRA_INTENT, Intent::class.java)
        )
    }
}
