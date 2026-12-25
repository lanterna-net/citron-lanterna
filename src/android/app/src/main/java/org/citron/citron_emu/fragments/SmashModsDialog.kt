// SPDX-FileCopyrightText: 2026 citron Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

package org.citron.citron_emu.fragments

import androidx.fragment.app.Fragment
import androidx.preference.PreferenceManager
import com.google.android.material.dialog.MaterialAlertDialogBuilder
import org.citron.citron_emu.NativeLibrary
import org.citron.citron_emu.R
import org.citron.citron_emu.model.Game
import org.citron.citron_emu.utils.GitHub
import org.citron.citron_emu.utils.Log
import org.citron.citron_emu.utils.SmashMods
import java.io.IOException

/** Asks before it touches the player's Smash mods, then installs SSBU Online Deluxe. */
object SmashModsDialog {
    private const val PREF_OFFERED = "SmashModsOffered"
    private const val MAX_SHOWN = 8

    /** Once in the life of the app, if Smash is in the library and does not have the mods. */
    fun offerOnce(fragment: Fragment, games: List<Game>) {
        if (games.none { SmashMods.isSmash(it.programId) } || SmashMods.isInstalled()) {
            return
        }
        val preferences = PreferenceManager.getDefaultSharedPreferences(fragment.requireContext())
        if (preferences.getBoolean(PREF_OFFERED, false)) {
            return
        }
        preferences.edit().putBoolean(PREF_OFFERED, true).apply()
        ask(fragment, fragment.getString(R.string.smash_mods_offer) + "\n\n")
    }

    fun ask(fragment: Fragment, introduction: String = "", onDone: () -> Unit = {}) {
        val context = fragment.requireContext()
        val others = SmashMods.otherMods()
        val dialog = MaterialAlertDialogBuilder(context).setTitle(R.string.smash_mods)
        if (others.isEmpty()) {
            dialog
                .setMessage(introduction + context.getString(R.string.smash_mods_question))
                .setPositiveButton(R.string.install) { _, _ -> install(fragment, false, onDone) }
                .setNegativeButton(R.string.smash_mods_not_now, null)
        } else {
            val list = others.take(MAX_SHOWN).joinToString("\n") { "• $it" } +
                if (others.size > MAX_SHOWN) "\n…" else ""
            dialog
                .setMessage(introduction + context.getString(R.string.smash_mods_others, list))
                .setPositiveButton(R.string.smash_mods_keep) { _, _ ->
                    install(fragment, true, onDone)
                }
                .setNeutralButton(R.string.smash_mods_back_up) { _, _ ->
                    install(fragment, false, onDone)
                }
                .setNegativeButton(android.R.string.cancel, null)
        }
        dialog.show()
    }

    private fun install(fragment: Fragment, keepOthers: Boolean, onDone: () -> Unit) {
        val context = fragment.requireContext().applicationContext
        ProgressDialogFragment.newInstance(
            fragment.requireActivity(),
            R.string.smash_mods_installing,
            true
        ) { progress, _ ->
            if (NativeLibrary.isRunning()) {
                return@newInstance context.getString(R.string.smash_mods_running)
            }
            try {
                val backup = SmashMods.install(keepOthers, progress)
                fragment.activity?.runOnUiThread(onDone)
                MessageDialogFragment.newInstance(
                    titleId = R.string.smash_mods_ready,
                    descriptionString = context.getString(R.string.smash_mods_ready_description) +
                        if (backup != null) {
                            "<br><br>" + context.getString(R.string.smash_mods_backup, backup.name)
                        } else {
                            ""
                        }
                )
            } catch (_: GitHub.Cancelled) {
                context.getString(R.string.smash_mods_cancelled)
            } catch (e: IOException) {
                Log.error("[SmashMods] ${e.message}")
                MessageDialogFragment.newInstance(
                    titleId = R.string.smash_mods_failed,
                    descriptionId = R.string.smash_mods_failed_description
                )
            }
        }.show(fragment.parentFragmentManager, ProgressDialogFragment.TAG)
    }
}
