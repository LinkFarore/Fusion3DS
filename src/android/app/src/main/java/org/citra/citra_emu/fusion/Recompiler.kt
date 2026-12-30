// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

package org.citra.citra_emu.fusion

import android.content.Context
import android.os.Build
import android.os.StatFs
import android.system.Os
import androidx.work.ExistingWorkPolicy
import androidx.work.OneTimeWorkRequestBuilder
import androidx.work.WorkManager
import androidx.work.workDataOf
import java.io.File
import java.util.UUID
import java.util.zip.ZipInputStream
import org.citra.citra_emu.BuildConfig
import org.citra.citra_emu.NativeLibrary
import org.citra.citra_emu.model.Game
import org.citra.citra_emu.utils.Log

/**
 * Turns a game's processor code into a library for this device. The recompiler and its C compiler
 * are programs of their own. Android only runs those from the folder with the app's libraries, so
 * they are named like libraries.
 */
object Recompiler {
    const val WORK_NAME = "recompile"
    const val KEY_PATH = "path"
    const val KEY_TITLE = "title"
    const val KEY_TITLE_ID = "titleId"
    const val KEY_BY_ITSELF = "byItself"
    const val KEY_DONE = "done"
    const val KEY_TOTAL = "total"
    const val KEY_ERROR = "error"

    /** When a work ended, because Android gives them in no fixed order */
    const val KEY_TIME = "time"

    /** As in Fusion::Recomp::Refusal */
    const val REFUSED_DOES_NOT_FIT = 1
    const val REFUSED_FOR_MOD = 2

    /** The generated C and its objects take less than this, and they are deleted at the end. */
    private const val SPACE_NEEDED = 2L shl 30

    private external fun setLibraryFolder(path: String)
    external fun hasLibrary(titleId: Long): Boolean

    /** Why the last start had to go without the library: 0 for nothing, or one of REFUSED_... */
    external fun whyRefused(titleId: Long): Int

    /** Whether an older version made the library. The game runs, without the newest repairs. */
    external fun isLibraryOld(titleId: Long): Boolean

    /** Whether the open game runs as recompiled code, or null while it is being loaded. */
    fun isUsed(): Boolean? = when (use()) {
        0, 2 -> false
        1 -> true
        else -> null
    }

    /** Whether so much of the open game has no recompiled code that it is faster without any. */
    fun hasJitTakenOver() = use() == 2

    private external fun use(): Int

    /**
     * Changes the open game over to the library that was just made for it, without a stop. Returns
     * whether this title is open and can do that.
     */
    external fun useNewCode(titleId: Long): Boolean
    external fun deleteLibrary(titleId: Long): Boolean
    external fun updatePath(titleId: Long): String

    private fun programs(context: Context) = File(context.applicationInfo.nativeLibraryDir)

    fun program(context: Context) = File(programs(context), "lib3dsrecomp.so")

    /** Libraries are code, which Android runs from the app's own storage only. */
    fun libraryFolder(context: Context) = File(context.filesDir, "recompiled")

    fun workFolder(context: Context) = File(context.cacheDir, "recompiling")

    fun initialize(context: Context) {
        val folder = libraryFolder(context)
        folder.mkdirs()
        setLibraryFolder(folder.path + "/")
    }

    /** Whether this download has the recompiler, and for this kind of processor. */
    fun isAvailable(context: Context) = program(context).exists()

    fun canRecompile(context: Context, game: Game) = isAvailable(context) &&
        !game.isSystemTitle && game.titleId != 0L && gameFile(game).canRead()

    fun gameFile(game: Game): File = when {
        game.path.startsWith("!") -> File(game.path.drop(1))
        game.isInstalled -> File(NativeLibrary.getUserDirectory(), game.path)
        else -> File(game.path)
    }

    fun hasSpace(context: Context): Boolean {
        val cache = context.cacheDir.apply { mkdirs() }
        return StatFs(cache.path).availableBytes >= SPACE_NEEDED
    }

    /** Whether a new game may be recompiled without being asked for it, see NewGames. */
    external fun canBeMadeByItself(titleId: Long): Boolean

    /** From now on only the player starts this title's recompile. A new library ends that. */
    external fun leaveToPlayer(titleId: Long)

    fun start(context: Context, game: Game, isByItself: Boolean = false) {
        val work = OneTimeWorkRequestBuilder<RecompileWorker>()
            .setInputData(
                workDataOf(
                    KEY_PATH to gameFile(game).path,
                    KEY_TITLE to game.title,
                    KEY_TITLE_ID to game.titleId,
                    KEY_BY_ITSELF to isByItself
                )
            )
            .addTag(tag(game.titleId))
            .build()
        // Games that are chosen meanwhile wait for their turn.
        WorkManager.getInstance(context)
            .enqueueUniqueWork(WORK_NAME, ExistingWorkPolicy.APPEND_OR_REPLACE, work)
    }

    /**
     * Stops one work, or takes it out of the line. To cancel it would also cancel every game that
     * waits behind it, so it only gets a mark, and it ends by itself when it sees that.
     */
    fun stop(context: Context, id: UUID) {
        stopped(context).edit().putBoolean(id.toString(), true).apply()
        RecompileWorker.onStop(id)
    }

    fun isStopped(context: Context, id: UUID) = stopped(context).contains(id.toString())

    fun forgetStopped(context: Context, id: UUID) =
        stopped(context).edit().remove(id.toString()).apply()

    private fun stopped(context: Context) =
        context.getSharedPreferences("recompile_stopped", Context.MODE_PRIVATE)

    fun tag(titleId: Long) = "recompile-%016X".format(titleId)

    /** Unpacks what the compiler reads, once for each version, and returns how to call it. */
    fun prepareCompiler(context: Context): String {
        val folder = File(context.filesDir, "compiler")
        val mark = File(folder, "version")
        val version = "${BuildConfig.VERSION_CODE} ${Build.SUPPORTED_ABIS[0]}"
        if (!mark.exists() || mark.readText() != version) {
            folder.deleteRecursively()
            unpack(context, "compiler-${Build.SUPPORTED_ABIS[0]}.zip", folder)
            mark.writeText(version)
        }
        // The app's libraries move with each update. One program is clang and lld, it goes by its name.
        val bin = File(folder, "bin").apply { mkdirs() }
        for (name in listOf("clang", "ld.lld")) {
            val link = File(bin, name)
            link.delete()
            Os.symlink(File(programs(context), "libclang.so").path, link.path)
        }
        // Without its option, clang looks for its files beside the program that the link leads to.
        return "${bin.path}/clang -no-canonical-prefixes --config=${folder.path}/clang.cfg"
    }

    private fun unpack(context: Context, asset: String, folder: File) {
        val root = folder.canonicalPath + File.separator
        ZipInputStream(context.assets.open(asset).buffered()).use { zip ->
            while (true) {
                val entry = zip.nextEntry ?: break
                val target = File(folder, entry.name)
                check(target.canonicalPath.startsWith(root)) { "Bad name in $asset" }
                if (entry.isDirectory) {
                    target.mkdirs()
                } else {
                    target.parentFile?.mkdirs()
                    target.outputStream().use { zip.copyTo(it) }
                }
            }
        }
        Log.info("[Recompiler] Unpacked $asset")
    }
}
