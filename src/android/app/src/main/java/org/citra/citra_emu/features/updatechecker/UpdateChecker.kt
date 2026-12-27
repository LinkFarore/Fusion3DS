// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

package org.citra.citra_emu.features.updatechecker

import java.net.HttpURLConnection
import java.net.URL
import kotlin.time.Duration.Companion.seconds
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.jsonArray
import kotlinx.serialization.json.jsonObject
import kotlinx.serialization.json.jsonPrimitive
import org.citra.citra_emu.utils.Log

object UpdateChecker {

    private fun getResponse(urlString: String): String? {
        var connection: HttpURLConnection? = null
        try {
            val url = URL(urlString)
            connection = url.openConnection() as HttpURLConnection
            connection.requestMethod = "GET"
            connection.connectTimeout = 15.seconds.inWholeMilliseconds.toInt()
            connection.readTimeout = 15.seconds.inWholeMilliseconds.toInt()

            if (connection.responseCode == HttpURLConnection.HTTP_OK) {
                return connection.inputStream.bufferedReader().use { it.readText() }
            } else {
                Log.error(
                    "[UpdateChecker] Failed to get HTTP response with HTTP response code ${connection.responseCode}"
                )
                return null
            }
        } catch (e: Exception) {
            Log.error(
                "[UpdateChecker] Failed to get HTTP response with Kotlin exception:\n" +
                    "Type: $e\n" +
                    "Message: ${e.message}"
            )
            return null
        } finally {
            connection?.disconnect()
        }
    }

    /**
     * Fusion3DS: the newest release that has a file for Android and is newer than this version, or
     * null. A release may be for computers only.
     */
    fun getNewerRelease(current: String): String? {
        val response = getResponse("https://api.github.com/repos/LinkFarore/Fusion3DS/releases")
        return if (response == null) null else findNewerRelease(response, current)
    }

    fun findNewerRelease(releases: String, current: String): String? = try {
        Json.parseToJsonElement(releases).jsonArray
            .map { it.jsonObject }
            .filter { release ->
                release["assets"]!!.jsonArray.any {
                    it.jsonObject["name"]!!.jsonPrimitive.content.endsWith(".apk")
                }
            }
            .map { it["tag_name"]!!.jsonPrimitive.content }
            .filter { compareVersions(it, current) > 0 }
            .maxWithOrNull(::compareVersions)
    } catch (e: Exception) {
        Log.error("[UpdateChecker] JSON decode failed: $e")
        null
    }

    /** Versions look like 0.1.0-beta3. Without what follows the dash they are newer than with it. */
    fun compareVersions(a: String, b: String): Int {
        fun numbers(text: String) = Regex("\\d+").findAll(text).map { it.value.toInt() }.toList()
        fun compare(x: List<Int>, y: List<Int>) = (0 until maxOf(x.size, y.size))
            .map { x.getOrElse(it) { 0 }.compareTo(y.getOrElse(it) { 0 }) }
            .firstOrNull { it != 0 } ?: 0
        val main = compare(numbers(a.substringBefore('-')), numbers(b.substringBefore('-')))
        val (stageA, stageB) = listOf(a, b).map { it.substringAfter('-', "") }
        return when {
            main != 0 -> main

            stageA.isEmpty() || stageB.isEmpty() -> stageB.length.compareTo(stageA.length)

            else -> {
                val name = Regex("^[a-z]*")
                val names = name.find(stageA)!!.value.compareTo(name.find(stageB)!!.value)
                if (names != 0) names else compare(numbers(stageA), numbers(stageB))
            }
        }
    }
}
