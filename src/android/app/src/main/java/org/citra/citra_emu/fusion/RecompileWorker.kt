// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

package org.citra.citra_emu.fusion

import android.app.ActivityManager
import android.app.NotificationManager
import android.app.PendingIntent
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.pm.ServiceInfo
import android.os.Build
import android.os.Handler
import android.os.Looper
import androidx.core.app.NotificationCompat
import androidx.work.ForegroundInfo
import androidx.work.Worker
import androidx.work.WorkerParameters
import androidx.work.workDataOf
import java.io.File
import java.io.IOException
import java.util.Date
import java.util.UUID
import java.util.concurrent.atomic.AtomicInteger
import org.citra.citra_emu.BuildConfig
import org.citra.citra_emu.R
import org.citra.citra_emu.utils.Log

/** Runs the recompiler for one game and shows how far it is. */
class RecompileWorker(private val context: Context, params: WorkerParameters) :
    Worker(context, params) {
    private val title = inputData.getString(Recompiler.KEY_TITLE).orEmpty()
    private val titleId = inputData.getLong(Recompiler.KEY_TITLE_ID, 0)

    /** The player did not ask for this game, see NewGames. */
    private val isByItself = inputData.getBoolean(Recompiler.KEY_BY_ITSELF, false)

    @Volatile
    private var process: Process? = null

    override fun getForegroundInfo() = progressInfo(0, 0)

    /** Two can meet when Android starts one while another still cleans up in the same folder. */
    override fun doWork(): Result = synchronized(turn) {
        current = this
        try {
            recompile()
        } finally {
            current = null
            // When Android ended this one it starts it again, and that one has to know
            if (!isStopped) {
                Recompiler.forgetStopped(context, id)
            }
        }
    }

    private fun isEnded() = isStopped || Recompiler.isStopped(context, id)

    private fun recompile(): Result {
        if (isEnded()) {
            return result("")
        }
        val workFolder = Recompiler.workFolder(context)
        var error = ""
        isRunning = true
        try {
            try {
                setForegroundAsync(progressInfo(0, 0)).get()
            } catch (e: Exception) {
                // Android refuses this if it starts the work again by itself, after the app was gone.
                Log.warning("[RecompileWorker] No notification while recompiling: $e")
            }
            workFolder.deleteRecursively()
            workFolder.mkdirs()
            error = run(workFolder)
        } catch (e: Exception) {
            Log.error("[RecompileWorker] $e")
            error = e.message ?: e.toString()
        } finally {
            process?.destroy()
            workFolder.deleteRecursively()
            isRunning = false
        }
        val hasFailed = error.isNotEmpty() && !isStopped
        if (isByItself && (hasFailed || Recompiler.isStopped(context, id))) {
            Recompiler.leaveToPlayer(titleId)
        }
        if (isEnded()) {
            return result("")
        }
        // One that is being played goes on with the new code
        val changesOver = error.isEmpty() && Recompiler.useNewCode(titleId)
        showEnd(error, changesOver)
        return result(error)
    }

    /** Always a success, because WorkManager drops all games that wait behind a failure. */
    private fun result(error: String) = Result.success(
        workDataOf(
            Recompiler.KEY_ERROR to error,
            Recompiler.KEY_TIME to System.currentTimeMillis()
        )
    )

    /** The recompiler stops its compilers and itself when its input ends. */
    override fun onStopped() {
        try {
            process?.outputStream?.close()
        } catch (_: IOException) {
        }
    }

    /** The recompiler runs only one compiler after a 1, and as many as it can after a 0. */
    @Synchronized
    private fun holdBack() {
        try {
            process?.outputStream?.run {
                write(if (gamesInSight.get() > 0) '1'.code else '0'.code)
                flush()
            }
        } catch (_: IOException) {
            // It has just ended
        }
    }

    /** Returns what went wrong, or nothing. */
    private fun run(workFolder: File): String {
        val path = inputData.getString(Recompiler.KEY_PATH)!!
        val command = mutableListOf(
            Recompiler.program(context).path,
            "build",
            path,
            workFolder.path,
            "--install",
            "--library-dir",
            Recompiler.libraryFolder(context).path,
            "--background",
            "--stop-with-input"
        )
        val update = Recompiler.updatePath(titleId)
        if (update.isNotEmpty()) {
            command += listOf("--update", update)
        }
        val builder = ProcessBuilder(command).redirectErrorStream(true)
        builder.environment()["CC"] = Recompiler.prepareCompiler(context)
        builder.environment()["TMPDIR"] = context.cacheDir.path
        val running = builder.start()
        process = running
        if (isEnded()) {
            onStopped()
        }
        holdBack()

        val report = CrashReport.recompiling(context)
        val memory = ActivityManager.MemoryInfo()
        context.getSystemService(ActivityManager::class.java).getMemoryInfo(memory)
        report.writeText(
            "Fusion3DS ${BuildConfig.GIT_VERSION} (${BuildConfig.GIT_HASH})\n" +
                "${Build.MODEL}, Android ${Build.VERSION.RELEASE}, ${Build.SUPPORTED_ABIS[0]}\n" +
                "${memory.availMem shr 20} of ${memory.totalMem shr 20} MB of memory free, " +
                "${workFolder.usableSpace shr 20} MB of storage\n" +
                "${Date()}: $title\n"
        )
        var lastLine = ""
        running.inputStream.bufferedReader().forEachLine { line ->
            if (line.isNotBlank()) {
                lastLine = line
                Log.info("[RecompileWorker] $line")
                report.appendText("$line\n")
            }
            COMPILED.matchEntire(line)?.let {
                showProgress(it.groupValues[1].toInt(), it.groupValues[2].toInt())
            }
        }
        val code = running.waitFor()
        report.appendText("${Date()}: ended with code $code, stopped ${isEnded()}\n")
        // Newer versions of Android load only code that nobody can change. The game and the next
        // recompile still write to the other files there.
        Recompiler.libraryFolder(context).listFiles { file -> file.extension == "so" }
            ?.forEach { it.setReadOnly() }
        return when {
            code == 0 -> ""

            // 128 and more: a signal ended it, so its last line does not say why.
            code >= 128 -> context.getString(R.string.recompile_ended, code)

            lastLine.isEmpty() -> "The recompiler ended with code $code"

            else -> lastLine
        }
    }

    private fun showProgress(done: Int, total: Int) {
        if (isEnded()) {
            return
        }
        setProgressAsync(
            workDataOf(Recompiler.KEY_DONE to done, Recompiler.KEY_TOTAL to total)
        )
        setForegroundAsync(progressInfo(done, total))
    }

    private fun builder() = NotificationCompat.Builder(
        context,
        context.getString(R.string.recompile_channel_id)
    ).setSmallIcon(R.drawable.ic_stat_notification_logo)

    private fun progressInfo(done: Int, total: Int): ForegroundInfo {
        val notification = builder()
            .setContentTitle(context.getString(R.string.recompile_running, title))
            .setProgress(total, done, total == 0)
            .setOngoing(true)
            .setOnlyAlertOnce(true)
            .addAction(
                R.drawable.ic_clear,
                context.getString(R.string.recompile_stop),
                PendingIntent.getBroadcast(
                    context,
                    0,
                    Intent(context, RecompileStopReceiver::class.java).setAction(id.toString()),
                    PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE
                )
            )
            .build()
        return ForegroundInfo(
            PROGRESS_ID,
            notification,
            ServiceInfo.FOREGROUND_SERVICE_TYPE_DATA_SYNC
        )
    }

    private fun showEnd(error: String, changesOver: Boolean) {
        val text = when {
            error.isNotEmpty() -> context.getString(R.string.recompile_failed, title, error)
            changesOver -> context.getString(R.string.recompile_done_playing, title)
            else -> context.getString(R.string.recompile_done, title)
        }
        context.getSystemService(NotificationManager::class.java).notify(
            Recompiler.tag(titleId),
            END_ID,
            builder()
                .setContentTitle(context.getString(R.string.recompile))
                .setContentText(text)
                .setStyle(NotificationCompat.BigTextStyle().bigText(text))
                .setAutoCancel(true)
                .build()
        )
    }

    companion object {
        private const val PROGRESS_ID = 0xF3D50001.toInt()
        private const val END_ID = 0xF3D50002.toInt()
        private val turn = Any()

        @Volatile
        private var current: RecompileWorker? = null

        /** Ends the recompiler if it works for this one. */
        fun onStop(id: UUID) {
            current?.takeIf { it.id == id }?.onStopped()
        }

        /** Pages with a game. For a moment there can be two, when one follows another. */
        private val gamesInSight = AtomicInteger()

        /** A game that is played gets most of the processor. */
        fun onGameShown() {
            gamesInSight.incrementAndGet()
            current?.holdBack()
        }

        /** The page also goes for a moment when the device is turned, so this waits a little. */
        fun onGameHidden() {
            gamesInSight.decrementAndGet()
            Handler(Looper.getMainLooper()).postDelayed({ current?.holdBack() }, 3000)
        }

        private val COMPILED = Regex("compiled (\\d+) of (\\d+)")

        /** Games are slower meanwhile. One recompiles at a time, in the process of the app. */
        @Volatile
        var isRunning = false
            private set
    }
}

/** The button of the notification */
class RecompileStopReceiver : BroadcastReceiver() {
    override fun onReceive(context: Context, intent: Intent) {
        intent.action?.let { Recompiler.stop(context, UUID.fromString(it)) }
    }
}
