// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <limits>
#include <system_error>
#include <utility>
#ifdef _WIN32
#include <thread>
#include <io.h>
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif
#include "fusion/import/import_files.h"

namespace fs = std::filesystem;

namespace Fusion::Import {

Reason ReasonOf(const std::error_code& error, bool writing) {
    if (error == std::errc::no_space_on_device
#ifndef _WIN32
        || error.value() == EDQUOT
#endif
    ) {
        return Reason::NoRoom;
    }
    if (writing) {
        return Reason::CannotWrite;
    }
    return error == std::errc::permission_denied ? Reason::NoAccess : Reason::CannotRead;
}

std::string Lower(std::string text) {
    for (char& letter : text) {
        if (letter >= 'A' && letter <= 'Z') {
            letter = static_cast<char>(letter - 'A' + 'a');
        }
    }
    return text;
}

fs::path WithSuffix(const fs::path& path, std::string_view suffix) {
    fs::path result = path;
    result += FromText(suffix);
    return result;
}

fs::path Root(const fs::path& path) {
    if (path.empty()) {
        return path;
    }
#ifdef _WIN32
    if (path.native().starts_with(L"\\\\?\\")) {
        return path; // It is one already. Not every library can make these normal.
    }
#endif
    fs::path normal = path.lexically_normal();
    if (!normal.has_filename() && normal.has_relative_path()) {
        normal = normal.parent_path(); // Without the separator at its end
    }
#ifdef _WIN32
    return fs::path{WithLongPrefix(normal.make_preferred().wstring())};
#else
    return normal;
#endif
}

Folders Rooted(const Folders& folders) {
    return {Root(folders.user), Root(folders.config), Root(folders.sdmc), Root(folders.nand)};
}

bool IsFolder(const fs::path& path) {
    std::error_code error;
    return !path.empty() && fs::is_directory(path, error);
}

bool IsThere(const fs::path& path) {
    std::error_code error;
    return fs::exists(fs::symlink_status(path, error));
}

bool IsLink(const fs::path& path) {
    std::error_code error;
    const fs::file_type type = fs::symlink_status(path, error).type();
    return type != fs::file_type::directory && type != fs::file_type::regular &&
           type != fs::file_type::not_found && type != fs::file_type::none;
}

bool IsJunk(const fs::path& name) {
    const std::string text = Lower(ToText(name));
    return text == ".ds_store" || text == "thumbs.db" || text == "desktop.ini" ||
           text.ends_with(PartSuffix);
}

namespace {

class Walker {
public:
    Walker(const fs::path& root_, const Visitor& visitor_) : root{root_}, visitor{visitor_} {}

    bool Run() {
        return Folder(root, {});
    }

private:
    void Tell(const fs::path& path, Reason reason, int code = 0) const {
        if (visitor.problem) {
            visitor.problem(path, reason, code);
        }
    }

    bool Folder(const fs::path& folder, const fs::path& relative) {
        std::error_code error;
        fs::directory_iterator entries(folder, error);
        if (error) {
            Tell(folder, ReasonOf(error, false), error.value());
            return true;
        }
        around.push_back(folder);
        for (const fs::directory_iterator end; entries != end; entries.increment(error)) {
            if (error) {
                break;
            }
            const fs::path path = entries->path();
            const fs::path name = path.filename();
            if (!IsJunk(name) && !Entry(path, relative / name)) {
                return false;
            }
        }
        if (error) {
            Tell(folder, ReasonOf(error, false), error.value());
        }
        around.pop_back();
        return true;
    }

    bool Entry(const fs::path& path, const fs::path& relative) {
        std::error_code error;
        const fs::file_status status = fs::status(path, error);
        if (status.type() == fs::file_type::directory) {
            if (around.size() >= MaxDepth || (IsLink(path) && LeadsBack(path))) {
                Tell(path, Reason::LinkLoops);
                return true;
            }
            return (!visitor.folder || visitor.folder(relative)) && Folder(path, relative);
        }
        if (status.type() == fs::file_type::regular) {
            FoundFile found{relative};
            found.bytes = fs::file_size(path, error);
            if (!error) {
                found.time = fs::last_write_time(path, error);
            }
            if (error) {
                Tell(path, ReasonOf(error, false), error.value());
                return true;
            }
            return !visitor.file || visitor.file(found);
        }
        if (status.type() == fs::file_type::not_found) {
            Tell(path, Reason::LinkBroken);
        } else if (error) {
            Tell(path, ReasonOf(error, false), error.value());
        } else {
            Tell(path, Reason::NoFile);
        }
        return true;
    }

