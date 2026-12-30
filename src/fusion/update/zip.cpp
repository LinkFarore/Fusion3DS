// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <cerrno>
#include <map>
#include <set>
#include <string_view>
#include <cryptopp/crc.h>
#include <cryptopp/simple.h>
#include <cryptopp/zinflate.h>
#include "common/logging/log.h"
#include "fusion/import/import_files.h"
#include "fusion/update/parts.h"
#include "fusion/update/zip.h"

namespace fs = std::filesystem;

namespace Fusion::Update {

namespace {

constexpr std::size_t MaxEntries = 20000;
constexpr u64 MaxSize = 2ULL << 30;
constexpr std::size_t MaxName = 512;

/// Reads numbers of a zip file. Beyond the end they are 0, which no check lets pass.
class Bytes {
public:
    explicit Bytes(std::vector<u8> data_) : data{std::move(data_)} {}

    std::size_t Size() const {
        return data.size();
    }
    u16 Get16(std::size_t at) const {
        return static_cast<u16>(Get(at) | Get(at + 1) << 8);
    }
    u32 Get32(std::size_t at) const {
        return Get16(at) | static_cast<u32>(Get16(at + 2)) << 16;
    }
    std::string Text(std::size_t at, std::size_t length) const {
        if (at > data.size() || length > data.size() - at) {
            return {};
        }
        return {data.begin() + static_cast<std::ptrdiff_t>(at),
                data.begin() + static_cast<std::ptrdiff_t>(at + length)};
    }

private:
    u32 Get(std::size_t at) const {
        return at < data.size() ? data[at] : 0;
    }

    std::vector<u8> data;
};

std::optional<Bytes> ReadPart(Import::File& file, u64 at, std::size_t length) {
    std::vector<u8> data(length);
    if (!file || !file.Seek(at) || file.Read(data) != length) {
        return std::nullopt;
    }
    return Bytes{std::move(data)};
}

/// The part of a path between two "/"
bool IsGoodPart(std::string_view part) {
    // Windows leaves dots and spaces at the end out. This is also "." and "..".
    if (part.empty() || part.ends_with('.') || part.ends_with(' ')) {
        return false;
    }
    const auto is_bad = [](char letter) {
        return letter < 0x20 || letter > 0x7E ||
               std::string_view{"\\:*?\"<>|"}.find(letter) != std::string_view::npos;
    };
    if (std::ranges::any_of(part, is_bad)) {
        return false;
    }
    // Windows opens a device for these, whatever comes after the dot
    std::string device = Import::Lower(std::string{part.substr(0, part.find('.'))});
    device.erase(device.find_last_not_of(' ') + 1);
    if (device.size() == 4 && (device.starts_with("com") || device.starts_with("lpt"))) {
        return device[3] < '0' || device[3] > '9';
    }
    return device != "con" && device != "prn" && device != "aux" && device != "nul" &&
           device != "conin$" && device != "conout$";
}

/// Everything that all names together have to keep to
class NameRules {
public:
    /// Whether a name may be there beside those before it
    bool Add(std::string_view name, bool is_folder) {
        if (name.size() > MaxName) {
            return false;
        }
        std::size_t start = 0;
        for (std::size_t end; (end = name.find('/', start)) != name.npos; start = end + 1) {
            if (!IsGoodPart(name.substr(start, end - start)) || !AddFolder(name.substr(0, end))) {
                return false;
            }
        }
        if (is_folder) {
            return start == name.size() && folders.size() > 0 && IsOneTop();
        }
        const std::string lower = Import::Lower(std::string{name});
        return start > 0 && IsGoodPart(name.substr(start)) && IsOneTop() &&
               !folders.contains(lower) && files.insert(lower).second;
    }

private:
    bool AddFolder(std::string_view folder) {
        const std::string lower = Import::Lower(std::string{folder});
        if (folder.find('/') == folder.npos) {
            tops.insert(std::string{folder});
        }
        const auto [found, is_new] = folders.emplace(lower, folder);
        return found->second == folder && !files.contains(lower);
    }
    bool IsOneTop() const {
        return tops.size() == 1;
    }

    std::set<std::string> tops;
    std::set<std::string> files;                ///< In small letters
    std::map<std::string, std::string> folders; ///< In small letters, and as they are written
};

/// The file that an entry is unpacked to
class Output {
public:
    Output(const fs::path& path, u64 size) : file{path, true}, left{size} {}

    bool Write(const u8* data, std::size_t length) {
        if (length > left) {
            is_wrong = true;
        }
        if (is_wrong || !file) {
            return false;
        }
        left -= length;
        sum.Update(data, length);
        return length == 0 || file.Write(data, length);
    }

    Problem Finish(u32 crc) {
        if (file) {
            file.Sync();
        }
        if (!file.Close()) {
            LOG_ERROR(Frontend, "Unpacking failed with error {}", file.Error());
            return ProblemOf(file.Error());
        }
        u32 found = 0;
        sum.Final(reinterpret_cast<u8*>(&found));
        return is_wrong || left != 0 || found != crc ? Problem::BadPackage : Problem::None;
    }

private:
    Import::File file;
    CryptoPP::CRC32 sum;
    u64 left;
    bool is_wrong = false;
};

class ToOutput final : public CryptoPP::Bufferless<CryptoPP::Sink> {
public:
    explicit ToOutput(Output& output_) : output{output_} {}

