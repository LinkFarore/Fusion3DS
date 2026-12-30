// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

package org.citra.citra_emu.fragments

import android.os.Bundle
import android.view.LayoutInflater
import android.view.View
import android.view.ViewGroup
import android.view.ViewGroup.MarginLayoutParams
import androidx.activity.addCallback
import androidx.core.view.ViewCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.isVisible
import androidx.core.view.updateLayoutParams
import androidx.core.view.updatePadding
import androidx.fragment.app.Fragment
import androidx.fragment.app.activityViewModels
import androidx.navigation.fragment.findNavController
import androidx.navigation.fragment.navArgs
import com.google.android.material.transition.MaterialSharedAxis
import org.citra.citra_emu.R
import org.citra.citra_emu.databinding.FooterWhatsNewBinding
import org.citra.citra_emu.databinding.FragmentWhatsNewBinding
import org.citra.citra_emu.databinding.HeaderWhatsNewBinding
import org.citra.citra_emu.databinding.ItemWhatsNewBinding
import org.citra.citra_emu.features.settings.model.CitraSettings
import org.citra.citra_emu.features.settings.ui.SettingsActivity
import org.citra.citra_emu.fusion.Links
import org.citra.citra_emu.fusion.News
import org.citra.citra_emu.fusion.NewsEntry
import org.citra.citra_emu.fusion.NewsTarget
import org.citra.citra_emu.fusion.PictureChoiceSheet
import org.citra.citra_emu.fusion.WhatsNewEntries
import org.citra.citra_emu.viewmodel.HomeViewModel

/** What was added or moved in each release. It opens by itself once after an update. */
class WhatsNewFragment : Fragment() {
    private var _binding: FragmentWhatsNewBinding? = null
    private val binding get() = _binding!!

    private val homeViewModel: HomeViewModel by activityViewModels()
    private val args by navArgs<WhatsNewFragmentArgs>()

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
        _binding = FragmentWhatsNewBinding.inflate(inflater, container, false)
        return binding.root
    }

    override fun onViewCreated(view: View, savedInstanceState: Bundle?) {
        homeViewModel.setNavigationVisibility(visible = false, animated = true)
        homeViewModel.setStatusBarShadeVisibility(visible = false)

        binding.toolbarWhatsNew.setNavigationOnClickListener { leave() }
        requireActivity().onBackPressedDispatcher.addCallback(viewLifecycleOwner) { leave() }

        val since = args.since
        WhatsNewEntries.releases
            .filter { since == null || News.isNewer(it.number, since) }
            .forEach { release ->
                HeaderWhatsNewBinding.inflate(layoutInflater, binding.entries, true)
                    .root.text = getString(R.string.whats_new_in, release.number)
                release.entries.forEach { add(it) }
            }
        FooterWhatsNewBinding.inflate(layoutInflater, binding.entries, true)
            .root.setOnClickListener {
                Links.open(requireContext(), getString(R.string.prerelease_channel_update_link))
            }

        setInsets()
    }

    override fun onDestroyView() {
        super.onDestroyView()
        _binding = null
    }

    /** Only now the page counts as seen. Who closes the whole app before that sees it again. */
    private fun leave() {
        News.markShown(requireContext())
        findNavController().popBackStack()
    }

    private fun add(entry: NewsEntry) {
        ItemWhatsNewBinding.inflate(layoutInflater, binding.entries, true).apply {
            title.setText(entry.title)
            text.setText(entry.text)
            button.isVisible = entry.target != null
            entry.button?.let { button.setText(it) }
            entry.target?.let { target -> button.setOnClickListener { open(target) } }
        }
    }

    private fun open(target: NewsTarget) = when (target) {
        NewsTarget.GRAPHICS ->
            SettingsActivity.launch(requireContext(), CitraSettings.SECTION_RENDERER)

        NewsTarget.GENERAL ->
            SettingsActivity.launch(requireContext(), CitraSettings.SECTION_CORE)

        NewsTarget.ENHANCED -> PictureChoiceSheet.show(childFragmentManager)

        NewsTarget.SYSTEM_FILES -> findNavController().navigate(R.id.systemFilesFragment)
    }

    private fun setInsets() = ViewCompat.setOnApplyWindowInsetsListener(
        binding.root
    ) { _: View, windowInsets: WindowInsetsCompat ->
        val barInsets = windowInsets.getInsets(WindowInsetsCompat.Type.systemBars())
        val cutoutInsets = windowInsets.getInsets(WindowInsetsCompat.Type.displayCutout())

        listOf(binding.toolbarWhatsNew, binding.scrollWhatsNew).forEach {
            it.updateLayoutParams<MarginLayoutParams> {
                leftMargin = barInsets.left + cutoutInsets.left
                rightMargin = barInsets.right + cutoutInsets.right
            }
        }
        binding.scrollWhatsNew.updatePadding(bottom = barInsets.bottom)

        windowInsets
    }
}