    /// Whether a link leads to a folder around it. All of that would come along, again and again.
    bool LeadsBack(const fs::path& link) const {
        std::error_code error;
        const fs::path target = fs::canonical(link, error);
        return error || std::ranges::any_of(around, [&](const fs::path& folder) {
                   const fs::path real = fs::canonical(folder, error);
                   const auto [end, unused] = std::ranges::mismatch(target, real);
                   return error || end == target.end();
               });
    }

    const fs::path& root;
    const Visitor& visitor;
    std::vector<fs::path> around; ///< The folders that lead to where it is
};

} // Anonymous namespace

bool Walk(const fs::path& folder, const Visitor& visitor) {
    return Walker(folder, visitor).Run();
}

bool HasFiles(const fs::path& path) {
    std::error_code error;
    const fs::file_status status = fs::status(path, error);
    if (status.type() != fs::file_type::directory) {
        return IsThere(path);
    }
    bool found = false;
    const Visitor visitor{
        .file =
            [&found](const FoundFile&) {
                found = true;
                return false;
            },
        .problem = [&found](const fs::path&, Reason, int) { found = true; },
    };
    Walk(path, visitor);
    return found;
}

std::vector<FoundFile> ListFiles(const fs::path& path, bool* complete) {
    std::vector<FoundFile> files;
    std::error_code error;
    if (!fs::is_directory(path, error)) {
        files.push_back({{}, fs::file_size(path, error), fs::last_write_time(path, error)});
        return files;
    }
    const Visitor visitor{
        .file =
            [&files](const FoundFile& file) {
                files.push_back(file);
                return true;
            },
        .problem =
            [complete](const fs::path&, Reason, int) {
                if (complete) {
                    *complete = false;
                }
            },
    };
    Walk(path, visitor);
    std::ranges::sort(files, {}, &FoundFile::relative);
    return files;
}

bool AreAlike(const fs::path& a, const fs::path& b, u64 most) {
    bool complete = true;
    const std::vector<FoundFile> files = ListFiles(a, &complete);
    u64 bytes = 0;
    const bool same_names = std::ranges::equal(
        files, ListFiles(b, &complete), [&bytes](const FoundFile& x, const FoundFile& y) {
            bytes += x.bytes;
            return x.relative == y.relative && x.bytes == y.bytes;
        });
    if (!complete || !same_names || bytes > most) {
        return false;
    }
    std::vector<u8> first(1 << 18);
    std::vector<u8> second(first.size());
    return std::ranges::all_of(files, [&](const FoundFile& found) {
        const auto in = [&found](const fs::path& path) {
            return found.relative.empty() ? path : path / found.relative; // A file is only itself
        };
        File x(in(a), false);
        File y(in(b), false);
        for (std::size_t size = first.size(); x && y && size == first.size();) {
            size = x.Read(first);
            if (y.Read(second) != size || std::memcmp(first.data(), second.data(), size) != 0) {
                return false;
            }
        }
        return x && y;
    });
}

bool RemoveEmptyFolders(const fs::path& folder) {
    std::error_code error;
    std::vector<fs::path> inside;
    for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) {
        inside.push_back(it->path());
    }
    if (error) {
        return false;
    }
    for (const fs::path& path : inside) {
        if (fs::symlink_status(path, error).type() != fs::file_type::directory ||
            !RemoveEmptyFolders(path)) {
            return false;
        }
    }
    return fs::remove(folder, error) && !error;
}

bool MakeFolders(const fs::path& folder, std::error_code& error) {
    if (IsFolder(folder)) {
        error.clear();
        return true;
    }
    const fs::path parent = folder.parent_path();
    if (parent.empty() || parent == folder) {
        error = std::make_error_code(std::errc::no_such_file_or_directory);
        return false;
    }
    if (!MakeFolders(parent, error)) {
        return false;
    }
    fs::create_directory(folder, error);
    if (error && IsFolder(folder)) {
        error.clear();
    }
    return !error;
}

