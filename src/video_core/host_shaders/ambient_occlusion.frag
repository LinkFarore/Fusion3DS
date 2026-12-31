// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

//? #version 450

precision highp float;
precision highp sampler2D;

// Darkens the places that other things nearby keep the light from, and brightens edges. See fusion/gfx/occlusion.h

layout(location = 0) in vec2 texcoord;
layout(location = 0) out vec4 color;

layout(binding = 0) uniform sampler2D depth_tex;
layout(binding = 1) uniform sampler2D color_tex;

#ifdef VULKAN
layout(push_constant) uniform PushConstants {
    vec2 tex_scale;
    vec2 tex_offset;
    vec4 depth;
    vec4 lens;
    vec4 fog;
    vec4 exact;
};
#else
layout(location = 0) uniform vec2 tex_scale;
layout(location = 1) uniform vec2 tex_offset;
layout(location = 2) uniform vec4 depth;
layout(location = 3) uniform vec4 lens;
layout(location = 4) uniform vec4 fog;
layout(location = 5) uniform vec4 exact;
#endif

// With LIGHTER, for graphics chips that are not fast, half as many places are looked at.
#ifdef LIGHTER
const float ALL_SAMPLES = 15360.0;
const float LEAST_SAMPLES = 12.0;
const float MOST_SAMPLES = 32.0;
const int PAIRS = 6;
#else
const float ALL_SAMPLES = 30720.0;
const float LEAST_SAMPLES = 24.0;
const float MOST_SAMPLES = 64.0;
const int PAIRS = 12;
#endif

// Which way is up in the picture, that stands on its side.
const float UP = 1.0;

// How far away the pixel is, or 0 where nothing was drawn.
float Distance(vec2 uv) {
    float value = textureLod(depth_tex, uv, 0.0).r;
    if (value <= 0.0 || value >= 0.999999) {
        return 0.0;
    }
    float distance = depth.z != 0.0 ? (value - depth.y) / depth.x : depth.y / (value - depth.x);
    return max(distance, 0.0);
}

// How much farther away something has to be to have another value in the depth buffer.
float DepthStep(float distance) {
    return exact.x * (depth.z != 0.0 ? 1.0 / abs(depth.x) : distance * distance / abs(depth.y));
}

vec3 Place(vec2 uv, float distance) {
    vec2 ndc = (uv - tex_offset) / tex_scale * 2.0 - 1.0;
    return vec3(ndc * lens.xy, 1.0) * distance;
}

// The step to the next pixel on the same surface: of both sides the one that is less far.
vec3 Step(vec2 uv, vec3 place, vec2 pixel) {
    float after = Distance(uv + pixel);
    float before = Distance(uv - pixel);
    bool use_after = before == 0.0 || (after != 0.0 && abs(after - place.z) < abs(before - place.z));
    return use_after ? Place(uv + pixel, after) - place : place - Place(uv - pixel, before);
}

// How much the surface would bend between the pixel and the next two on one side.
float Bend(float distance, float next, float second) {
    if (next == 0.0 || second == 0.0) {
        return next == 0.0 ? 2.0e30 : 1.0e30;
    }
    return abs(2.0 / next - 1.0 / second - 1.0 / distance);
}

// As above, but at a crease this finds the side the pixel belongs to, which rim light needs.
vec3 StraightStep(vec2 uv, vec3 place, vec2 pixel) {
    float after = Distance(uv + pixel);
    float before = Distance(uv - pixel);
    bool use_after = Bend(place.z, after, Distance(uv + 2.0 * pixel)) <
                     Bend(place.z, before, Distance(uv - 2.0 * pixel));
    return use_after ? Place(uv + pixel, after) - place : place - Place(uv - pixel, before);
}

// How far something in the picture lies behind the surface of the pixel, from 0 to 1.
float Behind(vec2 uv, vec3 place, vec3 normal, float reach) {
    if (any(lessThan(uv, tex_offset)) || any(greaterThan(uv, tex_offset + tex_scale))) {
        return 0.0;
    }
    float other = Distance(uv);
    if (other == 0.0) {
        return 1.0;
    }
    // Where the surface itself goes on to, so that a floor is not taken for an edge. In a straight
    // line, as the sides of round things would go on without an end.
    float slope = 1.0 - dot(normal, Place(uv, 1.0)) * place.z / dot(normal, place);
    float own = place.z * (1.0 + max(slope, 0.0));
    return smoothstep(1.0, 3.0, (other - own) / reach);
}