    std::size_t Put2(const CryptoPP::byte* data, std::size_t length, int, bool) override {
        output.Write(data, length);
        return 0;
    }

private:
    Output& output;
};

} // Anonymous namespace

std::optional<Zip> Zip::Open(const fs::path& path) {
    const auto fail = [](const char* reason) -> std::optional<Zip> {
        LOG_ERROR(Frontend, "The package is not as expected: {}", reason);
        return std::nullopt;
    };
    constexpr std::size_t EndSize = 22;
    constexpr std::size_t HeaderSize = 46;
    constexpr std::size_t LocalSize = 30;

    std::error_code error;
    const u64 file_size = fs::file_size(path, error);
    if (error || file_size < EndSize || file_size > MaxSize) {
        return fail("size");
    }
    Import::File file(path, false);
    const auto end = ReadPart(file, file_size - EndSize, EndSize);
    if (!end || end->Get32(0) != 0x06054b50) {
        return fail("end");
    }
    const std::size_t count = end->Get16(10);
    const u64 list_size = end->Get32(12);
    const u64 list_at = end->Get32(16);
    if (end->Get32(4) != 0 || end->Get16(8) != count || count == 0 || count > MaxEntries ||
        list_at + list_size != file_size - EndSize ||
        list_size > MaxEntries * (HeaderSize + MaxName)) {
        return fail("list");
    }
    const auto list = ReadPart(file, list_at, static_cast<std::size_t>(list_size));
    if (!list) {
        return fail("cannot be read");
    }

    Zip zip;
    zip.path = path;
    NameRules names;
    u64 size = 0;
    std::size_t at = 0;
    for (std::size_t i = 0; i < count; ++i) {
        const u16 flags = list->Get16(at + 8);
        const u16 method = list->Get16(at + 10);
        Entry entry{
            .packed = list->Get32(at + 20),
            .size = list->Get32(at + 24),
            .crc = list->Get32(at + 16),
            .is_deflated = method == 8,
        };
        const std::size_t name_size = list->Get16(at + 28);
        const std::string name = list->Text(at + HeaderSize, name_size);
        const u32 local_at = list->Get32(at + 42);
        const u32 type = list->Get32(at + 38) >> 28; // For Unix. 10 is a link, others are devices.
        // How well it was packed, sizes behind the data, and names in UTF-8 change nothing here
        if (list->Get32(at) != 0x02014b50 || (flags & ~0x080E) != 0 || name.empty() ||
            (method != 0 && method != 8) || (type != 0 && type != 4 && type != 8)) {
            return fail("entry");
        }
        at += HeaderSize + name_size + list->Get16(at + 30) + list->Get16(at + 32);
        const bool is_folder = name.ends_with('/');
        if (!names.Add(name, is_folder)) {
            return fail("name");
        }

        const auto local = ReadPart(file, local_at, LocalSize + name_size);
        if (!local || local->Get32(0) != 0x04034b50 || local->Get16(6) != flags ||
            local->Get16(8) != method || local->Get16(26) != name_size ||
            local->Text(LocalSize, name_size) != name) {
            return fail("entry in the file");
        }
        entry.at = u64{local_at} + LocalSize + name_size + local->Get16(28);
        size += entry.size;
        if (entry.at + entry.packed > list_at || size > MaxSize ||
            (!entry.is_deflated && entry.packed != entry.size) || (is_folder && entry.size != 0)) {
            return fail("size of an entry");
        }
        if (!is_folder) {
            entry.name = name.substr(name.find('/') + 1);
            zip.entries.push_back(std::move(entry));
        }
    }
    if (at != list->Size()) {
        return fail("more in the list");
    }
    return zip;
}

std::vector<std::string> Zip::Names() const {
    std::vector<std::string> names;
    for (const Entry& entry : entries) {
        names.push_back(entry.name);
    }
    return names;
}

u64 Zip::Size() const {
    u64 size = 0;
    for (const Entry& entry : entries) {
        size += entry.size;
    }
    return size;
}

Problem Zip::Unpack(const fs::path& folder) const {
    Import::File file(path, false);
    std::vector<u8> buffer;
    for (const Entry& entry : entries) {
        const fs::path target = Inside(folder, entry.name);
        std::error_code error;
        if (!Import::MakeFolders(target.parent_path(), error)) {
            return ProblemOf(error.default_error_condition().value());
        }
        if (!file || !file.Seek(entry.at)) {
            return Problem::BadPackage;
        }
        Output output(target, entry.size);
        try {
            CryptoPP::Inflator inflator(new ToOutput(output)); // Which it deletes
            for (u64 left = entry.packed; left > 0; left -= buffer.size()) {
                buffer.resize(static_cast<std::size_t>(std::min<u64>(left, 1 << 16)));
                if (file.Read(buffer) != buffer.size()) {
                    return Problem::BadPackage;
                }
                if (entry.is_deflated) {
                    inflator.Put(buffer.data(), buffer.size());
                } else {
                    output.Write(buffer.data(), buffer.size());
                }
            }
            if (entry.is_deflated) {
                inflator.MessageEnd();
            }
        } catch (const CryptoPP::Exception& exception) {
            LOG_ERROR(Frontend, "{}: {}", entry.name, exception.what());
            return Problem::BadPackage;
        }
        if (const Problem problem = output.Finish(entry.crc); problem != Problem::None) {
            LOG_ERROR(Frontend, "Could not unpack {}", entry.name);
            return problem;
        }
    }
    return Problem::None;
}

} // namespace Fusion::Update