bool IsInside(const fs::path& path, const Folders& theirs, bool if_unknown) {
    std::error_code error;
    fs::path there = path;
    while (!fs::exists(there, error)) {
        const fs::path parent = there.parent_path();
        if (parent.empty() || parent == there) {
            return false;
        }
        there = parent;
    }
    there = fs::canonical(there, error);
    if (error) {
        return if_unknown;
    }
    for (;;) {
        for (const fs::path* const folder :
             {&theirs.user, &theirs.config, &theirs.sdmc, &theirs.nand}) {
            if (!folder->empty() && IsSameFolder(there, *folder)) {
                return true;
            }
        }
        const fs::path parent = there.parent_path();
        if (parent.empty() || parent == there) {
            return false;
        }
        there = parent;
    }
}

bool Move(const fs::path& from, const fs::path& to, std::error_code& error) {
#ifdef _WIN32
    for (int i = 0; i < 20; ++i) {
        fs::rename(from, to, error);
        if (error != std::errc::permission_denied &&
            error != std::error_code{32, std::system_category()}) { // ERROR_SHARING_VIOLATION
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
#else
    fs::rename(from, to, error);
#endif
    return !error;
}

void SyncFolder([[maybe_unused]] const fs::path& folder) {
#ifndef _WIN32
    if (const int file = open(folder.c_str(), O_RDONLY | O_CLOEXEC); file >= 0) {
        fsync(file);
        close(file);
    }
#endif
}

#ifdef _WIN32
Lock::Lock(const fs::path& path) {
    handle = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS,
                         FILE_ATTRIBUTE_NORMAL | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    is_busy = handle == INVALID_HANDLE_VALUE && GetLastError() == ERROR_SHARING_VIOLATION;
}

Lock::~Lock() {
    if (handle != INVALID_HANDLE_VALUE) {
        CloseHandle(handle);
    }
}
#else
Lock::Lock(const fs::path& path_) : path{path_} {
    handle = open(path.c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0644);
    is_busy = handle >= 0 && flock(handle, LOCK_EX | LOCK_NB) != 0 && errno == EWOULDBLOCK;
}

Lock::~Lock() {
    if (handle >= 0) {
        if (!is_busy) {
            unlink(path.c_str());
        }
        close(handle);
    }
}
#endif

File::File(const fs::path& path, bool write) {
#ifdef _WIN32
    file = _wfopen(path.c_str(), write ? L"wbN" : L"rbN");
#else
    file = std::fopen(path.c_str(), write ? "wbe" : "rbe");
#endif
    error = file ? 0 : errno;
    if (file) {
        std::setvbuf(file, nullptr, _IONBF, 0);
    }
}

File::~File() {
    Close();
}

bool File::Seek(u64 position) {
    if (position > static_cast<u64>(std::numeric_limits<long>::max()) ||
        std::fseek(file, static_cast<long>(position), SEEK_SET) != 0) {
        error = EINVAL;
    }
    return error == 0;
}

std::size_t File::Read(std::vector<u8>& buffer) {
    errno = 0;
    const std::size_t bytes = std::fread(buffer.data(), 1, buffer.size(), file);
    if (bytes < buffer.size() && std::ferror(file)) {
        error = errno ? errno : EIO;
    }
    return bytes;
}

bool File::Write(const void* data, std::size_t bytes) {
    errno = 0;
    if (std::fwrite(data, 1, bytes, file) != bytes) {
        error = errno ? errno : EIO;
    }
    return error == 0;
}

bool File::Sync() {
#ifdef _WIN32
    const bool good = _commit(_fileno(file)) == 0;
#else
    const bool good = fsync(fileno(file)) == 0 || errno == EINVAL || errno == ENOTSUP;
#endif
    if (!good) {
        error = errno;
    }
    return good;
}

bool File::Close() {
    if (file && std::fclose(std::exchange(file, nullptr)) != 0 && error == 0) {
        error = errno ? errno : EIO;
    }
    return error == 0;
}

std::error_code FromErrno(int code) {
    return {code, std::generic_category()};
}

std::optional<std::string> ReadText(const fs::path& path, int* code) {
    std::error_code error;
    if (!fs::is_regular_file(path, error)) {
        return std::nullopt; // Opening a pipe would wait for ever
    }
    File file(path, false);
    std::string text;
    std::vector<u8> buffer(1 << 16);
    while (file) {
        const std::size_t bytes = file.Read(buffer);
        text.append(reinterpret_cast<const char*>(buffer.data()), bytes);
        if (bytes < buffer.size()) {
            break;
        }
    }
    if (!file) {
        if (code) {
            *code = file.Error();
        }
        return std::nullopt;
    }
    return text;
}

std::error_code WriteText(const fs::path& path, std::string_view text) {
    const fs::path part = WithSuffix(path, PartSuffix);
    File file(part, true);
    if (file && (text.empty() || file.Write(text.data(), text.size()))) {
        file.Sync();
    }
    std::error_code error;
    if (!file.Close()) {
        std::error_code ignored;
        fs::remove(part, ignored);
        return FromErrno(file.Error());
    }
    if (!Move(part, path, error)) {
        std::error_code ignored;
        fs::remove(part, ignored);
    } else {
        SyncFolder(path.parent_path());
    }
    return error;
}

Ini ReadIni(const fs::path& path) {
    return Ini::Parse(ReadText(path).value_or(std::string{}));
}

std::optional<u64> ParseHex(std::string_view text, std::size_t digits) {
    if (text.size() != digits) {
        return std::nullopt;
    }
    u64 number = 0;
    for (const char letter : Lower(std::string{text})) {
        const bool digit = letter >= '0' && letter <= '9';
        if (!digit && (letter < 'a' || letter > 'f')) {
            return std::nullopt;
        }
        number = (number << 4) | static_cast<u64>(digit ? letter - '0' : letter - 'a' + 10);
    }
    return number;
}

PlayTimes ParsePlayTimes(std::string_view data) {
    PlayTimes times;
    std::array<u64, 2> entry;
    for (; data.size() >= sizeof(entry); data.remove_prefix(sizeof(entry))) {
        std::memcpy(entry.data(), data.data(), sizeof(entry));
        if (entry[0] != 0) {
            times[entry[0]] = entry[1];
        }
    }
    return times;
}

std::string WritePlayTimes(const PlayTimes& times) {
    std::string data;
    for (const auto& [title, seconds] : times) {
        const std::array<u64, 2> entry{title, seconds};
        data.append(reinterpret_cast<const char*>(entry.data()), sizeof(entry));
    }
    return data;
}

bool AddPlayTimes(PlayTimes& ours, const PlayTimes& theirs) {
    bool changed = false;
    for (const auto& [title, seconds] : theirs) {
        u64& mine = ours[title];
        if (mine < seconds) {
            mine = seconds;
            changed = true;
        }
    }
    return changed;
}

std::string ToText(const fs::path& path) {
    try {
        const std::u8string text = path.u8string();
        std::string result(text.begin(), text.end());
#ifdef _WIN32
        if (result.starts_with("\\\\?\\UNC\\")) {
            return "\\\\" + result.substr(8);
        }
        if (result.starts_with("\\\\?\\")) {
            return result.substr(4);
        }
#endif
        return result;
    } catch (const std::exception&) {
        return "?"; // A name that is no text
    }
}

fs::path FromText(std::string_view text) {
    try {
        return fs::path(std::u8string(text.begin(), text.end()));
    } catch (const std::exception&) {
        return {};
    }
}

std::wstring WithLongPrefix(std::wstring path) {
    std::ranges::replace(path, L'/', L'\\');
    if (path.starts_with(L"\\\\?\\") || path.starts_with(L"\\\\.\\")) {
        return path;
    }
    if (path.starts_with(L"\\\\")) {
        return L"\\\\?\\UNC\\" + path.substr(2);
    }
    if (path.size() >= 3 && path[1] == L':' && path[2] == L'\\') {
        return L"\\\\?\\" + path;
    }
    return path;
}

bool IsSameFolder(const fs::path& a, const fs::path& b) {
    std::error_code error;
    return fs::equivalent(a, b, error) && !error;
}

} // namespace Fusion::Import
