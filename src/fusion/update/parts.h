// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include "common/common_types.h"
#include "fusion/update/update.h"

/// The steps of an update one by one. Only for the files of this folder and the tests.
namespace Fusion::Update {

/// What went wrong when a file or folder could not be written, from an error of the C library
Problem ProblemOf(int error);

/// Not if the system cannot tell. What may be there must not be forgotten.
bool IsGone(const std::filesystem::path& path);

/// A path that is written with "/", in a folder
std::filesystem::path Inside(const std::filesystem::path& folder, std::string_view name);

/// The checksum of a file in small hex digits, or nothing if it cannot be read
std::string Sha256(const std::filesystem::path& path);

/// The system that this program was made for
System ThisSystem();

/// What FindNewest finds, or that the list is none
Answer ReadList(std::string_view list, const std::string& version, bool include_prereleases,
                System system);

/// Asks servers. The tests have their own.
class Network {
public:
    struct Reply {
        int status{};              ///< Such as 200
        std::string location;      ///< Where a redirect leads
        std::optional<u64> length; ///< If it says so
    };
    /// Gets the body piece by piece, the first one is empty. Returns false to stop.
    using Receive = std::function<bool(const Reply& reply, std::string_view piece)>;

    virtual ~Network() = default;
    /// Asks with https, without following redirects. Returns false if it broke off or was stopped.
    virtual bool Get(const std::string& host, const std::string& path, const Receive& receive) = 0;
};

/// The real servers. Waits up to 15 seconds for each sign of life.
std::unique_ptr<Network> MakeNetwork();

/// Gets a file. Redirects may only lead to GitHub's servers. The result is Stopped if `receive`
/// stopped it.
Problem Fetch(Network& network, const std::string& url, const Network::Receive& receive);

Answer Check(Network& network, const std::string& version, bool include_prereleases, System system);

/// Moves a file or folder. The tests have their own, which fails or ends the program at some step.
using MoveFunction =
    std::function<bool(const std::filesystem::path& from, const std::filesystem::path& to)>;
/// Tries it ten times in two seconds, because virus scanners hold files for a moment
bool Move(const std::filesystem::path& from, const std::filesystem::path& to);

#ifndef _WIN32
/// Runs a helper program of the system, without a shell, and waits for it. Returns whether it was
/// content.
bool Run(const std::vector<std::filesystem::path>& command);
#endif

/// Where everything is until it is in its place. On the same drive, so that it only has to be
/// moved.
std::filesystem::path WorkFolder(const Place& place);

Problem Download(Network& network, const Release& release, const Place& place,
                 const Progress& progress);
Problem Install(const Release& release, const Place& place, const MoveFunction& move);
bool Undo(const Place& place, const MoveFunction& move);
void CleanUp(const Place& place, const MoveFunction& move);

} // namespace Fusion::Update
