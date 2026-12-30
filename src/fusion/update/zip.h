// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>
#include "common/common_types.h"
#include "fusion/update/update.h"

namespace Fusion::Update {

/// A zip file as tools/packaging/package-windows.py makes it: one folder with everything in it.
/// Whatever that does not make is not allowed.
class Zip {
public:
    /// Reads the list of the files. Nothing if anything in it is not allowed.
    static std::optional<Zip> Open(const std::filesystem::path& path);

    /// Names without the folder around all, with "/". None could leave the folder that they are
    /// unpacked to, and no two are the same file on Windows.
    std::vector<std::string> Names() const;
    /// Of all files, unpacked
    u64 Size() const;

    /// Unpacks all into a new folder. They are on the drive when this returns.
    Problem Unpack(const std::filesystem::path& folder) const;

private:
    struct Entry {
        std::string name;
        u64 at; ///< Where its data is
        u64 packed;
        u64 size;
        u32 crc;
        bool is_deflated;
    };

    std::filesystem::path path;
    std::vector<Entry> entries;
};

} // namespace Fusion::Update
