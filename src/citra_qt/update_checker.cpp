// Copyright 2025-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#include <algorithm>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include <httplib.h>
#include <json.hpp>
#include "common/logging/log.h"
#include "common/system_certificates.h"
#include "update_checker.h"

static std::optional<std::string> GetResponse(std::string url, std::string path) {
    constexpr std::size_t timeout_seconds = 15;

    std::unique_ptr<httplib::Client> client = std::make_unique<httplib::Client>(url);
    client->set_connection_timeout(timeout_seconds);
    client->set_read_timeout(timeout_seconds);
    client->set_write_timeout(timeout_seconds);

    if (client == nullptr) {
        LOG_ERROR(Frontend, "Invalid URL {}{}", url, path);
        return {};
    }

    httplib::Request request{
        .method = "GET",
        .path = path,
    };

    if (const std::string certificates = Common::SystemCertificates(); !certificates.empty()) {
        client->set_ca_cert_path(certificates);
    }
    client->set_follow_location(true);
    const auto result = client->send(request);
    if (!result) {
        LOG_ERROR(Frontend, "GET to {}{} returned null", url, path);
        return {};
    }

    const auto& response = result.value();
    if (response.status >= 400) {
        LOG_ERROR(Frontend, "GET to {}{} returned error status code: {}", url, path,
                  response.status);
        return {};
    }
    if (!response.headers.contains("content-type")) {
        LOG_ERROR(Frontend, "GET to {}{} returned no content", url, path);
        return {};
    }

    return response.body;
}

#ifdef _WIN32
constexpr std::string_view system_name = "-windows-";
#elif defined(__APPLE__)
constexpr std::string_view system_name = "-mac-";
#else
constexpr std::string_view system_name = "-linux-";
#endif

static std::vector<int> GetNumbers(std::string_view text) {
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

static int CompareNumbers(std::string_view a, std::string_view b) {
    const auto x = GetNumbers(a);
    const auto y = GetNumbers(b);
    return x < y ? -1 : (y < x ? 1 : 0);
}

int UpdateChecker::CompareVersions(const std::string& a, const std::string& b) {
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

std::optional<std::string> UpdateChecker::GetNewerRelease(const std::string& version,
                                                          bool include_prereleases) {
    constexpr auto update_check_url = "https://api.github.com";
    constexpr auto update_check_path = "/repos/LinkFarore/Fusion3DS/releases";
    const auto response = GetResponse(update_check_url, update_check_path);
    if (!response) {
        return {};
    }
    try {
        std::optional<std::string> newest;
        for (const auto& release : nlohmann::json::parse(*response)) {
            if (release.at("draft").get<bool>() ||
                (release.at("prerelease").get<bool>() && !include_prereleases)) {
                continue;
            }
            // Not every release is for every system.
            const auto& assets = release.at("assets");
            const bool has_file = std::any_of(assets.begin(), assets.end(), [](const auto& asset) {
                return asset.at("name").template get<std::string>().find(system_name) !=
                       std::string::npos;
            });
            const std::string tag = release.at("tag_name");
            if (has_file && CompareVersions(tag, newest.value_or(version)) > 0) {
                newest = tag;
            }
        }
        return newest;
    } catch (const nlohmann::json::exception& e) {
        LOG_ERROR(Frontend, "Parsing JSON response from {}{} failed during update check: {}",
                  update_check_url, update_check_path, e.what());
        return {};
    }
}
