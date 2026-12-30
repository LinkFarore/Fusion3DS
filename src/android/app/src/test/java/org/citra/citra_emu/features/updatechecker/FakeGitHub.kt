// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

package org.citra.citra_emu.features.updatechecker

import java.io.IOException
import java.io.InputStream
import java.net.HttpURLConnection
import java.net.URL
import java.security.MessageDigest
import java.util.Collections

/** What a server says: a code, the bytes, and where it leads to */
class Reply(val code: Int, val body: ByteArray = ByteArray(0), val leadsTo: String? = null) {
    /** The connection breaks after so many bytes */
    var breaksAfter: Int? = null

    /** Called for each piece that is read */
    var onRead: () -> Unit = {}
}

/** Takes the place of the network. */
class FakeGitHub(val answer: FakeGitHub.(URL, from: Int) -> Reply) {
    class Request(val url: URL, val headers: Map<String, String>)

    val requests: MutableList<Request> = Collections.synchronizedList(mutableListOf())

    fun open(url: URL): HttpURLConnection = object : HttpURLConnection(url) {
        private val headers = mutableMapOf<String, String>()

        private val reply by lazy {
            check(!instanceFollowRedirects) { "Java would follow by itself" }
            check(connectTimeout > 0 && readTimeout > 0)
            requests += Request(url, headers)
            answer(
                url,
                headers["Range"]?.removePrefix("bytes=")?.removeSuffix("-")?.toInt() ?: 0
            )
        }

        override fun setRequestProperty(key: String, value: String) {
            headers[key] = value
        }

        override fun getResponseCode() = reply.code
        override fun getHeaderField(name: String) = reply.leadsTo.takeIf { name == "Location" }
        override fun getInputStream() = object : InputStream() {
            private var at = 0
            override fun read() = throw UnsupportedOperationException()
            override fun read(buffer: ByteArray, start: Int, length: Int): Int {
                reply.onRead()
                val limit = reply.breaksAfter ?: Int.MAX_VALUE
                if (at >= limit) {
                    throw IOException("Connection reset")
                }
                val count = minOf(length, 1000, reply.body.size - at, limit - at)
                if (count == 0) {
                    return -1
                }
                reply.body.copyInto(buffer, start, at, at + count)
                at += count
                return count
            }
        }

        override fun connect() = Unit
        override fun disconnect() = Unit
        override fun usingProxy() = false
    }

    companion object {
        val file = ByteArray(10_000) { (it * 7 + it / 256).toByte() }
        val release = Release("0.4.0").let {
            it.copy(
                url = "https://github.com/LinkFarore/Fusion3DS/releases/download/0.4.0/${it.file}",
                size = file.size.toLong(),
                sha256 = UpdateDownload.toHex(MessageDigest.getInstance("SHA-256").digest(file))
            )
        }
        const val STORE = "https://release-assets.githubusercontent.com/a?b=c"

        val list = """[{"tag_name":"0.4.0","draft":false,"prerelease":false,"assets":[
            {"name":"${release.file}","size":${release.size},"digest":"sha256:${release.sha256}",
            "browser_download_url":"${release.url}"}]}]"""

        /** As GitHub does it: the file is somewhere else, and one can go on in the middle. */
        fun good(change: Reply.() -> Unit = {}) = FakeGitHub { url, from ->
            when (url.toString()) {
                UpdateChecker.LIST -> Reply(200, list.toByteArray())
                release.url -> Reply(302, leadsTo = STORE)
                STORE -> part(from).apply(change)
                else -> Reply(404)
            }
        }

        fun part(from: Int) =
            if (from == 0) Reply(200, file) else Reply(206, file.copyOfRange(from, file.size))
    }
}
