// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

//? #version 450

precision highp float;
precision highp int;
precision highp sampler2D;

// Averages a screen of the console into a small upright picture with one pixel for each pixel of the
// console, or such a picture into the next smaller level. See fusion/gfx/screen_look.h
//
// Row 0 of the result is the top of the screen, on every graphics API.

layout(location = 0) in vec2 texcoord;
layout(location = 0) out vec4 color;

// Needs a sampler with linear filter, or more than 12 times the resolution is not averaged in full.
layout(binding = 0) uniform sampler2D screen;

#ifdef VULKAN
layout(push_constant) uniform PushConstants {
    vec2 tex_scale;
    vec2 tex_offset;
    vec2 origin;
    vec2 along;
    vec2 down;
    vec2 size;
};
#else
layout(location = 2) uniform vec2 origin;
layout(location = 3) uniform vec2 along;
layout(location = 4) uniform vec2 down;
layout(location = 5) uniform vec2 size;
#endif

void main() {
    // The part of the texture that this pixel covers, in texels.
    vec2 pixel = floor(gl_FragCoord.xy);
    vec2 texels = vec2(textureSize(screen, 0));
    vec2 a = (origin + along * (pixel.x / size.x) + down * (pixel.y / size.y)) * texels;
    vec2 b = (origin + along * ((pixel.x + 1.0) / size.x) + down * ((pixel.y + 1.0) / size.y)) *
             texels;
    vec2 from = min(a, b);
    vec2 to = max(a, b);

    // Each texel counts by how much of it is covered. When there are very many, several are read at
    // once.
    const int MOST = 13;
    vec2 group = max(vec2(1.0), ceil((to - from) / float(MOST - 1) - 0.01));
    vec2 first = floor(from / group);
    vec3 sum = vec3(0.0);
    float weight = 0.0;
    for (int y = 0; y < MOST; y++) {
        for (int x = 0; x < MOST; x++) {
            vec2 start = (first + vec2(ivec2(x, y))) * group;
            vec2 part = min(to, start + group) - max(from, start);
            if (part.x > 0.0 && part.y > 0.0) {
                vec2 at = (start + group * 0.5) / texels;
                sum += textureLod(screen, at, 0.0).rgb * (part.x * part.y);
                weight += part.x * part.y;
            }
        }
    }
    // Rounded here to one of the 255 steps, with halves up. At an even resolution many averages end
    // on a half, and graphics cards that pass colors on as 16-bit numbers would round those down.
    vec3 average = sum / max(weight, 1e-6);
    color = vec4(floor(average * 255.0 + 0.504) / 255.0, 1.0);
}
