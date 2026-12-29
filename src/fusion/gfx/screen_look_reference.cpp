// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <cmath>
#include <utility>
#include "fusion/gfx/screen_look_reference.h"

namespace Fusion::Look::Reference {

using Common::Vec3f;

namespace {

Vec3f All(f32 value) {
    return {value, value, value};
}

/// Applies a function to each channel.
template <typename F, typename... Args>
Vec3f Each(F&& function, const Args&... args) {
    return {function(args.x...), function(args.y...), function(args.z...)};
}

f32 Clamp01(f32 value) {
    return std::clamp(value, 0.0f, 1.0f);
}

f32 Fract(f32 value) {
    return value - std::floor(value);
}

f32 Mix(f32 a, f32 b, f32 part) {
    return a * (1.0f - part) + b * part;
}

Vec3f Mix(const Vec3f& a, const Vec3f& b, f32 part) {
    return a * (1.0f - part) + b * part;
}

f32 FromSrgb(f32 c) {
    return c < 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
}

f32 ToSrgb(f32 c) {
    c = Clamp01(c);
    return c < 0.0031308f ? c * 12.92f : 1.055f * std::pow(c, 1.0f / 2.4f) - 0.055f;
}

f32 LitBefore(f32 x, f32 start, f32 lit) {
    return std::floor(x) * lit + std::clamp(Fract(x) - start, 0.0f, lit);
}

f32 Lit(f32 x, f32 width, f32 start, f32 lit) {
    return (LitBefore(x + width * 0.5f, start, lit) - LitBefore(x - width * 0.5f, start, lit)) /
           width;
}

/// The functions of screen_look.frag, with its names.
struct Shader {
    const LookBlock& block;
    const Picture& screen;
    std::span<const Picture> shrunk;
    f32 u;
    f32 v;
    bool is_linear;

    Vec3f Light(const Vec3f& c) const {
        const Vec3f monitor = Each(FromSrgb, c);
        if (block.kind[1] == 0) {
            return monitor;
        }
        const auto curve = [this](f32 value, std::size_t channel) {
            const f32 at = Clamp01(value) * 10.0f;
            const std::size_t i = std::min(static_cast<std::size_t>(at), std::size_t{9});
            const f32 gamma = Mix(block.gammas[i * 4 + channel], block.gammas[i * 4 + 4 + channel],
                                  at - static_cast<f32>(i));
            return std::pow(std::max(value, 1e-5f), gamma);
        };
        const std::array<f32, 3> light{curve(c.x, 0), curve(c.y, 1), curve(c.z, 2)};
        std::array<f32, 3> mixed{};
        for (std::size_t row = 0; row < 3; ++row) {
            for (std::size_t channel = 0; channel < 3; ++channel) {
                mixed[row] += block.mixing[channel * 4 + row] * light[channel];
            }
        }
        return Mix(monitor, Each(Clamp01, Vec3f{mixed[0], mixed[1], mixed[2]}), block.shown[2]);
    }

    Vec3f Full() const {
        return screen.Sample(u, v, is_linear);
    }

    Vec3f Sharp(f32 x, f32 y) const {
        const auto part = [](f32 q, f32 pixels) {
            return Clamp01((Fract(q) - 0.5f) * std::max(pixels, 1.0f) + 0.5f);
        };
        const f32 part_x = part(x - 0.5f, block.cells[2]);
        const f32 part_y = part(y - 0.5f, block.cells[3]);
        const s32 i = static_cast<s32>(std::floor(x - 0.5f));
        const s32 j = static_cast<s32>(std::floor(y - 0.5f));
        const Picture& cells = shrunk[0];
        return Mix(Mix(cells.At(i, j), cells.At(i + 1, j), part_x),
                   Mix(cells.At(i, j + 1), cells.At(i + 1, j + 1), part_x), part_y);
    }

