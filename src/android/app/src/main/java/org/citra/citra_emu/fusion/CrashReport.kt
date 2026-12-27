// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

package org.citra.citra_emu.fusion

import android.app.ActivityManager
import android.app.ApplicationExitInfo
import android.content.Context
import android.os.Build
import androidx.annotation.RequiresApi
import androidx.core.content.edit
import androidx.preference.PreferenceManager
import java.io.File
import java.util.Date
import org.citra.citra_emu.BuildConfig

/**
 * Writes down why the app ended the last time, if it was not on purpose. Android restarts an app
 * that crashed without a word, and the log stops shortly before the crash.
 */
object CrashReport {
    private const val PREF_LAST = "CrashReportLast"
    private const val JAVA = "crash-java.txt"

    /** What "Share log" sends along. It stays on the phone until then. */
    fun files(context: Context) =
        listOf(file(context), trace(context), recompiling(context)).filter { it.exists() }

    private fun file(context: Context) = File(context.filesDir, "fusion3ds_crash.txt")

    /** Where the native code was. A protocol buffer, Android's tombstone.proto describes it. */
    private fun trace(context: Context) = File(context.filesDir, "fusion3ds_crash.pb")

    /** What the recompiler said the last time. The app's own log is replaced with each game. */
    fun recompiling(context: Context) = File(context.filesDir, "fusion3ds_recompile.txt")

    fun initialize(context: Context) {
        val before = Thread.getDefaultUncaughtExceptionHandler()
        Thread.setDefaultUncaughtExceptionHandler { thread, error ->
            runCatching {
                File(context.filesDir, JAVA)
                    .writeText("Thread ${thread.name}\n${error.stackTraceToString()}")
            }
            before?.uncaughtException(thread, error)
        }
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            runCatching { writeLast(context) }
        }
    }

    @RequiresApi(Build.VERSION_CODES.R)
    private fun writeLast(context: Context) {
        val manager = context.getSystemService(ActivityManager::class.java)
        val exit = manager.getHistoricalProcessExitReasons(context.packageName, 0, 1)
            .firstOrNull() ?: return
        val preferences = PreferenceManager.getDefaultSharedPreferences(context)
        if (preferences.getLong(PREF_LAST, 0) == exit.timestamp) {
            return
        }
        preferences.edit { putLong(PREF_LAST, exit.timestamp) }
        val java = File(context.filesDir, JAVA)
        val name = when (exit.reason) {
            ApplicationExitInfo.REASON_CRASH -> "crash"
            ApplicationExitInfo.REASON_CRASH_NATIVE -> "crash in native code"
            ApplicationExitInfo.REASON_ANR -> "did not answer"
            ApplicationExitInfo.REASON_LOW_MEMORY -> "Android needed the memory"
            ApplicationExitInfo.REASON_SIGNALED -> "signal"
            ApplicationExitInfo.REASON_INITIALIZATION_FAILURE -> "did not start"
            else -> return
        }

        file(context).printWriter().use { out ->
            out.println("Fusion3DS ${BuildConfig.GIT_VERSION} (${BuildConfig.GIT_HASH})")
            out.println("${Build.MODEL}, Android ${Build.VERSION.RELEASE}")
            out.println("${Date(exit.timestamp)}: $name, status ${exit.status}")
            out.println("${exit.description}, ${exit.pss / 1024} MB")
            if (java.exists()) {
                out.println(java.readText())
            }
        }
        java.delete()
        trace(context).delete()
        exit.traceInputStream?.use { from ->
            trace(context).outputStream().use { from.copyTo(it) }
        }
    }
}
