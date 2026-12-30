// Copyright 2025-2026 Citra Emulator Project / Azahar Emulator Project
// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <utility>
#include <vector>
#include <json.hpp>
#include "common/logging/log.h"
#include "fusion/update/parts.h"

namespace Fusion::Update {

namespace {

constexpr u64 MaxFile = 1ULL << 30;

std::vector<int> GetNumbers(std::string_view text) {
    std::vector<int> numbers;
    bool in_number = false;
    for (const char c : text) {
        const bool is_digit = c >= '0' && c <= '9';
        if (is_digit) {
            if (!in_number) {
                numbers.push_back(0);
            }
            numbers.back() = numbers.back() % 100000000 * 10 + (c - '0');
        }
        in_number = is_digit;
    }
    // 1.0 is the same as 1.0.0
    while (!numbers.empty() && numbers.back() == 0) {
        numbers.pop_back();
    }
    return numbers;
}

int CompareNumbers(std::string_view a, std::string_view b) {
    const auto x = GetNumbers(a);
    const auto y = GetNumbers(b);
    return x < y ? -1 : (y < x ? 1 : 0);
}

using Json = nlohmann::json;

std::string GetText(const Json& object, const char* key) {
    const auto found = object.find(key);
    return found != object.end() && found->is_string() ? found->get<std::string>() : std::string{};
}

std::optional<bool> GetFlag(const Json& object, const char* key) {
    const auto found = object.find(key);
    return found != object.end() && found->is_boolean() ? std::optional{found->get<bool>()}
                                                        : std::nullopt;
}

/// It becomes a part of names and addresses.
bool IsTag(std::string_view tag) {
    const auto is_plain = [](char letter) {
        return (letter >= '0' && letter <= '9') || (letter >= 'A' && letter <= 'Z') ||
               (letter >= 'a' && letter <= 'z');
    };
    return !tag.empty() && tag.size() <= 64 && is_plain(tag.front()) &&
           tag.find("..") == tag.npos && std::ranges::all_of(tag, [&](char letter) {
               return is_plain(letter) || letter == '.' || letter == '-';
           });
}

/// How the name of the file for a system ends
struct Ending {
    std::string_view system;
    std::string_view type;
};

Ending EndingFor(System system) {
    switch (system) {
    case System::Windows:
        return {"-windows-x64", ".zip"};
    case System::Linux:
        return {"-linux-x64", ".AppImage"};
    case System::MacApple:
        return {"-mac-apple-silicon", ".zip"};
    case System::MacIntel:
        break;
    }
    return {"-mac-intel", ".zip"};
}

/// Nothing if the release has no file for the system
std::optional<Release> FindFile(const Json& files, const std::string& tag, System system) {
    const Ending ending = EndingFor(system);
    std::optional<Release> release;
    for (const Json& file : files) {
        const std::string name = GetText(file, "name");
        if (name.find(ending.system) == name.npos) {
            continue;
        }
        if (!release) {
            release = Release{.version = tag}; // At least its page can help
        }
        const auto size = file.find("size");
        const std::string url = GetText(file, "browser_download_url");
        const std::string digest = GetText(file, "digest");
        const std::string_view sum = std::string_view{digest}.substr(0, digest.find(':') + 1);
        const std::string hex = digest.substr(sum.size());
        if (name == "Fusion3DS-" + tag + std::string{ending.system} + std::string{ending.type} &&
            url ==
                "https://github.com/LinkFarore/Fusion3DS/releases/download/" + tag + '/' + name &&
            size != file.end() && size->is_number_unsigned() && size->get<u64>() > 0 &&
            size->get<u64>() <= MaxFile && sum == "sha256:" && hex.size() == 64 &&
            hex.find_first_not_of("0123456789abcdef") == hex.npos) {
            *release = {tag, name, url, size->get<u64>(), hex};
        }
    }
    return release;
}

} // Anonymous namespace

int CompareVersions(const std::string& a, const std::string& b) {
    // Such as 0.1.0-beta2: the numbers, and a stage that a finished version does not have
    const auto split = [](const std::string& version) {
        const std::size_t dash = version.find('-');
        return std::pair{version.substr(0, dash),
                         dash == std::string::npos ? std::string{} : version.substr(dash + 1)};
    };
    const auto [main_a, stage_a] = split(a);
    const auto [main_b, stage_b] = split(b);
    if (const int main = CompareNumbers(main_a, main_b); main != 0) {
        return main;
    }
    if (stage_a.empty() || stage_b.empty()) {
        return static_cast<int>(stage_a.empty()) - static_cast<int>(stage_b.empty());
    }
    const auto name = [](const std::string& stage) {
        return stage.substr(0, stage.find_first_of("0123456789.-"));
    };
    if (const int names = name(stage_a).compare(name(stage_b)); names != 0) {
        return names;
    }
    return CompareNumbers(stage_a, stage_b);
}

Answer ReadList(std::string_view list, const std::string& version, bool include_prereleases,
                System system) {
    const Json releases = Json::parse(list, nullptr, false);
    if (!releases.is_array()) {
        LOG_ERROR(Frontend, "The answer of GitHub is no list");
        return {Problem::BadAnswer, {}};
    }
    std::optional<Release> newest;
    bool has_release = releases.empty();
    for (const Json& release : releases) {
        const std::string tag = GetText(release, "tag_name");
        const auto draft = GetFlag(release, "draft");
        const auto prerelease = GetFlag(release, "prerelease");
        const auto files = release.find("assets");
        if (!IsTag(tag) || !draft || !prerelease || files == release.end() || !files->is_array()) {
            continue; // The others can still be right
        }
        has_release = true;
        // A tag such as 0.4.0-beta1 is enough, because the box on GitHub is easily forgotten
        const bool is_unfinished = *prerelease || tag.find('-') != tag.npos;
        if (!*draft && (!is_unfinished || include_prereleases) &&
            CompareVersions(tag, newest ? newest->version : version) > 0) {
            if (auto found = FindFile(*files, tag, system)) {
                newest = std::move(found);
            }
        }
    }
    if (!has_release) {
        LOG_ERROR(Frontend, "The answer of GitHub has no release that can be read");
        return {Problem::BadAnswer, {}};
    }
    return {Problem::None, std::move(newest)};
}

std::optional<Release> FindNewest(std::string_view list, const std::string& version,
                                  bool include_prereleases, System system) {
    return ReadList(list, version, include_prereleases, system).release;
}

} // namespace Fusion::Update
