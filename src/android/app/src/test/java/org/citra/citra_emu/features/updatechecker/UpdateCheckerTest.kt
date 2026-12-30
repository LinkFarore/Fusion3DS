// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

package org.citra.citra_emu.features.updatechecker

import java.net.URL
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertThrows
import org.junit.Assert.assertTrue
import org.junit.Test

private const val HEX = "e696faa22b9d639c66efd6951b482745bdb9a23e70e74c321a3cebab2350d83d"

class UpdateCheckerTest {
    /** As GitHub gave it on December 30, 2026, without what nobody reads */
    private val real = javaClass.getResource("/releases.json")!!.readText()

    private fun entry(
        tag: String = "0.4.0",
        draft: String = "false",
        prerelease: String = "false",
        name: String = "Fusion3DS-$tag-android.apk",
        size: String = "100",
        digest: String = "\"sha256:$HEX\"",
        url: String = "https://github.com/LinkFarore/Fusion3DS/releases/download/$tag/$name"
    ) = """{"tag_name":"$tag","draft":$draft,"prerelease":$prerelease,"assets":[
        {"name":"Fusion3DS-$tag-linux-x64.AppImage","size":5},
        {"name":"$name","size":$size,"digest":$digest,"browser_download_url":"$url"}]}"""

    private fun find(vararg entries: String, current: String = "0.3.0", all: Boolean = false) =
        UpdateChecker.findNewest("[${entries.joinToString()}]", current, all)

    @Test
    fun realList() {
        val url = "https://github.com/LinkFarore/Fusion3DS/releases/download/0.2.0/" +
            "Fusion3DS-0.2.0-android.apk"
        val newest = Release("0.2.0", url, 105710652, HEX)
        assertEquals(newest, UpdateChecker.findNewest(real, "0.1.0", false))
        assertEquals(newest, UpdateChecker.findNewest(real, "0.1.0-beta3", false))
        assertNull(UpdateChecker.findNewest(real, "0.2.0", false))
        assertNull(UpdateChecker.findNewest(real, "0.3.0", true))
        assertEquals("https://github.com/LinkFarore/Fusion3DS/releases/tag/0.2.0", newest.page)
    }

    @Test
    fun newestOfAll() {
        assertEquals("0.10.0", find(entry("0.4.0"), entry("0.10.0"), entry("0.9.1"))?.version)
        assertNull(find())
        // For computers only
        assertNull(find(entry(name = "Fusion3DS-0.4.0-windows-x64.zip")))
        assertNull(find("""{"tag_name":"0.4.0","draft":false,"prerelease":false,"assets":[]}"""))
        // Exactly our name
        assertNull(find(entry(name = "Fusion3DS-0.4.0-android.apk.apk")))
        assertNull(find(entry(name = "Fusion3DS-0.5.0-android.apk")))
        assertNull(find(entry(name = "fusion3ds-0.4.0-android.apk")))
    }

    @Test
    fun draftsAndPrereleases() {
        assertNull(find(entry(draft = "true"), all = true))
        assertNull(find(entry(prerelease = "true")))
        assertEquals("0.4.0", find(entry(prerelease = "true"), all = true)?.version)
        assertEquals("0.3.1", find(entry(prerelease = "true"), entry("0.3.1"))?.version)
        // The tag is enough, also if the box on GitHub was forgotten
        assertNull(find(entry("0.4.0-beta1")))
        assertEquals("0.3.1", find(entry("0.4.0-beta1"), entry("0.3.1"))?.version)
        assertEquals("0.4.0-beta1", find(entry("0.4.0-beta1"), all = true)?.version)
        // Who does not say it is not finished
        assertNull(find(entry(draft = "null"), all = true))
        assertNull(find(entry(prerelease = "null")))
    }

    @Test
    fun onlyThePage() {
        val page = Release("0.4.0")
        assertTrue(page.url.isEmpty())
        assertEquals(page, find(entry(digest = "null")))
        assertEquals(page, find(entry(digest = "\"\"")))
        assertEquals(page, find(entry(digest = "\"sha256:${HEX.drop(1)}\"")))
        assertEquals(page, find(entry(digest = "\"sha256:${HEX}0\"")))
        assertEquals(page, find(entry(digest = "\"sha512:$HEX\"")))
        assertEquals(page, find(entry(digest = "\"sha256:${HEX.drop(1)}g\"")))
        assertEquals(page, find(entry(size = "0")))
        assertEquals(page, find(entry(size = "-1")))
        assertEquals(page, find(entry(size = "null")))
        assertEquals(page, find(entry(size = "1073741825")))
        assertEquals(1073741824L, find(entry(size = "1073741824"))?.size)
        assertEquals(HEX, find(entry(digest = "\"sha256:${HEX.uppercase()}\""))?.sha256)

        val good = "https://github.com/LinkFarore/Fusion3DS/releases/download/0.4.0/" +
            "Fusion3DS-0.4.0-android.apk"
        assertEquals(good, find(entry(url = good))?.url)
        for (bad in listOf(
            good.replace("https", "http"),
            good.replace("github.com", "github.com.example.org"),
            good.replace("github.com", "github.com@example.org"),
            good.replace("LinkFarore", "Somebody"),
            good.replace("download/0.4.0", "download/0.3.0"),
            good.replace("download/0.4.0", "download/0.4.0/.."),
            "$good?a=b",
            ""
        )) {
            assertEquals(bad, page, find(entry(url = bad)))
        }
    }

