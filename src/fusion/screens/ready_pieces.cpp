// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <array>
#include <string_view>
#include "fusion/screens/ready_pieces.h"

namespace Fusion::Pieces {

namespace {

struct Ready {
    std::array<u64, 3> games; ///< America, Europe and Japan
    std::string_view text;
};

// The positions were measured in the running American games.
constexpr std::array ReadyMade{
    // Mario Kart 7. A tap anywhere on its lower screen changes between the map around the player
    // and the whole track, and so do these pages. A new race begins with the first again, and then
    // the wrong page shows. So both have the lap, the coins and the map in one piece, which fits
    // either way.
    Ready{{0x0004000000030800, 0x0004000000030700, 0x0004000000030600},
          "page=Race small=hidden"
          " | lower=0:10:79:221 at=bottom-left of=window x=300 y=-300 size=7000 taps=off"
          " | lower=104:8:211:200 at=bottom-right of=window x=-300 y=-300 size=5200 opacity=90"
          " goes=2"
          " | page=Whole_track small=hidden"
          " | lower=0:10:123:221 at=bottom-left of=window x=300 y=-300 size=7000 taps=off"
          " | lower=125:8:190:200 at=bottom-right of=window x=-300 y=-300 size=5200 opacity=90"
          " goes=1"},
    // Xenoblade Chronicles 3D. Nothing on its lower screen can be tapped. The party lies a little
    // below the middle, where it leaves the texts of the upper screen free. The map lies below the
    // name and the health of an enemy.
    Ready{{0x000400000F700100, 0x000400000F700200, 0x000400000F700000},
          "page=Play small=hidden"
          " | lower=0:13:127:198 at=left of=window x=300 y=1100 size=6000 taps=off"
          " | lower=202:13:116:117 at=top-right of=window x=-300 y=7400 size=5600 taps=off"},
    // The Legend of Zelda: A Link Between Worlds. "Gear" and "Items" open a page of the game that
    // fills the lower screen. The wide button at its bottom closes it. B does so too, which the
    // pieces cannot notice, so a tap beside the large screen brings them back as well. The game
    // has the hearts at the bottom left and a sign for the A button at the bottom right.
    Ready{{0x00040000000EC300, 0x00040000000EC400, 0x00040000000EC200},
          "page=Play small=hidden"
          " | lower=54:13:182:181 at=top-right of=window x=-400 y=400 size=4000 opacity=90"
          " taps=off"
          " | lower=160:212:159:28 at=top-right of=window x=-400 y=7900 size=4580 goes=2"
          " | lower=1:212:157:28 at=top-right of=window x=-400 y=9400 size=4640 goes=2"
          " | lower=256:4:62:21 at=top-right of=window x=-400 y=10900 size=7000 taps=off"
          " | page=Menu small=hidden"
          " | upper=0:0:54:240 at=left x=0 y=0 opacity=0 goes=1"
          " | upper=346:0:54:240 at=right x=0 y=0 opacity=0 goes=1"
          " | lower=0:0:320:240 at=middle x=0 y=0 size=9000"
          " | lower=0:212:320:28 at=middle x=0 y=9540 size=9000 opacity=0 goes=1"},
};

} // Anonymous namespace

Pages ReadyFor(u64 title_id) {
    const auto found = std::ranges::find_if(ReadyMade, [title_id](const Ready& ready) {
        return std::ranges::find(ready.games, title_id) != ready.games.end();
    });
    return found == ReadyMade.end() ? Pages{} : Parse(found->text).value_or(Pages{});
}

} // namespace Fusion::Pieces
