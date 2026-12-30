// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include "citra_qt/update_work.h"
#include "common/scm_rev.h"

namespace Update = Fusion::Update;

static UpdateFound Check(bool include_prereleases) {
    const Update::Answer answer = Update::Check(Common::g_build_fullname, include_prereleases);
    UpdateFound found{answer.problem, answer.release};
    if (found.release) {
        found.place = Update::FindPlace();
    }
    return found;
}

static void CleanUp() {
    const auto found = Update::FindPlace();
    if (const auto* const place = std::get_if<Update::Place>(&found)) {
        Update::CleanUp(*place);
    }
}

UpdateWork& TheUpdateWork() {
    static UpdateWork work{
        .check = Check,
        .download = Update::Download,
        .install = [](const Update::Release& release,
                      const Update::Place& place) { return Update::Install(release, place); },
        .clean_up = CleanUp,
        .start = Update::Start,
        .undo = Update::Undo,
    };
    return work;
}
