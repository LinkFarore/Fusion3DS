// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

//? #version 450

precision highp float;
precision highp int;
precision highp sampler2D;

// Draws a screen of the console with a look, such as an LCD grid. See fusion/gfx/screen_look.h.
// screen_look_reference.cpp does the same in C++ and has to be changed together with this.
//
// All positions are upright on the console's screen and come from the texture coordinates, so that a
// pattern sits on the console's pixels in every layout, turned, or upside down in a video.

layout(location = 0) in vec2 frag_tex_coord;
layout(location = 0) out vec4 color;

// The full picture, with the player's own choice of filter.
layout(binding = 0) uniform sampler2D screen;
// The one of screen_shrink.frag, with a linear filter also between its levels.
layout(binding = 1) uniform sampler2D shrunk;

#ifdef VULKAN
layout(std140, binding = 2) uniform LookBlock {
#else
layout(std140, binding = 3) uniform LookBlock {
#endif
    ivec4 kind;     // Pattern, whether the colors change
    vec4 place;     // Start in the texture (v, u) and cells for each step in it
    vec4 cells;     // Width and height in cells, monitor pixels for one cell
    vec4 shown;     // How much of the pattern is left along and down, colstr
    vec4 pixel;     // strength, gap, keep, detail
    vec4 tube;      // scan, mask, curve, glow
    vec4 tint;      // sat, bright, contrast, warm
    vec4 mixing[3]; // Columns of the color matrix
    vec4 gammas[11];
};

const int SHARP = 1;
const int LCD = 2;
const int PANEL = 3;
const int CRT = 4;

vec3 FromSrgb(vec3 c) {
    return mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), step(0.04045, c));
}

vec3 ToSrgb(vec3 c) {
    c = clamp(c, 0.0, 1.0);
    return mix(c * 12.92, 1.055 * pow(c, vec3(1.0 / 2.4)) - 0.055, step(0.0031308, c));
}

// The light that a color of the picture gives: that of a monitor, or of the console's screen.
vec3 Light(vec3 c) {
    vec3 monitor = FromSrgb(c);
    if (kind.y == 0) {
        return monitor;
    }
    vec3 at = clamp(c, 0.0, 1.0) * 10.0;
    ivec3 i = min(ivec3(at), ivec3(9));
    vec3 part = at - vec3(i);
    vec3 gamma = vec3(mix(gammas[i.r].r, gammas[i.r + 1].r, part.r),
                      mix(gammas[i.g].g, gammas[i.g + 1].g, part.g),
                      mix(gammas[i.b].b, gammas[i.b + 1].b, part.b));
    vec3 light = pow(max(c, vec3(1e-5)), gamma);
    light = mixing[0].rgb * light.r + mixing[1].rgb * light.g + mixing[2].rgb * light.b;
    return mix(monitor, clamp(light, 0.0, 1.0), shown.z);
}

vec3 Cell(ivec2 cell) {
    return texelFetch(shrunk, clamp(cell, ivec2(0), ivec2(cells.xy) - 1), 0).rgb;
}

vec3 Full() {
    return textureLod(screen, frag_tex_coord, 0.0).rgb;
}

// The console's pixels with clean edges. Where a monitor pixel lies on an edge it gets a part of both.
vec3 Sharp(vec2 p) {
    vec2 q = p - 0.5;
    vec2 part = clamp((fract(q) - 0.5) * max(cells.zw, vec2(1.0)) + 0.5, 0.0, 1.0);
    ivec2 i = ivec2(floor(q));
    return mix(mix(Cell(i), Cell(i + ivec2(1, 0)), part.x),
               mix(Cell(i + ivec2(0, 1)), Cell(i + ivec2(1, 1)), part.x), part.y);
}

// How much of a stretch of `width` around x is lit, in stripes that repeat at every whole number, are
// `lit` wide and begin at `start`. This is exact, so nothing shimmers at odd sizes.
vec3 LitBefore(vec3 x, float start, float lit) {
    return floor(x) * lit + clamp(fract(x) - start, 0.0, lit);
}

vec3 Lit(vec3 x, float width, float start, float lit) {
    return (LitBefore(x + width * 0.5, start, lit) - LitBefore(x - width * 0.5, start, lit)) / width;
}

// Darkens what is not lit. `keep` tells how much of the lost light goes into the lit parts and, once
// those are at full light, into the rest, so that the average stays as it was. `share` is how much is
// lit on average.
vec3 Mesh(vec3 light, vec3 lit, float share) {
    vec3 on = min(vec3(1.0), light / share);
    vec3 off = max(vec3(0.0), (light - share) / (1.0 - share));
    return mix(light * lit, mix(off, on, lit), pixel.z);
}

vec3 Lcd(vec2 p, vec3 light) {
    float lit = 1.0 - pixel.y;
    vec2 wide = 1.0 / cells.zw;
    vec2 cover = vec2(Lit(vec3(p.x), wide.x, pixel.y * 0.5, lit).x,
                      Lit(vec3(p.y), wide.y, pixel.y * 0.5, lit).x);
    // A pattern that fades out becomes its own average, so the picture stays as bright.
    cover = mix(vec2(lit), cover, shown.xy);
    return mix(light, Mesh(light, vec3(cover.x * cover.y), lit * lit), pixel.x);
}

