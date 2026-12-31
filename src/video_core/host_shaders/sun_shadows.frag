// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

//? #version 450

precision highp float;
precision highp sampler2D;

// Darkens what other things keep the sun from. See fusion/gfx/sun.h

layout(location = 0) in vec2 texcoord;
layout(location = 0) out vec4 color;

layout(binding = 0) uniform sampler2D depth_tex;
layout(binding = 1) uniform sampler2D shadow_tex;

#ifdef VULKAN
layout(push_constant) uniform PushConstants {
    vec2 tex_scale;
    vec2 tex_offset;
    vec4 depth;
    vec4 lens;
    vec4 fog;
    vec4 rows[3];
    vec4 reach;
};
#else
layout(location = 0) uniform vec2 tex_scale;
layout(location = 1) uniform vec2 tex_offset;
layout(location = 2) uniform vec4 depth;
layout(location = 3) uniform vec4 lens;
layout(location = 4) uniform vec4 fog;
layout(location = 5) uniform vec4 rows[3];
layout(location = 8) uniform vec4 reach;
#endif

// How far away the pixel is, or 0 where nothing was drawn.
float Distance(vec2 uv) {
    float value = textureLod(depth_tex, uv, 0.0).r;
    if (value <= 0.0 || value >= 0.999999) {
        return 0.0;
    }
    float distance = depth.z != 0.0 ? (value - depth.y) / depth.x : depth.y / (value - depth.x);
    return max(distance, 0.0);
}

vec3 Place(vec2 uv, float distance) {
    vec2 ndc = (uv - tex_offset) / tex_scale * 2.0 - 1.0;
    return vec3((ndc - lens.zw) * lens.xy, 1.0) * distance;
}

// The step to the next pixel on the same surface: of both sides the one that is less far.
vec3 Step(vec2 uv, vec3 place, vec2 pixel) {
    float after = Distance(uv + pixel);
    float before = Distance(uv - pixel);
    bool use_after = before == 0.0 || (after != 0.0 && abs(after - place.z) < abs(before - place.z));
    return use_after ? Place(uv + pixel, after) - place : place - Place(uv - pixel, before);
}

// The share of the pixels around a place that do not see the sun. The ones at the border count in
// part, so that the edge of a shadow is smooth. What is high above, between `high` and `limit`, throws
// less of a shadow, or whole rooms would be dark below their ceilings. What is less than `near` above
// throws less too. The map for round things is at the right.
float Hidden(vec3 there, bool of_round, float near, float high, float limit) {
    int size = textureSize(shadow_tex, 0).y;
#ifdef LIGHTER // For graphics chips that are not fast: 4 looks at the map in place of 9
    const int REACH = 1;
#else
    const int REACH = 2;
#endif
    vec2 at = (there.xy * 0.5 + 0.5) * float(size) - 0.5;
    vec2 corner = floor(at);
    vec2 part = at - corner;
    if (of_round) {
        corner.x += float(size);
    }
    float hidden = 0.0;
    for (int y = -REACH; y <= REACH; y += 2) {
        vec2 height = vec2(y == -REACH ? 1.0 - part.y : 1.0, y == REACH ? part.y : 1.0);
        for (int x = -REACH; x <= REACH; x += 2) {
            vec2 width = vec2(x == -REACH ? 1.0 - part.x : 1.0, x == REACH ? part.x : 1.0);
            vec2 middle = (corner + vec2(x, y) + 1.0) / vec2(textureSize(shadow_tex, 0));
            vec4 above = there.z - textureGather(shadow_tex, middle);
            vec4 dark = smoothstep(0.0, near, above) * (1.0 - smoothstep(high, limit, above));
            hidden += dot(dark, width.xyyx * height.yyxx);
        }
    }
    return hidden / float((2 * REACH + 1) * (2 * REACH + 1));
}

