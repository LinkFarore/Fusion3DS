// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include "core/perf_stats.h"
#include "video_core/renderer_opengl/gl_present_timer.h"

namespace OpenGL {

PresentTimer::PresentTimer(bool is_gles) {
#ifndef HAVE_LIBRETRO
    GLint bits = 0;
    if (!is_gles) {
        glGetQueryiv(GL_TIMESTAMP, GL_QUERY_COUNTER_BITS, &bits);
    }
    has_clock = bits != 0;
    if (has_clock) {
        glGenQueries(static_cast<GLsizei>(queries.size()), queries.data());
    }
#endif
}

PresentTimer::~PresentTimer() {
    if (has_clock) {
        glDeleteQueries(static_cast<GLsizei>(queries.size()), queries.data());
    }
}

void PresentTimer::Begin() {
    is_measuring = false;
    if (!has_clock) {
        return;
    }
    const GLuint first = queries[place * 2];
    const GLuint second = queries[place * 2 + 1];
    if (is_used[place]) {
        GLint is_done = GL_FALSE;
        glGetQueryObjectiv(second, GL_QUERY_RESULT_AVAILABLE, &is_done);
        if (is_done == GL_FALSE) {
            return;
        }
        std::array<GLuint64, 2> times{};
        glGetQueryObjectui64v(first, GL_QUERY_RESULT, &times[0]);
        glGetQueryObjectui64v(second, GL_QUERY_RESULT, &times[1]);
        if (times[1] >= times[0]) {
            Core::PerfStats::AddPresentTime(times[1] - times[0]);
        }
        is_used[place] = false;
    }
    is_measuring = true;
    glQueryCounter(first, GL_TIMESTAMP);
}

void PresentTimer::End() {
    if (!is_measuring) {
        return;
    }
    glQueryCounter(queries[place * 2 + 1], GL_TIMESTAMP);
    is_used[place] = true;
    place = (place + 1) % Places;
}

} // namespace OpenGL
