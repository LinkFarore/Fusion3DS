// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <catch2/catch_test_macros.hpp>
#include "fusion/update/update.h"

using namespace Fusion::Update;

TEST_CASE("The rule for newer versions", "[update]") {
    CHECK(CompareVersions("0.3.0", "0.2.0") > 0);
    CHECK(CompareVersions("0.2.0", "0.3.0") < 0);
    CHECK(CompareVersions("0.10.0", "0.9.9") > 0);
    CHECK(CompareVersions("1.0", "1.0.0") == 0);
    CHECK(CompareVersions("v0.3.1", "0.3.0") > 0);
    // A finished version is newer than its betas
    CHECK(CompareVersions("0.1.0", "0.1.0-beta3") > 0);
    CHECK(CompareVersions("0.1.0-beta10", "0.1.0-beta2") > 0);
    CHECK(CompareVersions("0.1.0-beta1", "0.1.0-alpha2") > 0);
    CHECK(CompareVersions("0.1.0-rc1", "0.1.0-beta2") > 0);
    CHECK(CompareVersions("0.2.0-beta1", "0.1.0") > 0);
    // Nothing that could be a version
    CHECK(CompareVersions("latest", "0.1.0") < 0);
    CHECK(CompareVersions("", "") == 0);
}
