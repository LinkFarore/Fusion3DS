// Copyright 2025-2026 Citra Emulator Project / Azahar Emulator Project
// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <utility>
#include <vector>
#include "fusion/update/update.h"

namespace Fusion::Update {

namespace {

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

std::optional<Release> FindNewest(std::string_view, const std::string&, bool, System) {
    return {};
}

Answer Check(const std::string&, bool) {
    return {Problem::NoAnswer, {}};
}

std::variant<Place, Problem> FindPlace() {
    return Problem::NotOurs;
}

Problem Download(const Release&, const Place&, const Progress&) {
    return Problem::NoAnswer;
}

Problem Install(const Release&, const Place&) {
    return Problem::CannotReplace;
}

bool Start(const Place&) {
    return false;
}

void CleanUp(const Place&) {}

} // namespace Fusion::Update