    Vec3f Mesh(const Vec3f& light, const Vec3f& lit, f32 share) const {
        const f32 keep = block.pixel[2];
        return Each(
            [share, keep](f32 value, f32 is_lit) {
                const f32 on = std::min(1.0f, value / share);
                const f32 off = std::max(0.0f, (value - share) / (1.0f - share));
                return Mix(value * is_lit, Mix(off, on, is_lit), keep);
            },
            light, lit);
    }

    Vec3f Lcd(f32 x, f32 y, const Vec3f& light) const {
        const f32 gap = block.pixel[1];
        const f32 lit = 1.0f - gap;
        const f32 cover_x =
            Mix(lit, Lit(x, 1.0f / block.cells[2], gap * 0.5f, lit), block.shown[0]);
        const f32 cover_y =
            Mix(lit, Lit(y, 1.0f / block.cells[3], gap * 0.5f, lit), block.shown[1]);
        return Mix(light, Mesh(light, All(cover_x * cover_y), lit * lit), block.pixel[0]);
    }

    Vec3f Panel(f32 x, f32 y, const Vec3f& light) const {
        constexpr f32 Third = 1.0f / 3.0f;
        const f32 gap = block.pixel[1];
        const f32 lit_x = 1.0f - gap * 1.4f;
        const f32 lit_y = (1.0f - gap * 0.6f) * Third;
        const f32 column =
            Mix(lit_x, Lit(x * 2.0f, 2.0f / block.cells[2], (1.0f - lit_x) * 0.5f, lit_x),
                block.shown[0]);
        const auto line = [&](f32 place) {
            return column * Mix(lit_y,
                                Lit(place, 1.0f / block.cells[3], (Third - lit_y) * 0.5f, lit_y),
                                block.shown[1]);
        };
        const Vec3f lit{line(y), line(y - Third), line(y - 2.0f * Third)};
        return Mix(light, Mesh(light, lit, lit_x * lit_y), block.pixel[0]);
    }

    Vec3f Level(f32 x, f32 y, std::size_t level) const {
        return shrunk[level].Sample(x / block.cells[0], y / block.cells[1]);
    }

    Vec3f Crt(f32 x, f32 y, f32 monitor_x) const {
        const auto& [scan, mask, bend, glow] = block.tube;
        f32 edge = 1.0f;
        if (bend > 0.0f) {
            const f32 a = x / block.cells[0] * 2.0f - 1.0f;
            const f32 b = y / block.cells[1] * 2.0f - 1.0f;
            const f32 bent_a = a * (1.0f + bend * 0.12f * (b * b));
            const f32 bent_b = b * (1.0f + bend * 0.12f * (a * a));
            x = (bent_a * 0.5f + 0.5f) * block.cells[0];
            y = (bent_b * 0.5f + 0.5f) * block.cells[1];
            edge = Clamp01(
                std::min((1.0f - std::abs(bent_a)) * block.cells[0] * 0.5f * block.cells[2],
                         (1.0f - std::abs(bent_b)) * block.cells[1] * 0.5f * block.cells[3]) *
                0.5f);
        }
        if (edge == 0.0f) {
            return All(0.0f);
        }

        const f32 wide = 1.0f / block.cells[3];
        Vec3f light = All(0.0f);
        Vec3f even = All(0.0f);
        for (s32 k = -1; k <= 1; ++k) {
            const f32 middle = std::floor(y) + static_cast<f32>(k) + 0.5f;
            const f32 away = y - middle;
            const Vec3f beam =
                Light(Level(x, middle, 0) * 0.5f + Level(x + 0.6f, middle, 0) * 0.25f +
                      Level(x - 0.6f, middle, 0) * 0.25f);
            light += Each(
                [&](f32 value) {
                    f32 size = Mix(0.6f, Mix(0.10f, 0.27f, std::sqrt(value)), scan);
                    size = std::sqrt(size * size + wide * wide / 12.0f);
                    return value * std::exp(-away * away / (2.0f * size * size)) / (size * 2.5066f);
                },
                beam);
            even += beam * std::max(0.0f, 1.0f - std::abs(away));
        }
        light = Mix(even, light, block.shown[1]);

        const s32 stripe = static_cast<s32>(monitor_x) % 3;
        const Vec3f lit{stripe == 0 ? 1.0f : 0.0f, stripe == 1 ? 1.0f : 0.0f,
                        stripe == 2 ? 1.0f : 0.0f};
        const f32 part = mask * block.shown[0];
        light = Each(
            [part](f32 value, f32 is_lit) {
                return Mix(value,
                           Mix(std::max(0.0f, (value - 0.333f) / 0.667f),
                               std::min(1.0f, value * 3.0f), is_lit),
                           part);
            },
            light, lit);

        if (glow > 0.0f) {
            const Vec3f near_glow = Mix(Level(x, y, 2), Level(x, y, 3), 0.5f);
            light += (Light(near_glow) * 0.6f + Light(Level(x, y, 4)) * 0.4f) * (glow * 0.35f);
        }
        return light * edge;
    }