// How much of what is around the pixel lies far behind it. The light comes from above.
float Rim(vec3 place, vec2 pixel, float reach) {
    vec3 normal = cross(StraightStep(texcoord, place, vec2(pixel.x, 0.0)),
                        StraightStep(texcoord, place, vec2(0.0, pixel.y)));
    float len = length(normal);
    if (!(len > 0.0)) {
        return 0.0;
    }
    normal /= len;
    // Ground that is seen from its side ends in a horizon, not in an edge.
    float facing = smoothstep(0.04, 0.12, abs(dot(normal, normalize(place))));
    if (facing == 0.0) {
        return 0.0;
    }
    const float WIDTH = 0.012;
    vec2 size = WIDTH * vec2(1.0, lens.w / lens.z) * tex_scale;
    float sum = 0.0;
    float total = 0.0;
    for (int i = 0; i < PAIRS; ++i) {
        // Each pair has a distance of its own, or the light would have steps.
        float angle = (float(i) + 0.5) * 3.14159265 / float(PAIRS);
        float radius = (float((i * 5) % PAIRS) + 1.0) / float(PAIRS);
        vec2 way = vec2(cos(angle), sin(angle));
        float up = 0.3 + 0.7 * max(UP * way.x, 0.0);
        float down = 0.3 + 0.7 * max(-UP * way.x, 0.0);
        float one = Behind(texcoord + way * radius * size, place, normal, reach);
        float two = Behind(texcoord - way * radius * size, place, normal, reach);
        // Thin things, like leaves and ropes, have edges at both sides and would be all light.
        sum += up * one * (1.0 - 0.8 * two) + down * two * (1.0 - 0.8 * one);
        total += up + down;
    }
    return facing * sum / total;
}

void main() {
    vec3 before = texelFetch(color_tex, ivec2(gl_FragCoord.xy), 0).rgb;
    color = vec4(before, 1.0);
    float distance = Distance(texcoord);
    if (distance == 0.0) {
        return;
    }
    float size = tex_scale.x * float(textureSize(depth_tex, 0).x);
    float reach = lens.z * 2.0 * lens.x * distance;
    // Very far away, two values of the depth are farther apart than two pixels. The way to the next
    // pixel says nothing about the surface there, so it goes to one that is some pixels away.
    float depth_step = DepthStep(distance);
    float footprint = 2.0 * lens.x * distance / size;
    float apart = clamp(floor(2.0 * depth_step / footprint), 1.0, max(0.01 * size, 1.0));
    vec2 pixel = apart / vec2(textureSize(depth_tex, 0));
    vec3 place = Place(texcoord, distance);
    vec3 along_x = Step(texcoord, place, vec2(pixel.x, 0.0));
    vec3 along_y = Step(texcoord, place, vec2(0.0, pixel.y));
    vec3 normal = cross(along_x, along_y);
    float len = length(normal);
    if (!(len > 0.0)) {
        return;
    }
    normal /= len;
    if (dot(normal, place) > 0.0) {
        normal = -normal;
    }

    // Each pixel looks in other directions. Where pixels are large that would show as dots, so
    // more of them are looked at there.
    int samples = depth.w == 0.0 ? 0 : int(clamp(ALL_SAMPLES / size, LEAST_SAMPLES, MOST_SAMPLES));
    vec2 low = tex_offset;
    vec2 high = tex_offset + tex_scale;
    float turn = fract(52.9829189 * fract(dot(floor(gl_FragCoord.xy), vec2(0.06711056, 0.00583715))));
    float sum = 0.0;
    for (int i = 0; i < samples; ++i) {
        float angle = (float(i) + turn) * 2.39996323;
        float radius = sqrt((float(i) + 0.5 + 0.5 * turn) / float(samples));
        vec2 uv = texcoord + vec2(cos(angle), sin(angle)) * radius * lens.zw * tex_scale;
        if (any(lessThan(uv, low)) || any(greaterThan(uv, high))) {
            continue;
        }
        float other = Distance(uv);
        if (other == 0.0) {
            continue;
        }
        vec3 way = Place(uv, other) - place;
        float square = dot(way, way);
        float near = max(1.0 - square / (reach * reach), 0.0);
        // Round things and skies are made of flat pieces. The slight bends between those are no
        // corners, and would show as dark lines.
        float height = dot(way, normal) * inversesqrt(square + 1e-12);
        sum += near * max(height - 0.15, 0.0) * smoothstep(0.35, 0.55, height);
    }
    float light = clamp(1.0 - depth.w * sum / float(max(samples, 1)), 0.25, 1.0);
    float seen = mix(1.0, fog.z, clamp((distance - fog.x) / (fog.y - fog.x), 0.0, 1.0));

    // Nothing darkens what is white from light.
    seen *= 1.0 - smoothstep(0.9, 1.0, min(min(before.r, before.g), before.b));
    // Nor what is so far away that the depth does not tell what is in front there, like the sky.
    float known = 1.0 - smoothstep(0.015, 0.03, depth_step / reach);
    // The sky between leaves has none of itself that far to the sides, only leaves.
    if (apart > 1.0 && max(abs(along_x.z), abs(along_y.z)) > reach) {
        known = 0.0;
    }
    color.rgb *= mix(1.0, light, seen * known);
    if (fog.w != 0.0) {
        // Dark things get some light too, but not what the game has faded to black.
        float extra = min(max(max(before.r, before.g), before.b), 0.15);
        color.rgb += fog.w * seen * Rim(place, pixel, reach) * (before + extra);
    }
}
