// Copyright 2025-2026 Citra Emulator Project / Azahar Emulator Project
// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <charconv>
#include <csignal>
#include <cstdlib>
#include <httplib.h>
#include "common/logging/log.h"
#include "common/system_certificates.h"
#include "fusion/update/parts.h"
#ifdef _WIN32
#include "fusion/update/roots.h"
#endif

namespace Fusion::Update {

namespace {

constexpr std::string_view ListHost = "api.github.com";
constexpr std::string_view ListPath = "/repos/LinkFarore/Fusion3DS/releases";
constexpr std::size_t MaxList = 16 << 20;
constexpr int MaxRedirects = 5;

struct Address {
    std::string host;
    std::string path;
};

/// Only https, and nothing that could be read in two ways: no user, no port, no odd letters
std::optional<Address> ParseAddress(std::string_view url) {
    constexpr std::string_view Https = "https://";
    if (!url.starts_with(Https)) {
        return std::nullopt;
    }
    url.remove_prefix(Https.size());
    const std::size_t slash = url.find('/');
    if (slash == url.npos) {
        return std::nullopt;
    }
    const Address address{std::string{url.substr(0, slash)}, std::string{url.substr(slash)}};
    const auto fits_host = [](char letter) {
        return (letter >= 'a' && letter <= 'z') || (letter >= '0' && letter <= '9') ||
               letter == '.' || letter == '-';
    };
    const auto fits_path = [](char letter) {
        return letter > ' ' && letter <= '~' && letter != '\\' && letter != '#';
    };
    if (!std::ranges::all_of(address.host, fits_host) ||
        !std::ranges::all_of(address.path, fits_path)) {
        return std::nullopt;
    }
    return address;
}

bool IsGitHub(std::string_view host) {
    return host == "github.com" || host.ends_with(".githubusercontent.com");
}

#if !defined(_WIN32) && !defined(__ANDROID__)
/// The proxy that the environment names, as curl reads it: http://host:port
std::optional<std::pair<std::string, int>> FindProxy() {
    const char* value = std::getenv("https_proxy");
    if (!value || !*value) {
        value = std::getenv("HTTPS_PROXY");
    }
    std::string_view text = value ? value : "";
    if (text.starts_with("http://")) {
        text.remove_prefix(7);
    }
    if (text.ends_with('/')) {
        text.remove_suffix(1);
    }
    const std::size_t colon = text.rfind(':');
    int port = 0;
    if (colon == 0 || colon == text.npos || text.find_first_of("/@") != text.npos) {
        return std::nullopt;
    }
    const std::string_view digits = text.substr(colon + 1);
    const auto [end, error] = std::from_chars(digits.data(), digits.data() + digits.size(), port);
    if (error != std::errc{} || end != digits.data() + digits.size() || port < 1 || port > 65535) {
        return std::nullopt;
    }
    return std::pair{std::string{text.substr(0, colon)}, port};
}
#endif

class Https final : public Network {
public:
    bool Get(const std::string& host, const std::string& path, const Receive& receive) override {
        constexpr std::time_t Patience = 15;       // Seconds
        constexpr std::time_t ConnectPatience = 5; // For each address, and GitHub has up to four
#ifndef _WIN32
        // Else a connection that the other side has closed could end the program
        std::signal(SIGPIPE, SIG_IGN);
#endif
        httplib::SSLClient client(host);
        client.set_connection_timeout(ConnectPatience);
        client.set_read_timeout(Patience);
        client.set_write_timeout(Patience);
        client.enable_server_certificate_verification(true);
        if (const std::string certificates = Common::SystemCertificates(); !certificates.empty()) {
            client.set_ca_cert_path(certificates);
        }
#ifdef _WIN32
        client.load_ca_cert_store(Roots, sizeof(Roots) - 1); // Beside those of the system
#endif
        client.set_follow_location(false); // Fetch looks at each first
        client.set_url_encode(false);      // They are sent as they were given
#if !defined(_WIN32) && !defined(__ANDROID__)
        if (const auto proxy = FindProxy()) {
            client.set_proxy(proxy->first, proxy->second);
        }
#endif

        Reply reply;
        httplib::Request request;
        request.method = "GET";
        request.path = path;
        request.headers = {{"User-Agent", "Fusion3DS"}};
        request.response_handler = [&](const httplib::Response& response) {
            reply.status = response.status;
            reply.location = response.get_header_value("Location");
            if (response.has_header("Content-Length")) {
                reply.length = response.get_header_value_u64("Content-Length");
            }
            return receive(reply, {});
        };
        request.content_receiver = [&](const char* data, std::size_t length, u64, u64) {
            return receive(reply, {data, length});
        };
        try {
            const auto result = client.send(request);
            if (!result && result.error() != httplib::Error::Canceled) {
                LOG_ERROR(Frontend, "Asking {} failed: {}", host,
                          httplib::to_string(result.error()));
            }
            return static_cast<bool>(result);
        } catch (const std::exception& error) { // In the window's thread it would end the program
            LOG_ERROR(Frontend, "Asking {} failed: {}", host, error.what());
            return false;
        }
    }
};

} // Anonymous namespace

std::unique_ptr<Network> MakeNetwork() {
    return std::make_unique<Https>();
}

Problem Fetch(Network& network, const std::string& url, const Network::Receive& receive) {
    std::string next = url;
    std::string first_host;
    for (int i = 0; i <= MaxRedirects; ++i) {
        const auto address = ParseAddress(next);
        if (!address || (i > 0 && !IsGitHub(address->host) && address->host != first_host)) {
            LOG_ERROR(Frontend, "Does not go to {}", next.substr(0, next.find('?')));
            return Problem::BadAnswer;
        }
        if (i == 0) {
            first_host = address->host;
        }
        int status = 0;
        std::string location;
        bool is_stopped = false;
        const bool is_whole = network.Get(
            address->host, address->path, [&](const Network::Reply& reply, std::string_view piece) {
                if (status == 0) {
                    status = reply.status;
                    location = reply.location;
                }
                if (status != 200) {
                    return false; // What it says about that does not matter
                }
                is_stopped = !receive(reply, piece);
                return !is_stopped;
            });
        switch (status) {
        case 200:
            return is_stopped ? Problem::Stopped : is_whole ? Problem::None : Problem::NoAnswer;
        case 301:
        case 302:
        case 303:
        case 307:
        case 308:
            next = location;
            continue;
        default:
            LOG_ERROR(Frontend, "{} answered with status {}", address->host, status);
            if (address->host == ListHost && (status == 403 || status == 429)) {
                return Problem::TooOften;
            }
            // Nothing at all, or a server that does not want to or has a fault
            return status == 0 || status == 403 || status == 429 || status >= 500
                       ? Problem::NoAnswer
                       : Problem::BadAnswer;
        }
    }
    return Problem::BadAnswer;
}

Answer Check(Network& network, const std::string& version, bool include_prereleases,
             System system) {
    std::string list;
    const std::string url = "https://" + std::string{ListHost} + std::string{ListPath};
    const Problem problem =
        Fetch(network, url, [&list](const Network::Reply&, std::string_view piece) {
            list += piece;
            return list.size() <= MaxList;
        });
    if (problem != Problem::None) {
        return {problem == Problem::Stopped ? Problem::BadAnswer : problem, {}};
    }
    return ReadList(list, version, include_prereleases, system);
}

Answer Check(const std::string& version, bool include_prereleases) {
    return Check(*MakeNetwork(), version, include_prereleases, ThisSystem());
}

Problem Download(const Release& release, const Place& place, const Progress& progress) {
    return Download(*MakeNetwork(), release, place, progress);
}

} // namespace Fusion::Update
