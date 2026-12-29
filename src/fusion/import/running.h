// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <string_view>

namespace Fusion::Import {

/// Whether an emulator is open right now: "Azahar", "Citra" or "Lime3DS". It may still write its
/// saves then. False if that cannot be told.
bool IsRunning(std::string_view name);

} // namespace Fusion::Import