    @Test
    fun oddEntries() {
        val good = entry("0.3.1")
        for (odd in listOf(
            "null", "5", "\"text\"", "[]", "{}",
            """{"tag_name":null}""",
            """{"tag_name":7,"draft":false,"prerelease":false}""",
            """{"tag_name":"0.4.0","draft":false,"prerelease":false}""",
            """{"tag_name":"0.4.0","draft":false,"prerelease":false,"assets":{}}""",
            """{"tag_name":"0.4.0","draft":false,"prerelease":false,"assets":[null,3,{}]}""",
            entry("0.4.0/../../x"),
            entry("0.4.0 "),
            entry("0.4.0%2f"),
            entry("neu")
        )) {
            assertEquals(odd, "0.3.1", find(odd, good)?.version)
        }
        for (bad in listOf("", "{}", "null", "[", "<html></html>", "{\"message\":\"limit\"}")) {
            assertThrows(bad, IllegalArgumentException::class.java) {
                UpdateChecker.findNewest(bad, "0.3.0", false)
            }
        }
    }

    @Test
    fun versions() {
        val inOrder = listOf(
            "0.1.0-alpha", "0.1.0-beta", "0.1.0-beta2", "0.1.0-beta3", "0.1.0-beta10", "0.1.0-rc1",
            "0.1.0", "0.1.1", "0.2.0", "0.3.0-u1", "0.3.0-u2", "0.3.0", "0.10.0", "1.0.0", "1.0.0.1"
        )
        for ((i, a) in inOrder.withIndex()) {
            for ((j, b) in inOrder.withIndex()) {
                assertEquals("$a $b", i.compareTo(j), sign(UpdateChecker.compareVersions(a, b)))
            }
        }
        assertEquals(0, UpdateChecker.compareVersions("1.0", "1.0.0"))
        assertEquals(0, UpdateChecker.compareVersions("v0.3.0", "0.3.0"))
        // Longer than any number of the processor
        UpdateChecker.compareVersions("99999999999999999999.1", "0.${"9".repeat(500)}")
    }

    private fun sign(number: Int) = number.compareTo(0)

    @Test
    fun redirects() {
        val list = URL(UpdateChecker.LIST)
        val file = URL("https://github.com/LinkFarore/Fusion3DS/releases/download/a")
        for (good in listOf(
            "https://github.com/a",
            "https://release-assets.githubusercontent.com/github-production-release-asset/1?a=b",
            "https://objects.githubusercontent.com:443/a",
            "https://OBJECTS.GitHubUserContent.com/a"
        )) {
            assertTrue(good, UpdateChecker.mayLead(file, URL(good)))
        }
        assertTrue(UpdateChecker.mayLead(list, URL("https://api.github.com/repositories/1")))
        assertFalse(UpdateChecker.mayLead(list, URL("http://api.github.com/repositories/1")))
        assertFalse(UpdateChecker.mayLead(list, URL("https://example.org/")))
        for (bad in listOf(
            "http://github.com/a",
            "ftp://github.com/a",
            "file:///etc/passwd",
            "https://github.com:8443/a",
            "https://user@github.com/a",
            "https://github.com@example.org/a",
            "https://example.org/github.com",
            "https://example.org#.githubusercontent.com",
            "https://example.org\\.githubusercontent.com/a",
            "https://githubusercontent.com/a",
            "https://evilgithubusercontent.com/a",
            "https://a.githubusercontent.com.example.org/a",
            "https://api.github.com/a",
            "https://github.com./a",
            "https:///a"
        )) {
            // Some of them are none for Java
            val url = runCatching { URL(bad) }.getOrNull()
            assertFalse(bad, url != null && UpdateChecker.mayLead(file, url))
        }
    }

    @Test
    fun appInTheFile() {
        val installed = AppFacts("app.fusion3ds", 100, setOf("aa"))
        fun faults(new: AppFacts) = UpdateChecker.faults(installed, new).size
        assertEquals(0, faults(installed.copy(versionCode = 101)))
        assertEquals(1, faults(installed))
        assertEquals(1, faults(AppFacts("app.fusion3ds", 99, setOf("aa"))))
        assertEquals(1, faults(AppFacts("app.fusion3ds.debug", 101, setOf("aa"))))
        assertEquals(1, faults(AppFacts("app.fusion3ds", 101, setOf("bb"))))
        assertEquals(1, faults(AppFacts("app.fusion3ds", 101, setOf("aa", "bb"))))
        assertEquals(1, faults(AppFacts("app.fusion3ds", 101, emptySet())))
        assertEquals(3, faults(AppFacts("other", 1, setOf("bb"))))
        // Nothing is the same as nothing, but nobody signed it
        val unsigned = installed.copy(signers = emptySet())
        assertEquals(1, UpdateChecker.faults(unsigned, unsigned.copy(versionCode = 101)).size)
    }
}
