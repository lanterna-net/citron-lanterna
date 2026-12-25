// SPDX-FileCopyrightText: 2026 citron Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

package org.citron.citron_emu.fragments

import android.content.ClipData
import android.content.ClipboardManager
import android.content.Context
import android.content.Intent
import android.graphics.BitmapFactory
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.util.Base64
import android.view.LayoutInflater
import android.view.View
import android.view.ViewGroup
import android.view.inputmethod.EditorInfo
import android.widget.LinearLayout
import android.widget.Toast
import androidx.appcompat.app.AppCompatActivity
import androidx.core.view.ViewCompat
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.isVisible
import androidx.core.view.updatePadding
import androidx.fragment.app.Fragment
import androidx.fragment.app.activityViewModels
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.lifecycleScope
import androidx.lifecycle.repeatOnLifecycle
import androidx.navigation.findNavController
import com.google.android.material.dialog.MaterialAlertDialogBuilder
import com.google.android.material.transition.MaterialSharedAxis
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import org.citron.citron_emu.R
import org.citron.citron_emu.databinding.FragmentLanternaBinding
import org.citron.citron_emu.databinding.ListItemPersonBinding
import org.citron.citron_emu.model.HomeViewModel
import org.citron.citron_emu.utils.Lanterna
import org.citron.citron_emu.utils.ThemeHelper
import org.citron.citron_emu.utils.ViewUtils.updateMargins
import org.citron.citron_emu.views.LanternView

class LanternaFragment : Fragment() {
    private var _binding: FragmentLanternaBinding? = null
    private val binding get() = _binding!!

    private val homeViewModel: HomeViewModel by activityViewModels()

