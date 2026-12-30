// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

package org.citra.citra_emu.features.updatechecker

import android.content.ContentProvider
import android.content.ContentValues
import android.content.pm.PackageManager
import android.net.Uri
import java.net.HttpURLConnection
import java.net.URL

/**
 * For trying out updates, see tools/checks/update_server.py. Only the build type "updateTest" has
 * it. Every address leads to a server on the computer, and the key of this app counts as ours. All
 * else is as in a release. A provider, because Android makes it before anything else.
 */
class UpdateTestDoor : ContentProvider() {
    override fun onCreate(): Boolean {
        val context = requireContext()
        Updates.key = AndroidInstaller.facts(
            context.packageManager.getPackageInfo(
                context.packageName,
                PackageManager.GET_SIGNING_CERTIFICATES
            )
        ).signers.first()
        Updates.open = {
            URL("http://127.0.0.1:8099/${it.host}${it.file}").openConnection() as HttpURLConnection
        }
        return true
    }

    override fun query(
        uri: Uri,
        projection: Array<String>?,
        selection: String?,
        arguments: Array<String>?,
        order: String?
    ) = null

    override fun getType(uri: Uri) = null

    override fun insert(uri: Uri, values: ContentValues?) = null

    override fun delete(uri: Uri, selection: String?, arguments: Array<String>?) = 0

    override fun update(
        uri: Uri,
        values: ContentValues?,
        selection: String?,
        arguments: Array<String>?
    ) = 0
}
