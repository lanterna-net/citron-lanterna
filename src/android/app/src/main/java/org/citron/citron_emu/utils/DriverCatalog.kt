// SPDX-FileCopyrightText: 2026 citron Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

package org.citron.citron_emu.utils

import android.opengl.EGL14
import android.opengl.EGLConfig
import android.opengl.GLES20
import java.io.IOException

/** Turnip drivers for Adreno GPUs, straight from the releases of the people who build them. */
object DriverCatalog {
    class Entry(val name: String, val author: String, val asset: GitHub.Asset)

    private class Source(
        val repo: String,
        val author: String,
        val file: Regex,
        val generations: IntRange,
        val count: Int
    )

    // The best one for this emulator goes first: its author tests it with this family of emulators.
    private val sources = listOf(
        Source(
            "MrPurple666/purple-turnip",
            "MrPurple666",
            Regex("""turnip_mrpurple_(T\d+(?:v\d+)?)-toasted\.adpkg\.zip"""),
            6..8,
            3
        ),
        Source(
            "StevenMXZ/Adreno-Tools-Drivers",
            "StevenMXZ",
            Regex("""Turnip_v([\d.]+-R\d+)\.zip"""),
            6..7,
            2
        )
    )

    /** For example "Adreno (TM) 750", or an empty string if the system does not say. */
    val gpuName: String by lazy {
        // Lets the emulator test pretend: only adb can write these properties.
        val pretended = Runtime.getRuntime().exec(arrayOf("getprop", "debug.lanterna.gpu"))
            .inputStream.reader().use { it.readText().trim() }
        pretended.ifEmpty { readGpuName() }
    }

    /** 7 for an Adreno 750; null if it is not an Adreno these drivers are for. */
    fun generationOf(gpu: String): Int? =
        Regex("""Adreno\D*([678])\d\d\b""").find(gpu)?.groupValues?.get(1)?.toInt()

    /** Network. The first one is the recommended one. */
    fun find(generation: Int): List<Entry> {
        val suitable = sources.filter { generation in it.generations }
        var failure: IOException? = null
        val entries = suitable.flatMap { source ->
            try {
                GitHub.releases(source.repo).mapNotNull { assets ->
                    assets.firstNotNullOfOrNull { asset ->
                        source.file.matchEntire(asset.name)?.let {
                            Entry("Turnip ${it.groupValues[1]}", source.author, asset)
                        }
                    }
                }.take(source.count)
            } catch (e: IOException) {
                Log.warning("[DriverCatalog] ${source.repo}: ${e.message}")
                failure = e
                emptyList()
            }
        }
        if (entries.isEmpty()) {
            throw failure ?: IOException("No drivers found")
        }
        return entries
    }

    private fun readGpuName(): String {
        val display = EGL14.eglGetDisplay(EGL14.EGL_DEFAULT_DISPLAY)
        if (!EGL14.eglInitialize(display, IntArray(1), 0, IntArray(1), 0)) {
            return ""
        }
        val configs = arrayOfNulls<EGLConfig>(1)
        EGL14.eglChooseConfig(
            display,
            intArrayOf(
                EGL14.EGL_RENDERABLE_TYPE, EGL14.EGL_OPENGL_ES2_BIT,
                EGL14.EGL_SURFACE_TYPE, EGL14.EGL_PBUFFER_BIT,
                EGL14.EGL_NONE
            ),
            0, configs, 0, 1, IntArray(1), 0
        )
        val config = configs[0] ?: return ""
        val context = EGL14.eglCreateContext(
            display, config, EGL14.EGL_NO_CONTEXT,
            intArrayOf(EGL14.EGL_CONTEXT_CLIENT_VERSION, 2, EGL14.EGL_NONE), 0
        )
        val surface = EGL14.eglCreatePbufferSurface(
            display, config,
            intArrayOf(EGL14.EGL_WIDTH, 1, EGL14.EGL_HEIGHT, 1, EGL14.EGL_NONE), 0
        )
        try {
            EGL14.eglMakeCurrent(display, surface, surface, context)
            return GLES20.glGetString(GLES20.GL_RENDERER) ?: ""
        } finally {
            // The display is shared with the interface: do not terminate it.
            EGL14.eglMakeCurrent(
                display, EGL14.EGL_NO_SURFACE, EGL14.EGL_NO_SURFACE, EGL14.EGL_NO_CONTEXT
            )
            EGL14.eglDestroySurface(display, surface)
            EGL14.eglDestroyContext(display, context)
        }
    }
}