// Red, green and blue from top to bottom in each pixel, in two columns, as close-up photos of the
// console's upper screen show it.
vec3 Panel(vec2 p, vec3 light) {
    const float THIRD = 1.0 / 3.0;
    float lit_x = 1.0 - pixel.y * 1.4;
    float lit_y = (1.0 - pixel.y * 0.6) * THIRD;
    vec2 wide = 1.0 / cells.zw;
    float column = Lit(vec3(p.x * 2.0), wide.x * 2.0, (1.0 - lit_x) * 0.5, lit_x).x;
    vec3 lines = Lit(vec3(p.y, p.y - THIRD, p.y - 2.0 * THIRD), wide.y, (THIRD - lit_y) * 0.5, lit_y);
    column = mix(lit_x, column, shown.x);
    lines = mix(vec3(lit_y), lines, shown.y);
    return mix(light, Mesh(light, column * lines, lit_x * lit_y), pixel.x);
}

vec3 Crt(vec2 p, float monitor_x) {
    float edge = 1.0;
    if (tube.z > 0.0) {
        vec2 u = p / cells.xy * 2.0 - 1.0;
        u *= 1.0 + tube.z * 0.12 * (u.yx * u.yx);
        p = (u * 0.5 + 0.5) * cells.xy;
        vec2 inside = (1.0 - abs(u)) * cells.xy * 0.5 * cells.zw;
        edge = clamp(min(inside.x, inside.y) * 0.5, 0.0, 1.0);
    }
    if (edge == 0.0) {
        return vec3(0.0);
    }

    // The beam of each line is a bell curve, wider where it is bright. Where the lines fade out, the
    // picture changes evenly from one to the next instead.
    float wide = 1.0 / cells.w;
    float side = 0.6 / cells.x;
    float line = floor(p.y);
    vec3 light = vec3(0.0);
    vec3 even = vec3(0.0);
    for (int k = -1; k <= 1; k++) {
        float middle = line + float(k) + 0.5;
        float away = p.y - middle;
        vec2 at = vec2(p.x, middle) / cells.xy;
        vec3 beam = Light(0.5 * textureLod(shrunk, at, 0.0).rgb +
                          0.25 * textureLod(shrunk, at + vec2(side, 0.0), 0.0).rgb +
                          0.25 * textureLod(shrunk, at - vec2(side, 0.0), 0.0).rgb);
        vec3 size = mix(vec3(0.6), mix(vec3(0.10), vec3(0.27), sqrt(beam)), tube.x);
        size = sqrt(size * size + wide * wide / 12.0);
        light += beam * exp(-away * away / (2.0 * size * size)) / (size * 2.5066);
        even += beam * max(0.0, 1.0 - abs(away));
    }
    light = mix(even, light, shown.y);

    // Stripes of red, green and blue, each as wide as a monitor pixel.
    int stripe = int(monitor_x) % 3;
    vec3 lit = vec3(stripe == 0 ? 1.0 : 0.0, stripe == 1 ? 1.0 : 0.0, stripe == 2 ? 1.0 : 0.0);
    light = mix(light,
                mix(max(vec3(0.0), (light - 0.333) / 0.667), min(vec3(1.0), light * 3.0), lit),
                tube.y * shown.x);

    light += tube.w * 0.35 *
             (Light(textureLod(shrunk, p / cells.xy, 2.5).rgb) * 0.6 +
              Light(textureLod(shrunk, p / cells.xy, 4.0).rgb) * 0.4);
    return light * edge;
}

void main() {
    vec2 p = (frag_tex_coord.yx - place.xy) * place.zw;
    // The pixel of the monitor, counted from the corner of the screen. Side by side a screen can begin
    // in the middle of one, which the quarter is for.
    vec2 monitor = floor(p * cells.zw + 0.25);

    vec3 light;
    if (kind.x == SHARP) {
        light = Light(Sharp(p));
    } else if (kind.x == LCD) {
        light = Lcd(p, Light(mix(Sharp(p), Full(), pixel.w)));
    } else if (kind.x == PANEL) {
        light = Panel(p, Light(mix(Sharp(p), Full(), pixel.w)));
    } else if (kind.x == CRT) {
        light = Crt(p, monitor.x);
    } else {
        light = Light(Full());
    }

    float gray = dot(light, vec3(0.2126, 0.7152, 0.0722));
    light = mix(vec3(gray), light, tint.x);
    light *= tint.y * vec3(1.0 + 0.18 * tint.w, 1.0, 1.0 - 0.30 * tint.w);
    vec3 result = (ToSrgb(light) - 0.5) * tint.z + 0.5;

    // Smooth steps in dark places: a little noise before the colors are rounded.
    float noise = fract(52.9829189 * fract(dot(monitor + 0.5, vec2(0.06711056, 0.00583715))));
    color = vec4(clamp(result + (noise - 0.5) / 255.0, 0.0, 1.0), 1.0);
}
