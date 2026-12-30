// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

package org.citra.citra_emu.features.updatechecker

import android.os.Parcelable
import java.net.URL
import kotlinx.parcelize.Parcelize
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.JsonArray
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.JsonPrimitive
import kotlinx.serialization.json.booleanOrNull
import kotlinx.serialization.json.jsonArray
import kotlinx.serialization.json.longOrNull

/**
 * Fusion3DS: a release with a file for Android. Without an address the app does not fetch it, and
 * only the page with the downloads can help.
 */
@Parcelize
data class Release(
    val version: String,
    val url: String = "",
    val size: Long = 0,
    /** 64 small hex digits */
    val sha256: String = ""
) : Parcelable {
    val file get() = "Fusion3DS-$version-android.apk"
    val page get() = "https://github.com/LinkFarore/Fusion3DS/releases/tag/$version"
}

/** Fusion3DS: what is known about an app, installed or in a file */
data class AppFacts(val name: String, val versionCode: Long, val signers: Set<String>)

/** Fusion3DS: the rules for updates. src/fusion/update has the same ones for computers. */
object UpdateChecker {
    private const val LIST_HOST = "api.github.com"
    const val LIST = "https://$LIST_HOST/repos/LinkFarore/Fusion3DS/releases"
    private const val FILES = "https://github.com/LinkFarore/Fusion3DS/releases/download"
    private const val MAX_SIZE = 1L shl 30
    private val TAG = Regex("[0-9A-Za-z.-]+")
    private val DIGEST = Regex("sha256:([0-9A-Fa-f]{64})")
    private val HOST = Regex("github\\.com|([a-z0-9-]+\\.)+githubusercontent\\.com")

    /**
     * The newest release that is newer than this version and has a file for Android, or null. A
     * release may be for computers only.
     *
     * @throws IllegalArgumentException if the text is not a list
     */
    fun findNewest(list: String, current: String, withPrereleases: Boolean): Release? =
        Json.parseToJsonElement(list).jsonArray
            .mapNotNull { read(it as? JsonObject, withPrereleases) }
            .filter { compareVersions(it.version, current) > 0 }
            .maxWithOrNull { a, b -> compareVersions(a.version, b.version) }

    private fun read(entry: JsonObject?, withPrereleases: Boolean): Release? {
        val version = entry?.text("tag_name")?.takeIf(TAG::matches) ?: return null
        // What does not say that it is finished does not count. A tag such as 0.4.0-beta1 is enough,
        // because the box on GitHub is easily forgotten.
        val isFinished = entry.flag("prerelease") == false && '-' !in version
        if (entry.flag("draft") != false || (!isFinished && !withPrereleases)) {
            return null
        }
        val onlyPage = Release(version)
        val file = (entry["assets"] as? JsonArray).orEmpty().filterIsInstance<JsonObject>()
            .firstOrNull { it.text("name") == onlyPage.file } ?: return null

        val url = "$FILES/$version/${onlyPage.file}"
        val size = (file["size"] as? JsonPrimitive)?.longOrNull ?: 0
        val sha256 = file.text("digest")?.let(DIGEST::matchEntire)?.groupValues?.get(1)
        return if (file.text("browser_download_url") == url && size in 1..MAX_SIZE &&
            sha256 != null
        ) {
            Release(version, url, size, sha256.lowercase())
        } else {
            onlyPage
        }
    }

    private fun JsonObject.text(name: String) =
        (get(name) as? JsonPrimitive)?.takeIf { it.isString }?.content

    private fun JsonObject.flag(name: String) = (get(name) as? JsonPrimitive)?.booleanOrNull

    /**
     * Whether GitHub may send the app on from one address to the other. The list stays at its host,
     * which GitHub needs once the project has another name.
     */
    fun mayLead(from: URL, to: URL): Boolean = to.protocol == "https" && to.userInfo == null &&
        to.port in listOf(-1, 443) &&
        (HOST.matches(to.host.lowercase()) || (from.host == LIST_HOST && to.host == LIST_HOST))

    /** Why the app in the file must not take the place of the installed one. Empty if it may. */
    fun faults(installed: AppFacts, new: AppFacts): List<String> = listOfNotNull(
        "it is ${new.name}".takeIf { new.name != installed.name },
        "somebody else signed it".takeIf {
            new.signers.isEmpty() || new.signers != installed.signers
        },
        "${new.versionCode} is not newer than ${installed.versionCode}".takeIf {
            new.versionCode <= installed.versionCode
        }
    )

    /** Versions look like 0.1.0-beta3. Without the part after the dash they are newer. */
    fun compareVersions(a: String, b: String): Int {
        fun numbers(text: String) =
            Regex("[0-9]+").findAll(text).map { it.value.takeLast(9).toInt() }.toList()
        fun compare(x: List<Int>, y: List<Int>) = (0 until maxOf(x.size, y.size))
            .map { x.getOrElse(it) { 0 }.compareTo(y.getOrElse(it) { 0 }) }
            .firstOrNull { it != 0 } ?: 0
        val main = compare(numbers(a.substringBefore('-')), numbers(b.substringBefore('-')))
        val (stageA, stageB) = listOf(a, b).map { it.substringAfter('-', "") }
        return when {
            main != 0 -> main

            stageA.isEmpty() || stageB.isEmpty() -> stageB.length.compareTo(stageA.length)

            else -> {
                val name = Regex("^[^0-9.-]*")
                val names = name.find(stageA)!!.value.compareTo(name.find(stageB)!!.value)
                if (names != 0) names else compare(numbers(stageA), numbers(stageB))
            }
        }
    }
}
