// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <string>
#include <catch2/catch_test_macros.hpp>
#include "tests/fusion/picture_bench.h"

#ifdef ENABLE_OPENGL

#include <glad/glad.h>

TEST_CASE("OpenGL ES is asked for nothing that it does not know", "[.opengl]") {
    std::string problem;
    const auto bench = Fusion::Bench::Bench::Create(Fusion::Bench::Api::OpenGLES, problem);
    if (!bench) {
        SKIP(problem);
    }
    CHECK(glGetError() == GL_NO_ERROR);
    bench->Refresh();
    CHECK(glGetError() == GL_NO_ERROR);
}

#endif
