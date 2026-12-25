// SPDX-FileCopyrightText: 2026 citron Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

package org.citron.citron_emu.utils

import org.json.JSONArray
import org.json.JSONException
import java.io.File
import java.io.IOException
import java.net.URL
import java.security.MessageDigest
import javax.net.ssl.HttpsURLConnection

/** Files that people publish in their GitHub releases. Everything here blocks: it is network. */
object GitHub {
    private const val TIMEOUT_MS = 20000
    private const val ATTEMPTS = 3

    /** [size] is -1 and [sha256] is empty when GitHub does not tell them. */
    data class Asset(
        val name: String,
        val url: String,
        val size: Long = -1,
        val sha256: String = ""
    )

    class Cancelled : IOException()

    /** The files of each of the last releases, newest first. */
    fun releases(repo: String): List<List<Asset>> {
        val connection = open("https://api.github.com/repos/$repo/releases?per_page=20")
        try {
            val releases = JSONArray(connection.inputStream.reader().use { it.readText() })
            return List(releases.length()) { release ->
                val assets = releases.getJSONObject(release).getJSONArray("assets")
                List(assets.length()) {
                    val asset = assets.getJSONObject(it)
                    Asset(
                        asset.getString("name"),
                        asset.getString("browser_download_url"),
                        asset.getLong("size"),
                        asset.optString("digest").substringAfter("sha256:", "")
                    )
                }
            }
        } catch (e: JSONException) {
            throw IOException(e)
        } finally {
            connection.disconnect()
        }
    }

    /** A file of the last release. Unlike [releases], GitHub does not limit how often it is asked. */
    fun latest(repo: String, name: String) =
        Asset(name, "https://github.com/$repo/releases/latest/download/$name")

    /**
     * Leaves the whole file in [target], or throws and leaves [target] as it was.
     * @param onProgress Gets the bytes so far and returns true to cancel
     */
    fun download(asset: Asset, target: File, onProgress: (Long) -> Boolean = { false }) {
        val partial = File(target.path + ".part")
        target.parentFile?.mkdirs()
        try {
            var attempt = 1
            while (true) {
                try {
                    fetch(asset, partial, onProgress)
                    break
                } catch (e: Cancelled) {
                    throw e
                } catch (e: IOException) {
                    Log.warning("[GitHub] ${asset.name}, attempt $attempt: ${e.message}")
                    if (attempt++ == ATTEMPTS) {
                        throw e
                    }
                    Thread.sleep(1000L * attempt)
                }
            }
            if (!partial.renameTo(target)) {
                throw IOException("Could not write $target")
            }
        } finally {
            partial.delete()
        }
    }

    private fun fetch(asset: Asset, target: File, onProgress: (Long) -> Boolean) {
        val connection = open(asset.url)
        try {
            val digest = MessageDigest.getInstance("SHA-256")
            var done = 0L
            connection.inputStream.use { input ->
                target.outputStream().use { output ->
                    val buffer = ByteArray(64 * 1024)
                    while (true) {
                        val read = input.read(buffer)
                        if (read < 0) {
                            break
                        }
                        output.write(buffer, 0, read)
                        digest.update(buffer, 0, read)
                        done += read
                        if (onProgress(done)) {
                            throw Cancelled()
                        }
                    }
                }
            }
            val size = if (asset.size >= 0) asset.size else connection.contentLengthLong
            if (done == 0L || (size >= 0 && done != size)) {
                throw IOException("Got $done of $size bytes")
            }
            val sha256 = digest.digest().joinToString("") { "%02x".format(it) }
            if (asset.sha256.isNotEmpty() && !asset.sha256.equals(sha256, ignoreCase = true)) {
                throw IOException("The file is not the one its author published")
            }
        } finally {
            connection.disconnect()
        }
    }

    private fun open(url: String): HttpsURLConnection {
        // HttpsURLConnection never follows a redirect to plain HTTP.
        val connection = URL(url).openConnection() as HttpsURLConnection
        connection.connectTimeout = TIMEOUT_MS
        connection.readTimeout = TIMEOUT_MS
        connection.setRequestProperty("Accept-Encoding", "identity")
        if (connection.responseCode != HttpsURLConnection.HTTP_OK) {
            connection.disconnect()
            throw IOException("GitHub answered ${connection.responseCode}")
        }
        return connection
    }
}
