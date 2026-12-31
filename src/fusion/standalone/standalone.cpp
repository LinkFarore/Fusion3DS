// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <charconv>
#include <string_view>
#include <system_error>
#include <vector>
#include <fmt/format.h>
#include <json.hpp>
#include "common/logging/log.h"
#include "fusion/import/import_files.h"
#include "fusion/standalone/standalone.h"

namespace fs = std::filesystem;

namespace Fusion::Standalone {

namespace {

constexpr std::size_t MAX_SIZE = 1 << 16;

fs::path FromUTF8(std::string_view text) {
    return fs::path(std::u8string(text.begin(), text.end()));
}

std::string ToUTF8(const fs::path& path) {
    const std::u8string text = path.generic_u8string();
    return {text.begin(), text.end()};
}

std::optional<u64> ReadID(std::string_view text) {
    u64 id{};
    const char* const end = text.data() + text.size();
    const auto [last, error] = std::from_chars(text.data(), end, id, 16);
    if (text.size() != 16 || error != std::errc{} || last != end || id == 0) {
        return std::nullopt;
    }
    return id;
}

bool WriteText(const fs::path& path, const std::string& text) {
    Import::File file(path, true);
    return file && file.Write(text.data(), text.size()) && file.Sync() && file.Close();
}

} // namespace

std::optional<Game> Read(const fs::path& folder) {
    Import::File file(folder / FILE_NAME, false);
    if (!file) {
        return std::nullopt;
    }
    std::vector<u8> text(MAX_SIZE);
    text.resize(file.Read(text));

    const auto json = nlohmann::json::parse(text.begin(), text.end(), nullptr, false);
    const auto string = [&json](const char* name) -> std::string {
        const auto it = json.find(name);
        return it != json.end() && it->is_string() ? it->get<std::string>() : std::string{};
    };
    const std::optional<u64> id = json.is_object() ? ReadID(string("title_id")) : std::nullopt;
    if (!id) {
        LOG_ERROR(Frontend, "{} does not say which game to start", FILE_NAME);
        return std::nullopt;
    }
    return Game{.title_id = *id, .name = string("name"), .file = string("file")};
}

bool Write(const fs::path& folder, const Game& game) {
    const nlohmann::ordered_json json{
        {"title_id", fmt::format("{:016X}", game.title_id)},
        {"name", game.name},
        {"file", game.file},
    };
    const std::string text =
        json.dump(4, ' ', false, nlohmann::json::error_handler_t::replace) + '\n';

    // First beside it, so that a full drive does not leave half a file
    const fs::path part = folder / (std::string(FILE_NAME) + ".part");
    bool written = WriteText(part, text);
    if (written) {
        std::error_code error;
        fs::rename(part, folder / FILE_NAME, error);
        written = !error;
    }
    if (!written) {
        LOG_ERROR(Frontend, "Could not write {}", FILE_NAME);
        std::error_code ignored;
        fs::remove(part, ignored);
    }
    return written;
}

fs::path FileOf(const fs::path& folder, const Game& game) {
    if (game.file.empty()) {
        return {};
    }
    return folder / FromUTF8(game.file); // A full path stays as it is
}

std::string PlaceOf(const fs::path& folder, const fs::path& file) {
    const fs::path inside = file.lexically_normal().lexically_relative(folder.lexically_normal());
    if (inside.empty() || *inside.begin() == "..") {
        return ToUTF8(file);
    }
    return ToUTF8(inside);
}

bool IsTooLong([[maybe_unused]] const fs::path& folder) {
#ifdef _WIN32
    // Tried on Windows 10: A Link Between Worlds has its save with 116 letters, not with 119
    static constexpr std::size_t MOST_LETTERS = 110;
    return folder.native().size() > MOST_LETTERS;
#else
    return false;
#endif
}

} // namespace Fusion::Standalone
