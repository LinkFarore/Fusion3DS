// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

// Used in place of Crypto++'s config_os.h when building with clang-cl. That header stops the build if
// both __clang__ and _MSC_VER are defined, and does not use _MSC_VER for anything else. Compiler
// detection is in config_ver.h, which is included first so that it sees the real macros.

#pragma once

#include <cryptopp/config_ver.h>

#pragma push_macro("_MSC_VER")
#undef _MSC_VER
#include_next <cryptopp/config_os.h>
#pragma pop_macro("_MSC_VER")
