// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

namespace Common {

/// On processors with fast and slow cores, Windows keeps a program whose window is not in front on
/// the slow ones, also while it plays a game on a second screen. With `use`, this program may use
/// the fast ones then, too. Without it, Windows chooses. Does nothing on other systems.
void UseFastCores(bool use);

} // namespace Common
