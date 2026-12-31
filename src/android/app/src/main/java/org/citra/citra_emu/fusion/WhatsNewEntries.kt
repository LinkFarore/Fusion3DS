// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

// Made by tools/whats_new.py from dist/whats_new. Do not change it here.

package org.citra.citra_emu.fusion

import androidx.annotation.StringRes
import org.citra.citra_emu.R

/** What the button of an entry opens */
enum class NewsTarget { GRAPHICS, GENERAL, ENHANCED, SYSTEM_FILES }

/** One thing on the page "What's New". A button without a text says "Show me". */
class NewsEntry(
    @StringRes val title: Int,
    @StringRes val text: Int,
    @StringRes val button: Int?,
    val target: NewsTarget?
)

class NewsRelease(val number: String, val entries: List<NewsEntry>)

object WhatsNewEntries {
    /** The newest first */
    val releases = listOf(
        NewsRelease(
            "0.4",
            listOf(
                NewsEntry(
                    R.string.news_0_4_play_now_title,
                    R.string.news_0_4_play_now_text,
                    null,
                    null
                ),
                NewsEntry(
                    R.string.news_0_4_small_screen_title,
                    R.string.news_0_4_small_screen_text,
                    null,
                    null
                ),
                NewsEntry(
                    R.string.news_0_4_lower_screen_large_title,
                    R.string.news_0_4_lower_screen_large_text,
                    null,
                    null
                ),
                NewsEntry(
                    R.string.news_0_4_ready_pieces_title,
                    R.string.news_0_4_ready_pieces_text,
                    null,
                    null
                ),
                NewsEntry(
                    R.string.news_0_4_game_profile_title,
                    R.string.news_0_4_game_profile_text,
                    null,
                    null
                ),
                NewsEntry(
                    R.string.news_0_4_mii_faces_title,
                    R.string.news_0_4_mii_faces_text,
                    null,
                    NewsTarget.SYSTEM_FILES
                ),
                NewsEntry(
                    R.string.news_0_4_lighter_effects_title,
                    R.string.news_0_4_lighter_effects_text,
                    null,
                    NewsTarget.GRAPHICS
                ),
                NewsEntry(
                    R.string.news_0_4_compressed_games_title,
                    R.string.news_0_4_compressed_games_text,
                    null,
                    null
                )
            )
        ),
        NewsRelease(
            "0.3",
            listOf(
                NewsEntry(
                    R.string.news_0_3_enhanced_title,
                    R.string.news_0_3_enhanced_text,
                    R.string.news_0_3_enhanced_button,
                    NewsTarget.ENHANCED
                ),
                NewsEntry(
                    R.string.news_0_3_update_title,
                    R.string.news_0_3_update_text,
                    null,
                    null
                ),
                NewsEntry(
                    R.string.news_0_3_sun_title,
                    R.string.news_0_3_sun_text,
                    null,
                    NewsTarget.GRAPHICS
                ),
                NewsEntry(
                    R.string.news_0_3_freezes_title,
                    R.string.news_0_3_freezes_text,
                    null,
                    null
                ),
                NewsEntry(
                    R.string.news_0_3_processor_first_title,
                    R.string.news_0_3_processor_first_text,
                    null,
                    NewsTarget.GRAPHICS
                ),
                NewsEntry(
                    R.string.news_0_3_recompile_again_title,
                    R.string.news_0_3_recompile_again_text,
                    null,
                    null
                ),
                NewsEntry(
                    R.string.news_0_3_news_title,
                    R.string.news_0_3_news_text,
                    null,
                    null
                )
            )
        ),
        NewsRelease(
            "0.2",
            listOf(
                NewsEntry(
                    R.string.news_0_2_looks_title,
                    R.string.news_0_2_looks_text,
                    null,
                    NewsTarget.GRAPHICS
                ),
                NewsEntry(
                    R.string.news_0_2_fast_forward_title,
                    R.string.news_0_2_fast_forward_text,
                    null,
                    NewsTarget.GENERAL
                )
            )
        )
    )
}