// How much a place faces the sun, `facing`, evened out over the bends between flat pieces. On a plane, one
// part by the distance grows evenly over the picture. So this looks how far the places around leave the
// plane of this one, and tilts it by that. What rises from it, as a leg does from the ground, is another
// thing and does not count. It is never more than `facing`, so that no shadow gets darker.
float FacingEvenly(vec3 place, vec3 normal, vec3 sun, float facing) {
    const int COUNT = 8;
    const float REACH = 0.08;
    float across = dot(normal, place);
    if (abs(across) < 0.01 * place.z) {
        return facing; // Seen from the edge, as a line that is one pixel wide seems to be
    }
    vec2 slope = normal.xy / across;
    float xx = 0.15 * REACH * REACH;
    float xy = 0.0;
    float yy = xx;
    vec2 sum = vec2(0.0);
    float bends = 0.0;
    float count = 0.0;
    for (int i = 0; i < COUNT; ++i) {
        float angle = 6.2832 / float(COUNT) * float(i);
        vec2 way = vec2(cos(angle), sin(angle)) * (i % 2 == 0 ? REACH : 0.6 * REACH);
        vec2 uv = texcoord + 0.5 * way / lens.xy * tex_scale;
        float distance = Distance(uv);
        if (distance == 0.0) {
            continue;
        }
        vec3 to = Place(uv, distance) - place;
        float height = dot(normal, to) / length(to);
        float same = height > 0.0 ? 1.0 - smoothstep(0.15, 0.35, height)
                                  : 1.0 - smoothstep(0.4, 0.7, -height);
        same *= 1.0 - smoothstep(1.5 * REACH, 4.0 * REACH, abs(to.z) / place.z);
        xx += same * way.x * way.x;
        xy += same * way.x * way.y;
        yy += same * way.y * way.y;
        sum += same * way * (1.0 / distance - 1.0 / place.z - dot(slope, way));
        bends += same * abs(height);
        count += same;
    }
    slope += vec2(yy * sum.x - xy * sum.y, xx * sum.y - xy * sum.x) / (xx * yy - xy * xy);
    vec3 away = normalize(vec3(slope, (1.0 - dot(slope, place.xy)) / place.z));
    // What is flat keeps its own, and so does what has too little of its surface around it.
    float share = smoothstep(0.03, 0.1, bends / max(count, 1e-6)) *
                  smoothstep(0.3, 0.55, count / float(COUNT));
    return mix(facing, min(facing, -dot(away, sun)), share);
}

void main() {
    color = vec4(1.0);
    float distance = Distance(texcoord);
    if (distance == 0.0) {
        return;
    }
    vec2 pixel = 1.0 / vec2(textureSize(depth_tex, 0));
    vec3 place = Place(texcoord, distance);
    vec3 normal = cross(Step(texcoord, place, vec2(pixel.x, 0.0)),
                        Step(texcoord, place, vec2(0.0, pixel.y)));
    float len = length(normal);
    if (!(len > 0.0)) {
        return;
    }
    normal /= len;
    if (dot(normal, place) > 0.0) {
        normal = -normal;
    }

    // The game itself has made darker what is turned away from the light, or means it to be bright.
    vec3 sun = -normalize(rows[2].xyz);
    float facing = dot(normal, sun);
    if (facing <= 0.05) {
        return;
    }

    // A little above the surface, or it would throw shadows on itself.
    int size = textureSize(shadow_tex, 0).y;
    float texel = 2.0 / (float(size) * length(rows[0].xyz));
    vec4 from = vec4(place + normal * texel * 2.5, 1.0);
    vec3 there = vec3(dot(rows[0], from), dot(rows[1], from), dot(rows[2], from));
    vec2 border = 1.0 - smoothstep(0.85, 1.0, abs(there.xy));
    float inside = border.x * border.y;
    if (inside == 0.0 || there.z >= 1.0) {
        return;
    }
    float depth_scale = length(rows[2].xyz);
    there.z -= texel * depth_scale;

    // A low sun hardly faces the ground, but people still need a shadow there. The row in the middle
    // points as much upwards as it can.
    float least = 1.0;
    if (reach.z != 0.0) {
        vec3 up = normalize(rows[1].xyz) * sqrt(1.0 - reach.z * reach.z) + sun * reach.z;
        least = mix(1.0, reach.z / 0.82, smoothstep(0.7, 0.9, dot(normal, up)));
    }
    float limit = reach.x * depth_scale;
    float hidden = Hidden(there, false, 1e-9, 0.5 * limit, limit);
    float round_hidden = 0.0;
    if (facing > 0.3 * least) {
        float near = 0.02 * distance * depth_scale;
        float round_limit = reach.y * depth_scale;
        float high = round_limit - 0.5 * limit;
        round_hidden = Hidden(there, true, near, high, round_limit);
    }
    if (max(hidden, round_hidden) == 0.0) {
        return;
    }

    // Heads and the like are made of flat pieces, and each would get a shade of its own from the hair
    // above it. So shadows of round things come in slowly as a surface turns to the sun, and with some
    // distance. How much it turns has to be even, or the borders of the pieces would show.
    float even = FacingEvenly(place, normal, sun, facing);
    hidden = max(smoothstep(0.05, 0.3, even) * hidden,
                 smoothstep(0.3 * least, 0.9 * least, even) * round_hidden);

    float seen = mix(1.0, fog.z, clamp((distance - fog.x) / (fog.y - fog.x), 0.0, 1.0));
    color.rgb = vec3(1.0 - depth.w * hidden * inside * seen);
}