    Vec3f Main() const {
        const f32 x = (v - block.place[0]) * block.place[2];
        const f32 y = (u - block.place[1]) * block.place[3];
        const f32 monitor_x = std::floor(x * block.cells[2] + 0.25f);
        const f32 monitor_y = std::floor(y * block.cells[3] + 0.25f);

        Vec3f light;
        switch (static_cast<Pattern>(block.kind[0])) {
        case Pattern::Sharp:
            light = Light(Sharp(x, y));
            break;
        case Pattern::Lcd:
            light = Lcd(x, y, Light(Mix(Sharp(x, y), Full(), block.pixel[3])));
            break;
        case Pattern::Panel:
            light = Panel(x, y, Light(Mix(Sharp(x, y), Full(), block.pixel[3])));
            break;
        case Pattern::Crt:
            light = Crt(x, y, monitor_x);
            break;
        default:
            light = Light(Full());
            break;
        }

        const auto& [saturation, brightness, contrast, warmth] = block.tint;
        const f32 gray = light.x * 0.2126f + light.y * 0.7152f + light.z * 0.0722f;
        light = Mix(All(gray), light, saturation);
        light.x *= brightness * (1.0f + 0.18f * warmth);
        light.y *= brightness;
        light.z *= brightness * (1.0f - 0.30f * warmth);

        const f32 noise = Fract(52.9829189f * Fract((monitor_x + 0.5f) * 0.06711056f +
                                                    (monitor_y + 0.5f) * 0.00583715f));
        return Each(
            [contrast, noise](f32 value) {
                return Clamp01((ToSrgb(value) - 0.5f) * contrast + 0.5f + (noise - 0.5f) / 255.0f);
            },
            light);
    }
};

} // Anonymous namespace

const Vec3f& Picture::At(s32 x, s32 y) const {
    x = std::clamp(x, 0, static_cast<s32>(width) - 1);
    y = std::clamp(y, 0, static_cast<s32>(height) - 1);
    return pixels[static_cast<std::size_t>(y) * width + static_cast<std::size_t>(x)];
}

Vec3f Picture::Sample(f32 u, f32 v, bool is_linear) const {
    f32 x = u * static_cast<f32>(width);
    f32 y = v * static_cast<f32>(height);
    if (!is_linear) {
        return At(static_cast<s32>(std::floor(x)), static_cast<s32>(std::floor(y)));
    }
    x -= 0.5f;
    y -= 0.5f;
    const s32 i = static_cast<s32>(std::floor(x));
    const s32 j = static_cast<s32>(std::floor(y));
    return Mix(Mix(At(i, j), At(i + 1, j), Fract(x)), Mix(At(i, j + 1), At(i + 1, j + 1), Fract(x)),
               Fract(y));
}

Picture Shrink(const Picture& from, const ShrinkBlock& block) {
    Picture result{static_cast<u32>(block.size[0]), static_cast<u32>(block.size[1])};
    const std::array<f32, 2> texels{static_cast<f32>(from.width), static_cast<f32>(from.height)};
    for (u32 y = 0; y < result.height; ++y) {
        for (u32 x = 0; x < result.width; ++x) {
            constexpr int Most = 13;
            std::array<f32, 2> first{};
            std::array<f32, 2> last{};
            std::array<f32, 2> group{};
            for (std::size_t i = 0; i < 2; ++i) {
                const auto corner = [&](f32 along, f32 down) {
                    return (block.origin[i] + block.along[i] * (along / block.size[0]) +
                            block.down[i] * (down / block.size[1])) *
                           texels[i];
                };
                const f32 a = corner(static_cast<f32>(x), static_cast<f32>(y));
                const f32 b = corner(static_cast<f32>(x + 1), static_cast<f32>(y + 1));
                first[i] = std::min(a, b);
                last[i] = std::max(a, b);
                group[i] = std::max(1.0f, std::ceil((last[i] - first[i]) / (Most - 1.0f) - 0.01f));
            }
            Vec3f sum = All(0.0f);
            f32 weight = 0.0f;
            for (int j = 0; j < Most; ++j) {
                for (int i = 0; i < Most; ++i) {
                    const f32 left =
                        (std::floor(first[0] / group[0]) + static_cast<f32>(i)) * group[0];
                    const f32 top =
                        (std::floor(first[1] / group[1]) + static_cast<f32>(j)) * group[1];
                    const f32 wide = std::min(last[0], left + group[0]) - std::max(first[0], left);
                    const f32 high = std::min(last[1], top + group[1]) - std::max(first[1], top);
                    if (wide > 0.0f && high > 0.0f) {
                        sum += from.Sample((left + group[0] * 0.5f) / texels[0],
                                           (top + group[1] * 0.5f) / texels[1]) *
                               (wide * high);
                        weight += wide * high;
                    }
                }
            }
            result.At(x, y) = Each(
                [weight](f32 value) {
                    return std::floor(value / std::max(weight, 1e-6f) * 255.0f + 0.504f) / 255.0f;
                },
                sum);
        }
    }
    return result;
}

std::vector<Picture> ShrinkAll(const Picture& screen, const ShownScreen& shown, u32 levels) {
    std::vector<Picture> shrunk;
    for (u32 level = 0; level < levels; ++level) {
        shrunk.push_back(level == 0 ? Shrink(screen, MakeShrinkBlock(shown.texcoords, shown.cells))
                                    : Shrink(shrunk.back(), MakeShrinkBlock(shown.cells, level)));
    }
    return shrunk;
}

Vec3f Shade(const LookBlock& block, const Picture& screen, std::span<const Picture> shrunk, f32 u,
            f32 v, bool is_linear) {
    return Shader{block, screen, shrunk, u, v, is_linear}.Main();
}

Picture Draw(const ScreenLook& look, const Picture& screen, const ShownScreen& shown,
             bool is_linear) {
    const LookBlock block = MakeLookBlock(look, shown);
    const std::vector<Picture> shrunk = ShrinkAll(screen, shown, LevelsNeeded(look));
    const auto& place = shown.texcoords;
    Picture result{static_cast<u32>(std::ceil(shown.width)),
                   static_cast<u32>(std::ceil(shown.height))};
    for (u32 y = 0; y < result.height; ++y) {
        const f32 down = (static_cast<f32>(y) + 0.5f) / shown.height;
        for (u32 x = 0; x < result.width; ++x) {
            const f32 along = (static_cast<f32>(x) + 0.5f) / shown.width;
            result.At(x, y) = Shade(block, screen, shrunk, Mix(place.bottom, place.top, down),
                                    Mix(place.left, place.right, along), is_linear);
        }
    }
    return result;
}

} // namespace Fusion::Look::Reference
