// SPDX-FileCopyrightText: 2026 citron Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

package org.citron.citron_emu.utils

import java.io.File
import java.io.IOException

/**
 * SSBU Online Deluxe and what it needs, straight from the releases of their authors. The desktop
 * version does the same in src/web_service/ssbu_mod_installer.cpp: keep both lists equal.
 */
object SmashMods {
    private const val TITLE_ID = "01006A800016E000"
    private val PROGRAM_ID = TITLE_ID.toLong(16)

    private class Mod(val repo: String, val file: String)

    private val mods = listOf(
        Mod("raytwo/arcropolis", "release.zip"),
        // After arcropolis: its loader replaces the skyline one, as Online Deluxe 2.0.0 asks.
        Mod("WuBoytH/ozone", "ozone.zip"),
        Mod("ultimate-research/nro-hook-plugin", "libnro_hook.nro"),
        Mod("HDR-Development/smashline", "libsmashline_plugin.nro"),
        Mod("Coolsonickirby/imgui-smash", "libimgui_smash.nro"),
        Mod("project-ultelier/ssbu-pia-interface", "libssbu_pia_manager.nro"),
        Mod("project-ultelier/smash-ultelier", "ssbusync.zip"),
        Mod("saad-script/ssbu-online-deluxe", "libssbu_online_deluxe.nro")
    )

    // The overclock of Online Deluxe 1.x, which 2.0.0 asks to remove.
    private const val OLD_OVERCLOCK = "libnx_over.nro"

    // Every plugin that Online Deluxe brings; anything else is a mod the player added.
    private val plugins = setOf(
        "libarcropolis.nro", "libimgui_smash.nro", "libnro_hook.nro", OLD_OVERCLOCK,
        "libsmashline_plugin.nro", "libssbu_oc_bridge.nro", "libssbu_online_deluxe.nro",
        "libssbu_pia_manager.nro", "libssbusync.nro"
    )

    private const val GAME = "atmosphere/contents/$TITLE_ID"
    private const val SKYLINE = "$GAME/romfs/skyline"
    private val sdmc get() = File(DirectoryInitialization.userDirectory, "sdmc")
    private val skyline get() = File(sdmc, SKYLINE)

    fun isSmash(programId: String) = programId.toLongOrNull() == PROGRAM_ID

    // An early version left out the menus of arcropolis: that one needs installing again.
    fun isInstalled() = File(skyline, "plugins/libssbu_online_deluxe.nro").exists() &&
        File(sdmc, "ultimate/arcropolis/resources/config.json").exists()

    fun otherMods(): List<String> =
        File(skyline, "plugins").list().orEmpty()
            .filter { it.endsWith(".nro") && it !in plugins }.sorted()

    /**
     * Network. Downloads everything first, so that a failure leaves the player's mods as they were.
     * @param onProgress Gets how many of how many are ready, and returns true to cancel
     * @return The folder where the previous mods were saved, if there were any
     */
    fun install(keepOthers: Boolean, onProgress: (max: Long, progress: Long) -> Boolean): File? {
        // Next to the mods, and not in the cache of the system, to move the files in one go.
        val work = File(DirectoryInitialization.userDirectory, "cache/smash_mods")
        work.deleteRecursively()
        try {
            val ready = File(work, "ready")
            mods.forEachIndexed { index, mod ->
                fun cancelled() = onProgress(mods.size.toLong(), index.toLong())
                val file = File(work, mod.file)
                GitHub.download(GitHub.latest(mod.repo, mod.file), file) { cancelled() }
                if (file.extension == "zip") {
                    unpack(file, File(work, "unzipped-$index"), ready)
                } else {
                    file.copyTo(File(ready, "$SKYLINE/plugins/${mod.file}"), overwrite = true)
                }
            }
            if (onProgress(mods.size.toLong(), mods.size.toLong())) {
                throw GitHub.Cancelled()
            }
            return replaceMods(ready, keepOthers)
        } finally {
            work.deleteRecursively()
        }
    }

    private fun unpack(zip: File, folder: File, ready: File) {
        try {
            FileUtil.unzipToInternalStorage(zip.path, folder)
        } catch (e: SecurityException) {
            throw IOException(e)
        }
        // ozone.zip has just the game's exefs folder, without the path to it.
        if (File(folder, "exefs").isDirectory) {
            folder.copyRecursively(File(ready, GAME), overwrite = true)
            return
        }
        val source = folder.walk().firstOrNull { it.isDirectory && it.name == "atmosphere" }
            ?: throw IOException("${zip.name} has no atmosphere folder")
        source.copyRecursively(File(ready, "atmosphere"), overwrite = true)
        // The menus of arcropolis, which go in the root of the card.
        val ultimate = File(source.parentFile, "ultimate")
        if (ultimate.isDirectory) {
            ultimate.copyRecursively(File(ready, "ultimate"), overwrite = true)
        }
    }

    private fun replaceMods(ready: File, keepOthers: Boolean): File? {
        var backup: File? = null
        if (!skyline.list().isNullOrEmpty()) {
            backup = File(skyline.path + ".backup_${System.currentTimeMillis() / 1000}")
            if (!skyline.renameTo(backup)) {
                throw IOException("Could not save the previous mods")
            }
        }
        try {
            if (keepOthers && backup != null) {
                backup.copyRecursively(skyline)
                File(skyline, "plugins/$OLD_OVERCLOCK").delete()
            }
            ready.copyRecursively(sdmc, overwrite = true)
        } catch (e: IOException) {
            skyline.deleteRecursively()
            backup?.renameTo(skyline)
            throw e
        }
        return backup
    }
}
