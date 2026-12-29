// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <optional>
#include <string>
#include <string_view>

// What a player has already been shown: the first steps, and the page about what is new in a
// release. Fusion3DS 0.2 showed neither, it only remembered, so that later versions can tell apart:
//
//   first start with 0.3      nothing is stored               the first steps
//   first start with 0.2      setup_seen no,  news_seen 0.2   the news since 0.2, which offer the
//                                                             first steps, as 0.2 had none
//   began with a beta         setup_seen yes, news_seen 0.1   all news. The same when 0.2 was
//                                                             skipped and nothing is stored
//
// Releases are compared with each other and never with the version of the program, because one that
// somebody builds only has the number of a commit. The texts are in entries.h.
namespace Fusion::News {

/// The newest release there is something to tell about. Goes up with each of them, together with a
/// new file in dist/whats_new.
constexpr std::string_view Newest = "0.3";

/// For those who began with a beta. There was nothing to tell about it.
constexpr std::string_view Beta = "0.1";

/// What a settings file holds
struct Stored {
    std::optional<std::string> setup_seen;
    std::optional<std::string> news_seen;
    /// Whether it was written by Fusion3DS. Azahar's file, which a player can bring along, was not.
    bool from_fusion = false;
};

struct Seen {
    bool setup = false;
    std::string news;

    bool operator==(const Seen&) const = default;
};

/// Whether a release like "0.10" came after another. False when one of them is not a release.
bool IsNewer(std::string_view release, std::string_view than);

/// What the player has seen. What is stored counts, also when it is newer than this program. What
/// is missing or damaged is replaced: nobody misses news or sees the first steps again because of
/// it.
Seen Decide(const Stored& stored, std::string_view newest = Newest);

/// What opens by itself when the program starts without a game
enum class Page { None, FirstSteps, News };

/// Never both: the news offer the first steps to those who have not seen them.
Page AtStart(const Seen& seen, std::string_view newest = Newest);

/// What the player has seen after either of the pages was closed. Not for a page that was still
/// open when the whole program was closed. Never goes back to an older release.
Seen Shown(Seen seen, std::string_view newest = Newest);

} // namespace Fusion::News