    private var shownPeople: Lanterna.People? = null

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enterTransition = MaterialSharedAxis(MaterialSharedAxis.X, true)
        returnTransition = MaterialSharedAxis(MaterialSharedAxis.X, false)
    }

    override fun onCreateView(
        inflater: LayoutInflater,
        container: ViewGroup?,
        savedInstanceState: Bundle?
    ): View {
        _binding = FragmentLanternaBinding.inflate(layoutInflater)
        return binding.root
    }

    override fun onViewCreated(view: View, savedInstanceState: Bundle?) {
        super.onViewCreated(view, savedInstanceState)
        homeViewModel.setNavigationVisibility(visible = false, animated = true)
        homeViewModel.setStatusBarShadeVisibility(visible = false)

        binding.toolbarLanterna.setNavigationOnClickListener {
            binding.root.findNavController().popBackStack()
        }

        binding.buttonSignIn.setOnClickListener { signIn() }
        binding.password.setOnEditorActionListener { _, action, _ ->
            (action == EditorInfo.IME_ACTION_DONE).also { if (it) signIn() }
        }
        binding.buttonCreateAccount.setOnClickListener {
            startActivity(Intent(Intent.ACTION_VIEW, Uri.parse(Lanterna.SITE + "#crear")))
        }
        binding.buttonCopyCode.setOnClickListener { copyFriendCode() }
        binding.buttonAddFriend.setOnClickListener { addFriend() }
        binding.friendCode.setOnEditorActionListener { _, action, _ ->
            (action == EditorInfo.IME_ACTION_DONE).also { if (it) addFriend() }
        }
        binding.buttonSignOut.setOnClickListener {
            Lanterna.signOut()
            showAccount()
        }

        setInsets()

        viewLifecycleOwner.lifecycleScope.launch {
            val ms = withContext(Dispatchers.IO) { Lanterna.ping() }
            binding.textConnection.text = if (ms < 0) {
                getString(R.string.lanterna_error_network)
            } else {
                getString(R.string.lanterna_connected, ms)
            }
        }

        viewLifecycleOwner.lifecycleScope.launch {
            repeatOnLifecycle(Lifecycle.State.STARTED) {
                while (true) {
                    showAccount()
                    delay(REFRESH_MS)
                }
            }
        }
    }

    // This screen is always night, whatever the theme of the app is.
    override fun onStart() {
        super.onStart()
        val window = requireActivity().window
        WindowCompat.getInsetsController(window, window.decorView).run {
            isAppearanceLightStatusBars = false
            isAppearanceLightNavigationBars = false
        }
    }

    override fun onStop() {
        super.onStop()
        ThemeHelper.setThemeMode(requireActivity() as AppCompatActivity)
    }

    override fun onDestroyView() {
        super.onDestroyView()
        shownPeople = null
        _binding = null
    }

    private fun showAccount() {
        val linked = Lanterna.isLinked()
        binding.signInForm.isVisible = !linked
        binding.account.isVisible = linked
        if (binding.buttonSignIn.isEnabled) { // not while a sign-in is on its way
            binding.lantern.target = if (linked) LanternView.LIT else LanternView.EMBER
        }
        if (!linked) {
            return
        }

        binding.textHello.text = getString(R.string.lanterna_hello, Lanterna.getUsername())
        binding.textFriendCode.text = Lanterna.getFriendCode()

        val people = Lanterna.people()
        if (people == shownPeople) {
            return
        }
        shownPeople = people
        binding.requestsTitle.isVisible = people.requests.isNotEmpty()
        showPeople(binding.requests, people.requests, areRequests = true)
        binding.textNoFriends.isVisible = people.friends.isEmpty()
        showPeople(
            binding.friends,
            people.friends.sortedWith(compareBy({ it.status == 0 }, { it.name.lowercase() })),
            areRequests = false
        )
    }

    private fun showPeople(
        list: LinearLayout,
        people: List<Lanterna.Person>,
        areRequests: Boolean
    ) {
        list.removeAllViews()
        for (person in people) {
            val row = ListItemPersonBinding.inflate(LayoutInflater.from(list.context), list, true)
            val picture = Base64.decode(person.image, Base64.DEFAULT)
            BitmapFactory.decodeByteArray(picture, 0, picture.size)?.let {
                row.picture.setImageBitmap(it)
            }
            row.name.text = person.name
            row.status.text = when {
                areRequests -> getString(R.string.lanterna_wants_to_be_friends)
                person.status == 0 -> getString(R.string.lanterna_offline)
                person.game.isEmpty() -> getString(R.string.lanterna_online)
                else -> getString(R.string.lanterna_playing, person.game)
            }
            row.root.alpha = if (areRequests || person.status != 0) 1f else 0.6f

            row.buttonAccept.isVisible = areRequests
            row.buttonAccept.contentDescription = getString(R.string.lanterna_accept, person.name)
            row.buttonAccept.setOnClickListener { change { Lanterna.acceptFriend(person.pid) } }
            row.buttonRemove.contentDescription = getString(
                if (areRequests) R.string.lanterna_decline else R.string.lanterna_remove,
                person.name
            )
            row.buttonRemove.setOnClickListener {
                if (areRequests) {
                    change { Lanterna.declineFriend(person.pid) }
                } else {
                    confirmRemoval(person)
                }
            }
        }
    }

    private fun confirmRemoval(person: Lanterna.Person) {
        MaterialAlertDialogBuilder(requireContext())
            .setTitle(getString(R.string.lanterna_remove, person.name))
            .setMessage(R.string.lanterna_remove_description)
            .setPositiveButton(android.R.string.ok) { _, _ ->
                change { Lanterna.removeFriend(person.pid) }
            }
            .setNegativeButton(android.R.string.cancel, null)
            .show()
    }

    private fun signIn() {
        val email = binding.email.text.toString().trim()
        val password = binding.password.text.toString()
        if (email.isEmpty() || password.isEmpty()) {
            showSignInError(R.string.lanterna_error_empty)
            return
        }

        binding.textSignInError.isVisible = false
        setSigningIn(true)
        viewLifecycleOwner.lifecycleScope.launch {
            val status = withContext(Dispatchers.IO) { Lanterna.signIn(email, password) }
            setSigningIn(false)
            if (Lanterna.isLinked()) {
                binding.password.text?.clear()
                showAccount()
                return@launch
            }
            showSignInError(
                when (status) {
                    0 -> R.string.lanterna_error_network
                    401 -> R.string.lanterna_error_password
                    403 -> R.string.lanterna_error_blocked
                    429 -> R.string.lanterna_error_too_many
                    else -> R.string.lanterna_error_server
                }
            )
        }
    }

    private fun setSigningIn(busy: Boolean) {
        binding.email.isEnabled = !busy
        binding.password.isEnabled = !busy
        binding.buttonSignIn.isEnabled = !busy
        binding.buttonSignIn.setText(
            if (busy) R.string.lanterna_signing_in else R.string.lanterna_sign_in
        )
        binding.lantern.target = if (busy) LanternView.BUSY else LanternView.EMBER
    }

    private fun showSignInError(message: Int) {
        binding.textSignInError.setText(message)
        binding.textSignInError.isVisible = true
    }

    private fun addFriend() {
        val code = binding.friendCode.text.toString().trim()
        if (code.isEmpty()) {
            return
        }
        change(R.string.lanterna_request_sent) {
            Lanterna.addFriend(code)
        }
    }

    /** Runs a change to the friend list and says how it went. */
    private fun change(success: Int? = null, action: () -> Boolean) {
        viewLifecycleOwner.lifecycleScope.launch {
            val done = withContext(Dispatchers.IO) { action() }
            if (done && success != null) {
                binding.friendCode.text?.clear()
            }
            val message = if (done) success else R.string.lanterna_error_friend
            message?.let { Toast.makeText(requireContext(), it, Toast.LENGTH_LONG).show() }
            showAccount()
        }
    }

    private fun copyFriendCode() {
        val clipboard =
            requireContext().getSystemService(Context.CLIPBOARD_SERVICE) as ClipboardManager
        clipboard.setPrimaryClip(
            ClipData.newPlainText(getString(R.string.lanterna_friend_code), Lanterna.getFriendCode())
        )
        // Newer versions of Android say it themselves.
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.TIRAMISU) {
            Toast.makeText(requireContext(), R.string.copied_to_clipboard, Toast.LENGTH_SHORT)
                .show()
        }
    }

    private fun setInsets() =
        ViewCompat.setOnApplyWindowInsetsListener(
            binding.root
        ) { _: View, windowInsets: WindowInsetsCompat ->
            val barInsets = windowInsets.getInsets(WindowInsetsCompat.Type.systemBars())
            val cutoutInsets = windowInsets.getInsets(WindowInsetsCompat.Type.displayCutout())
            val keyboardInsets = windowInsets.getInsets(WindowInsetsCompat.Type.ime())

            val leftInsets = barInsets.left + cutoutInsets.left
            val rightInsets = barInsets.right + cutoutInsets.right

            binding.toolbarLanterna.updateMargins(left = leftInsets, right = rightInsets)
            binding.scrollLanterna.updateMargins(left = leftInsets, right = rightInsets)
            binding.contentLanterna.updatePadding(
                bottom = maxOf(barInsets.bottom, keyboardInsets.bottom)
            )

            windowInsets
        }

    companion object {
        private const val REFRESH_MS = 3000L
    }
}
