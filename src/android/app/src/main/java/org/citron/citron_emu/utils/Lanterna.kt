// SPDX-FileCopyrightText: 2026 citron Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

package org.citron.citron_emu.utils

import org.json.JSONArray
import org.json.JSONObject

/**
 * The Lanterna account. The functions marked with "network" block: never call them on the UI
 * thread.
 */
object Lanterna {
    const val SITE = "https://57.156.67.83/"

    data class Person(
        val pid: Long,
        val name: String,
        val status: Int,
        val game: String,
        val image: String
    )

    data class People(val friends: List<Person>, val requests: List<Person>)

    /** Keeps friends, presence and play time up to date for as long as the app lives. */
    external fun startSync()

    /** Nothing is sent or fetched while the app is not on screen. */
    external fun setVisible(visible: Boolean)

    external fun isLinked(): Boolean

    external fun getUsername(): String

    external fun getFriendCode(): String

    /** Network. Milliseconds to the server and back; negative when it could not be reached. */
    external fun ping(): Int

    /** Network. HTTP status of the answer: 200 signed in, 0 the server could not be reached. */
    external fun signIn(email: String, password: String): Int

    external fun signOut()

    /** Network. */
    external fun addFriend(code: String): Boolean

    /** Network. */
    external fun acceptFriend(pid: Long): Boolean

    /** Network. */
    external fun declineFriend(pid: Long): Boolean

    /** Network. */
    external fun removeFriend(pid: Long): Boolean

    private external fun getFriends(): String

    /** The people the last sync saw. */
    fun people(): People {
        val json = JSONObject(getFriends())
        return People(persons(json.getJSONArray("friends")), persons(json.getJSONArray("requests")))
    }

    private fun persons(array: JSONArray) = List(array.length()) {
        val person = array.getJSONObject(it)
        Person(
            person.getLong("pid"),
            person.getString("name"),
            person.getInt("status"),
            person.getString("game"),
            person.getString("image")
        )
    }
}
