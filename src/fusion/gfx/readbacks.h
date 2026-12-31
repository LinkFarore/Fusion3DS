// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <chrono>
#include <string>
#include "common/common_types.h"

namespace VideoCore {
class SurfaceParams;
}

/**
 * Counts how often pictures are read back from the graphics card, and says why. The emulation
 * waits for the graphics card each time, so a game that causes it on every refresh is slow however
 * fast the graphics card is. The sums are in the log next to the line about the speed. All of it
 * is for the emulation's thread alone.
 */
namespace Fusion::Readbacks {

/// What asked for bytes whose newest version is on the graphics card.
enum class Cause : u8 {
    Memory, ///< The game's code or a service reads or writes the memory. The default
    Vertices,
    Indices,
    TextureCopySource,
    TextureCopyGap, ///< What lies between the rows that a texture copy writes
    TextureCopyByCpu,
    TransferSource,
    TransferByCpu,
    ColorTarget,
    DepthTarget,
    Texture,
    Display,
    Everything, ///< All is written back, for a save state or a changed setting
};

/// Names the cause of the readbacks that happen while it lives. The innermost one counts.
class Scope {
public:
    explicit Scope(Cause cause);
    ~Scope();

    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;

private:
    Cause outer;
};

/// Names the picture that needs the bytes, for the readbacks that happen while it lives.
class Wanted {
public:
    explicit Wanted(const VideoCore::SurfaceParams& picture);
    ~Wanted();

    Wanted(const Wanted&) = delete;
    Wanted& operator=(const Wanted&) = delete;
};

/// Notes that the game's code asks for `size` bytes, up to 8, or a service for more.
void NoteAccess(u32 size, bool is_write);

/// Notes that `size` bytes of the picture `newest` were read back, and how long that took.
void Note(const VideoCore::SurfaceParams& newest, u32 size, std::chrono::nanoseconds time);

/// Notes that the next readbacks for the picture that needs the bytes were left out in version
/// 0.1.0, which took what is there for something else.
void NoteStricter();

/// Notes a texture copy that wrote only the rows of a column, as what lies between them could have
/// needed a readback.
void NoteLoneColumn();

/// The readbacks of a time, for each refresh of the screen in it.
struct Summary {
    double count = 0;
    double kibibytes = 0;
    double milliseconds = 0;
    std::string causes; ///< What cost the most time comes first
};

/// Sums up the last `refreshes` and starts over.
Summary Take(u32 refreshes);

/// How often something was read back since the program started. For the tests.
u64 Count();

/// What a player can switch to compare, with variables of the environment.
struct Options {
    /// A texture copy into a part of the columns of a picture leaves the rest of it alone, and the
    /// pieces of a picture are read back at once. FUSION3DS_WHOLE_COPIES=1 turns this off.
    bool keeps_columns = true;
    /// What is below a draw target is not read back only because of a fill that newer pictures have
    /// replaced there. Without such a fill it is not read back either, so a game that needs it
    /// would have lost it anyway. FUSION3DS_KEEP_OLD_FILLS=1 turns this off, and so does the one
    /// above.
    bool skips_old_fills = true;
};

/// The tests change them.
Options& GetOptions();

} // namespace Fusion::Readbacks
