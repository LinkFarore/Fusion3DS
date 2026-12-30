// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <functional>
#include <optional>
#include <variant>
#include "fusion/update/update.h"

/// What a check brings
struct UpdateFound {
    Fusion::Update::Problem problem{};              ///< Of the check
    std::optional<Fusion::Update::Release> release; ///< Nothing if this is the newest version
    /// Where this program is, or why it cannot replace itself
    std::variant<Fusion::Update::Place, Fusion::Update::Problem> place =
        Fusion::Update::Problem::NotOurs;
};

/// What the program has done by src/fusion/update. The preview programs put something made-up here,
/// to go through everything without a network.
struct UpdateWork {
    using Release = Fusion::Update::Release;
    using Place = Fusion::Update::Place;
    using Problem = Fusion::Update::Problem;

    // These take their time, so call them beside the window's thread
    std::function<UpdateFound(bool include_prereleases)> check;
    std::function<Problem(const Release&, const Place&, const Fusion::Update::Progress&)> download;
    std::function<Problem(const Release&, const Place&)> install;
    std::function<void()> clean_up; ///< At the start of the program

    std::function<bool(const Place&)> start; ///< At the very end of the program
    std::function<bool(const Place&)> undo;  ///< If it could not be started
};

UpdateWork& TheUpdateWork();
