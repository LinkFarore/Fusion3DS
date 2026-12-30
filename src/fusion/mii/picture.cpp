// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <cmath>
#include <numbers>
#include <optional>
#include <span>
#include "fusion/mii/picture.h"

namespace Fusion::Miis {

namespace {

using Common::Vec2f;
using Common::Vec3f;
using Common::Vec4f;

/// The colors that a Mii can choose, as games show them. From 0 to 255.
using Color = std::array<u8, 3>;
constexpr std::array<Color, 6> SkinColors{{{255, 211, 173},
                                           {255, 182, 107},
                                           {222, 121, 66},
                                           {255, 170, 140},
                                           {173, 81, 41},
                                           {99, 44, 24}}};
constexpr std::array<Color, 8> HairColors{{{45, 40, 40},
                                           {64, 32, 16},
                                           {92, 24, 10},
                                           {124, 58, 20},
                                           {120, 120, 128},
                                           {78, 62, 16},
                                           {136, 88, 24},
                                           {208, 160, 74}}};
constexpr std::array<Color, 6> EyeColors{
    {{0, 0, 0}, {108, 112, 112}, {102, 60, 44}, {96, 94, 48}, {70, 84, 168}, {56, 112, 88}}};
constexpr std::array<std::array<Color, 2>, 5> LipColors{{{{{216, 82, 8}, {130, 40, 12}}},
                                                         {{{240, 12, 8}, {120, 12, 12}}},
                                                         {{{245, 72, 72}, {136, 40, 40}}},
                                                         {{{240, 154, 116}, {140, 80, 72}}},
                                                         {{{140, 80, 64}, {70, 30, 20}}}}};
constexpr std::array<Color, 6> GlassesColors{
    {{24, 24, 24}, {96, 56, 16}, {168, 16, 8}, {32, 48, 104}, {168, 96, 0}, {120, 112, 104}}};
constexpr std::array<Color, 12> ShirtColors{{{210, 30, 20},
                                             {255, 110, 25},
                                             {255, 216, 32},
                                             {120, 210, 32},
                                             {0, 120, 48},
                                             {10, 72, 180},
                                             {60, 170, 222},
                                             {245, 90, 125},
                                             {115, 40, 173},
                                             {72, 56, 24},
                                             {224, 224, 224},
                                             {24, 24, 20}}};
constexpr Color LidColor{100, 190, 230};
constexpr Color MoleColor{30, 26, 26};
constexpr Color White{255, 255, 255};
constexpr Color Black{0, 0, 0};

/// Any number is safe: one that is too high takes the last color.
template <typename T, std::size_t N>
const T& Pick(const std::array<T, N>& from, u32 index) {
    return from[std::min<std::size_t>(index, N - 1)];
}

Vec3f ToFloat(const Color& color) {
    return {color[0] / 255.0f, color[1] / 255.0f, color[2] / 255.0f};
}

/// What each channel of a picture stands for.
struct Paint {
    std::array<Vec3f, 3> colors;
    std::optional<Vec3f> ground{};

    /// The picture's own colors times one color.
    static Paint Times(const Color& color) {
        const Vec3f c = ToFloat(color);
        return {{{{c.x, 0.0f, 0.0f}, {0.0f, c.y, 0.0f}, {0.0f, 0.0f, c.z}}}};
    }
    static Paint Channels(const Color& red, const Color& green, const Color& blue) {
        return {{{ToFloat(red), ToFloat(green), ToFloat(blue)}}};
    }
    /// Half of the color where the picture is black, all of it where it is white. Nothing is clear.
    static Paint Shades(const Color& color) {
        Paint paint = Times(color);
        for (auto& channel : paint.colors) {
            channel = channel * 0.5f;
        }
        paint.ground = ToFloat(color) * 0.5f;
        return paint;
    }
    Vec4f operator()(const Vec4f& in) const {
        const Vec3f c = colors[0] * in.x + colors[1] * in.y + colors[2] * in.z;
        if (ground) {
            return {ground->x + c.x, ground->y + c.y, ground->z + c.z, 1.0f};
        }
        return {std::min(c.x, in.w), std::min(c.y, in.w), std::min(c.z, in.w), in.w};
    }
};

/// Puts a color with an alpha, both multiplied, on top of another one.
void Blend(Vec4f& under, const Vec4f& over) {
    under = under * (1.0f - over.w) + over;
}

/// A square sheet with a painted face or skin.
struct Sheet {
    static constexpr s32 Size = 256;
    std::vector<Vec4f> pixels = std::vector<Vec4f>(static_cast<std::size_t>(Size) * Size);

    /// Middle, size and position in 64ths of the sheet. `turn` in degrees, clockwise. A half
    /// does not fade at its inner edge, where it meets the other one.
    void Put(const Picture& picture, const Paint& paint, float x, float y, float width,
             float height, float turn = 0.0f, bool is_mirrored = false, bool is_half = false) {
        if (picture.IsEmpty() || width <= 0.0f || height <= 0.0f) {
            return;
        }
        constexpr float Scale = Size / 64.0f;
        x *= Scale;
        y *= Scale;
        width *= Scale;
        height *= Scale;
        const float angle = turn * std::numbers::pi_v<float> / 180.0f;
        const float c = std::cos(angle);
        const float s = std::sin(angle);
        const float reach = std::hypot(width, height) * 0.5f + 1.0f;
        const auto from = [](float value) { return std::clamp(static_cast<s32>(value), 0, Size); };
        // Several samples in a pixel, or thin lines of a small picture break.
        const s32 samples = picture.width > width * 1.5f ? 3 : 2;
        const float share = 1.0f / static_cast<float>(samples * samples);
        const float last = 1.0f - 0.5f / static_cast<float>(picture.width);
        for (s32 row = from(y - reach); row < from(y + reach + 1.0f); row++) {
            for (s32 column = from(x - reach); column < from(x + reach + 1.0f); column++) {
                Vec4f color{};
                for (s32 i = 0; i < samples * samples; i++) {
                    const float dx = static_cast<float>(column) - x +
                                     (static_cast<float>(i % samples) + 0.5f) / samples;
                    const float dy = static_cast<float>(row) - y +
                                     (static_cast<float>(i / samples) + 0.5f) / samples;
                    const float u = (dx * c + dy * s) / width;
                    const float v = (dy * c - dx * s) / height;
                    float across = is_mirrored ? 0.5f - u : 0.5f + u;
                    if (is_half && across > 1.0f) {
                        continue;
                    }
                    across = is_half ? std::min(across, last) : across;
                    color += picture.Sample(across, 0.5f + v) * share;
                }
                if (color.w > 0.0f) {
                    Blend(pixels[static_cast<std::size_t>(row) * Size + column], paint(color));
                }
            }
        }
    }
    /// Over the whole sheet. Unlike a part, it does not fade at its edges, because the two halves
    /// of a face meet there.
    void PutAll(const Picture& picture, const Paint& paint) {
        if (picture.IsEmpty()) {
            return;
        }
        for (s32 i = 0; i < Size * Size; i++) {
            const Vec4f color =
                picture.SampleOnSurface((static_cast<float>(i % Size) + 0.5f) / Size,
                                        (static_cast<float>(i / Size) + 0.5f) / Size);
            if (color.w > 0.0f) {
                Blend(pixels[i], paint(color));
            }
        }
    }
    Picture Take(bool is_mirrored = false) {
        const auto wrap = is_mirrored ? Picture::Wrap::Mirror : Picture::Wrap::Edge;
        return {.width = Size, .height = Size, .wraps = {wrap}, .pixels = std::move(pixels)};
    }
};

// Where games put the parts, in 64ths of the face's sheet. We measured this with parts of our own,
// which were only marks.

constexpr float DegreesPerStep = 11.25f;

/// How many steps a kind of eye or brow is turned by itself.
s32 TurnOfEye(u32 type) {
    constexpr std::array<u8, 29> Turned{0,  4,  8,  13, 14, 18, 19, 21, 23, 24, 26, 29, 33, 34, 35,
                                        38, 39, 40, 43, 44, 45, 46, 47, 48, 49, 50, 51, 56, 59};
    return std::ranges::find(Turned, type) != Turned.end() ? 1 : 0;
}
s32 TurnOfBrow(u32 type) {
    constexpr std::array<s8, 24> Turns{0, 0, 1, -1, 0,  -1, 0, -1, 2, -1, 0,  -2,
                                       1, 1, 0, 0,  -1, -1, 0, 0,  1, 0,  -1, 1};
    return type < Turns.size() ? Turns[type] : 0;
}

/// Eyes and brows: one is the mirror image of the other, and they turn about their inner end.
void PutPair(Sheet& sheet, const Picture& picture, const Paint& paint, float width, float height,
             float inner, float y, float turn) {
    const float angle = turn * std::numbers::pi_v<float> / 180.0f;
    const float dx = width * 0.5f * std::cos(angle);
    const float dy = -width * 0.5f * std::sin(angle);
    sheet.Put(picture, paint, 32.0f - inner - dx, y + dy, width, height, turn);
    sheet.Put(picture, paint, 32.0f + inner + dx, y + dy, width, height, -turn, true);
}

Picture PaintFace(const Parts& parts, const Mii::MiiData& mii) {
    Sheet sheet;
    const auto beard_paint = Paint::Times(Pick(HairColors, mii.beard_details.color));
    if (const u32 type = mii.mustache_details.mustache_type; type != 0) {
        const float width = 4.05f + 1.65f * static_cast<float>(mii.beard_details.scale);
        const float y = 31.5f + 1.075f * static_cast<float>(mii.beard_details.y);
        const Picture half = parts.GetPicture(PartList::Mustache, type);
        const float height = width * 2.02f;
        const float middle = width * 0.5f;
        sheet.Put(half, beard_paint, 32.0f - middle, y, width, height, 0.0f, false, true);
        sheet.Put(half, beard_paint, 32.0f + middle, y, width, height, 0.0f, true, true);
    }
    {
        const auto& mouth = mii.mouth_details;
        const float width = 5.6f + 2.2f * static_cast<float>(mouth.scale);
        const auto& lips = Pick(LipColors, mouth.color);
        sheet.Put(parts.GetPicture(PartList::Mouth, mouth.type),
                  Paint::Channels(lips[0], lips[1], White), 32.0f,
                  29.2f + 1.063f * static_cast<float>(mii.mustache_details.mouth_y), width,
                  width * (0.445f + 0.0945f * static_cast<float>(mouth.aspect)));
    }
    {
        const auto& eye = mii.eye_details;
        const float width = 4.9f + 1.9f * static_cast<float>(eye.scale);
        const s32 turn = static_cast<s32>(eye.rotate) - 4 + TurnOfEye(eye.type);
        PutPair(sheet, parts.GetPicture(PartList::Eye, eye.type),
                Paint::Channels(LidColor, White, Pick(EyeColors, eye.color)), width,
                width * (0.6f + 0.0925f * static_cast<float>(eye.aspect)),
                0.89f * static_cast<float>(eye.x), 18.5f + 1.06f * static_cast<float>(eye.y),
                DegreesPerStep * static_cast<float>(turn));
    }
    {
        const auto& brow = mii.eyebrow_details;
        const float width = 4.6f + 1.8f * static_cast<float>(brow.scale);
        const s32 turn = static_cast<s32>(brow.rotate) - 6 + TurnOfBrow(brow.style);
        PutPair(sheet, parts.GetPicture(PartList::Brow, brow.style),
                Paint::Times(Pick(HairColors, brow.color)), width,
                width * (0.56f + 0.115f * static_cast<float>(brow.aspect)),
                0.88f * static_cast<float>(brow.x), 16.35f + 1.08f * static_cast<float>(brow.y),
                DegreesPerStep * static_cast<float>(turn));
    }
    if (const auto& mole = mii.mole_details; mole.type != 0) {
        const float size = 1.1f + 0.38f * static_cast<float>(mole.scale);
        sheet.Put(parts.GetPicture(PartList::Mole, mole.type), Paint::Times(MoleColor),
                  17.8f + 1.7725f * static_cast<float>(mole.x),
                  18.1f + 1.06f * static_cast<float>(mole.y), size, size);
    }
    return sheet.Take();
}

/// Only the half on the right: games mirror it.
Picture PaintSkin(const Parts& parts, const Mii::MiiData& mii) {
    Sheet sheet;
    const Vec3f skin = ToFloat(Pick(SkinColors, mii.face_style.skin_color));
    std::ranges::fill(sheet.pixels, Vec4f{skin.x, skin.y, skin.z, 1.0f});
    if (mii.face_details.makeup != 0) {
        sheet.PutAll(parts.GetPicture(PartList::Makeup, mii.face_details.makeup),
                     Paint::Times(White));
    }
    if (mii.face_details.wrinkles != 0) {
        sheet.PutAll(parts.GetPicture(PartList::Wrinkle, mii.face_details.wrinkles),
                     Paint::Times(Black));
    }
    if (mii.beard_details.type >= 4) {
        sheet.PutAll(parts.GetPicture(PartList::Stubble, mii.beard_details.type - 3),
                     Paint::Times(Pick(HairColors, mii.beard_details.color)));
    }
    return sheet.Take(true);
}

/// Draws triangles with a depth buffer, each pixel from four smaller ones.
class Canvas {
public:
    /// `hair` is what may need more room than usual. Then everything becomes a little smaller.
    Canvas(const PictureOptions& options, std::span<const Model> hair, const Vec3f& hair_place)
        : width{std::clamp(options.width, 1u, 2048u)},
          height{std::clamp(options.height, 1u, 2048u)}, sine{std::sin(options.turn)},
          cosine{std::cos(options.turn)}, shown{RoomFor(hair, hair_place)},
          scale{static_cast<float>(std::min(width, height) * Samples) / shown * options.zoom},
          colors(static_cast<std::size_t>(width) * height * Samples * Samples),
          depths(colors.size(), -1e9f) {}

    struct Surface {
        Vec3f color{};
        const Picture* picture = nullptr; ///< Instead of the color
        Paint paint = Paint::Times(White);
        Vec3f place{};
        float size = 1.0f;
        float shine = 0.14f;
        bool is_lit = true;
        bool is_solid = true; ///< Hides what is behind it
    };

    void Draw(const Model& model, const Surface& surface) {
        std::vector<Corner> corners;
        corners.reserve(model.points.size());
        for (std::size_t i = 0; i < model.points.size(); i++) {
            const Vec3f p = Turn(model.points[i] * surface.size + surface.place) -
                            Vec3f{0.0f, Lowest + shown * 0.5f, 0.0f};
            const float near = Near(p.z);
            corners.push_back({
                .x = static_cast<float>(width * Samples) * 0.5f + p.x * near * scale,
                .y = static_cast<float>(height * Samples) * 0.5f - p.y * near * scale,
                .z = p.z,
                .normal = Turn(model.normals[i]),
                .coord = i < model.coords.size() ? model.coords[i] : Vec2f{},
            });
        }
        for (std::size_t i = 0; i + 2 < model.indices.size(); i += 3) {
            DrawTriangle(corners[model.indices[i]], corners[model.indices[i + 1]],
                         corners[model.indices[i + 2]], surface);
        }
    }

    DrawnPicture Finish() const {
        DrawnPicture out{.width = width, .height = height, .pixels = {}};
        out.pixels.reserve(static_cast<std::size_t>(width) * height * 4);
        for (u32 y = 0; y < height; y++) {
            for (u32 x = 0; x < width; x++) {
                Vec4f sum{};
                for (u32 i = 0; i < Samples * Samples; i++) {
                    sum += colors[static_cast<std::size_t>(y * Samples + i / Samples) * width *
                                      Samples +
                                  x * Samples + i % Samples];
                }
                const float alpha = sum.w / (Samples * Samples);
                const float unit = sum.w > 0.0f ? 255.0f / sum.w : 0.0f;
                for (const float value :
                     {sum.x * unit, sum.y * unit, sum.z * unit, alpha * 255.0f}) {
                    out.pixels.push_back(static_cast<u8>(std::clamp(value + 0.5f, 0.0f, 255.0f)));
                }
            }
        }
        return out;
    }

private:
    static constexpr u32 Samples = 2;
    static constexpr float UsualHeight = 95.0f; ///< A head is about 60 high. Hair needs room too
    static constexpr float Lowest = -15.5f;     ///< The lower edge of the picture
    static constexpr float Distance = 170.0f;

    struct Corner {
        float x;
        float y;
        float z;
        Vec3f normal;
        Vec2f coord;
    };

    Vec3f Turn(const Vec3f& v) const {
        return {v.x * cosine + v.z * sine, v.y, v.z * cosine - v.x * sine};
    }

    /// How much larger something is that is closer.
    static float Near(float z) {
        return Distance / std::max(Distance - z, 1.0f);
    }

    /// How much height the picture has to show, so that it holds these models.
    float RoomFor(std::span<const Model> models, const Vec3f& place) const {
        constexpr float Edge = 1.03f;                    // Clear at least for a pixel
        constexpr float MostHeight = UsualHeight * 2.0f; // Damaged models can be anywhere
        const float aspect =
            static_cast<float>(width) / static_cast<float>(std::min(width, height));
        float room = UsualHeight;
        for (const Model& model : models) {
            for (const Vec3f& point : model.points) {
                const Vec3f p = Turn(point + place);
                const float near = Near(p.z);
                room = std::max({room, 2.0f * (p.y - Lowest) * near / (1.0f + near) * Edge,
                                 2.0f * std::abs(p.x) * near / aspect * Edge});
            }
        }
        return std::min(room, MostHeight);
    }

    void DrawTriangle(const Corner& a, const Corner& b, const Corner& c, const Surface& surface) {
        const float area = (b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y);
        if (!(area < -1e-6f)) { // Seen from behind: games leave it out
            return;
        }
        const s32 full_width = static_cast<s32>(width * Samples);
        const s32 full_height = static_cast<s32>(height * Samples);
        const auto low = [](float p, float q, float r, s32 max) {
            return static_cast<s32>(std::clamp(std::min({p, q, r}), 0.0f, static_cast<float>(max)));
        };
        const auto high = [](float p, float q, float r, s32 max) {
            return static_cast<s32>(
                std::clamp(std::max({p, q, r}) + 1.0f, 0.0f, static_cast<float>(max)));
        };
        for (s32 y = low(a.y, b.y, c.y, full_height); y < high(a.y, b.y, c.y, full_height); y++) {
            for (s32 x = low(a.x, b.x, c.x, full_width); x < high(a.x, b.x, c.x, full_width); x++) {
                const float px = static_cast<float>(x) + 0.5f;
                const float py = static_cast<float>(y) + 0.5f;
                const float wb = ((px - a.x) * (c.y - a.y) - (c.x - a.x) * (py - a.y)) / area;
                const float wc = ((b.x - a.x) * (py - a.y) - (px - a.x) * (b.y - a.y)) / area;
                const float wa = 1.0f - wb - wc;
                if (wa < -1e-6f || wb < -1e-6f || wc < -1e-6f) {
                    continue;
                }
                const std::size_t at = static_cast<std::size_t>(y) * full_width + x;
                const float z = a.z * wa + b.z * wb + c.z * wc;
                if (z <= depths[at]) {
                    continue;
                }
                Vec4f color{surface.color.x, surface.color.y, surface.color.z, 1.0f};
                if (surface.picture) {
                    const Vec2f uv = a.coord * wa + b.coord * wb + c.coord * wc;
                    // The first row of a picture is the upper one, while v counts upwards.
                    color = surface.paint(surface.picture->SampleOnSurface(uv.x, 1.0f - uv.y));
                }
                if (surface.is_lit) {
                    Light(color, a.normal * wa + b.normal * wb + c.normal * wc, surface.shine);
                }
                Blend(colors[at], color);
                if (surface.is_solid) {
                    depths[at] = z;
                }
            }
        }
    }

    static void Light(Vec4f& color, Vec3f normal, float shine) {
        if (normal.Length2() > 1e-12f) {
            normal.Normalize();
        } else {
            normal = {0.0f, 0.0f, 1.0f};
        }
        constexpr Vec3f Lamp{-0.3201f, 0.5802f, 0.7490f};
        constexpr Vec3f Half{-0.1712f, 0.3103f, 0.9351f}; // Between the lamp and the viewer
        const float diffuse = std::clamp(Common::Dot(normal, Lamp) * 0.48f + 0.62f, 0.0f, 1.1f);
        const float glare =
            std::pow(std::max(Common::Dot(normal, Half), 0.0f), 20.0f) * shine * color.w;
        color.x = std::min(color.x * diffuse + glare, color.w);
        color.y = std::min(color.y * diffuse + glare, color.w);
        color.z = std::min(color.z * diffuse + glare, color.w);
    }

    u32 width;
    u32 height;
    float sine;
    float cosine;
    float shown; ///< The height of the picture in units
    float scale; ///< Pixels in a unit
    std::vector<Vec4f> colors;
    std::vector<float> depths;
};

/// Neck and shoulders, so that the head does not float.
Model Body() {
    constexpr std::array<Vec2f, 6> Rings{{{3.0f, 3.0f},
                                          {4.5f, 0.0f},
                                          {9.0f, -3.0f},
                                          {11.5f, -9.0f},
                                          {12.5f, -20.0f},
                                          {14.0f, -34.0f}}};
    constexpr u32 Sides = 24;
    Model body;
    for (std::size_t ring = 0; ring < Rings.size(); ring++) {
        const Vec2f above = Rings[ring == 0 ? 0 : ring - 1];
        const Vec2f below = Rings[std::min(ring + 1, Rings.size() - 1)];
        for (u32 side = 0; side <= Sides; side++) {
            const float angle = 2.0f * std::numbers::pi_v<float> * static_cast<float>(side) / Sides;
            const float x = std::sin(angle);
            const float z = std::cos(angle);
            body.points.push_back({Rings[ring].x * x, Rings[ring].y, Rings[ring].x * z * 0.75f});
            body.normals.push_back(
                Vec3f{(above.y - below.y) * x, below.x - above.x, (above.y - below.y) * z}
                    .Normalized());
        }
    }
    for (u32 ring = 0; ring + 1 < Rings.size(); ring++) {
        for (u32 side = 0; side < Sides; side++) {
            const u16 a = static_cast<u16>(ring * (Sides + 1) + side);
            const u16 b = static_cast<u16>(a + Sides + 1);
            body.indices.insert(body.indices.end(),
                                {a, b, static_cast<u16>(b + 1), a, static_cast<u16>(b + 1),
                                 static_cast<u16>(a + 1)});
        }
    }
    return body;
}

} // namespace

DrawnPicture DrawMii(const Parts& parts, const Mii::MiiData& mii, const PictureOptions& options) {
    const Vec3f shirt = ToFloat(Pick(ShirtColors, mii.mii_details.favorite_color));
    const Vec3f skin = ToFloat(Pick(SkinColors, mii.face_style.skin_color));
    const Vec3f hair = ToFloat(Pick(HairColors, mii.hair_details.color));
    // Any number is safe: one that is too high takes the last head.
    const u32 face = std::min<u32>(mii.face_style.type, parts.Count(PartList::Head) - 1);
    const Model head = parts.GetModel(PartList::Head, face);
    const auto& [hair_place, nose_place, beard_place] = head.places;
    const Picture skin_picture = PaintSkin(parts, mii);
    const Picture face_picture = PaintFace(parts, mii);

    // A flipped hairstyle is the mirror image. Its triangles then run the other way.
    const auto get_hair = [&](PartList list) {
        Model model = parts.GetModel(list, mii.hair_style * 2u);
        if (mii.hair_details.flip != 0) {
            for (auto& point : model.points) {
                point.x = -point.x;
            }
            for (auto& normal : model.normals) {
                normal.x = -normal.x;
            }
            for (std::size_t i = 0; i + 2 < model.indices.size(); i += 3) {
                std::swap(model.indices[i], model.indices[i + 1]);
            }
        }
        return model;
    };
    const std::array hair_models{get_hair(PartList::Hair), get_hair(PartList::HairExtra),
                                 get_hair(PartList::Forehead)};

    Canvas canvas{options, hair_models, hair_place};
    canvas.Draw(Body(), {.color = shirt});
    if (head.IsEmpty()) {
        return canvas.Finish();
    }
    canvas.Draw(head, {.picture = &skin_picture});
    canvas.Draw(parts.GetModel(PartList::Face, face),
                {.picture = &face_picture, .is_lit = false, .is_solid = false});
    {
        const auto& nose = mii.nose_details;
        const float size = 0.4f + 0.175f * static_cast<float>(nose.scale);
        const Vec3f place =
            nose_place + Vec3f{0.0f, -1.5f * (static_cast<float>(nose.y) - 8.0f), 0.0f};
        canvas.Draw(parts.GetModel(PartList::Nose, nose.type),
                    {.color = skin, .place = place, .size = size});
        const Picture line = parts.GetPicture(PartList::NoseLinePicture, nose.type);
        const bool has_colors = std::ranges::any_of(
            line.pixels, [](const Vec4f& p) { return p.x != p.w || p.y != p.w || p.z != p.w; });
        canvas.Draw(parts.GetModel(PartList::NoseLine, nose.type),
                    {.picture = &line,
                     .paint = Paint::Times(has_colors ? White : Black),
                     .place = place,
                     .size = size,
                     .is_lit = false,
                     .is_solid = false});
    }
    if (const u32 type = mii.beard_details.type; type >= 1 && type <= 3) {
        canvas.Draw(
            parts.GetModel(PartList::Beard, type),
            {.color = ToFloat(Pick(HairColors, mii.beard_details.color)), .place = beard_place});
    }
    {
        const auto& [hair_model, extra, forehead] = hair_models;
        canvas.Draw(forehead, {.color = skin, .place = hair_place});
        canvas.Draw(hair_model, {.color = hair, .place = hair_place, .shine = 0.2f});
        const Picture shades = parts.GetPicture(PartList::HairExtraPicture, mii.hair_style);
        canvas.Draw(extra,
                    {.color = shirt,
                     .picture = shades.IsEmpty() ? nullptr : &shades,
                     .paint = Paint::Shades(Pick(ShirtColors, mii.mii_details.favorite_color)),
                     .place = hair_place,
                     .shine = 0.1f});
    }
    if (const auto& glasses = mii.glasses_details; glasses.type != 0) {
        const Picture picture = parts.GetPicture(PartList::GlassesPicture, glasses.type);
        canvas.Draw(
            parts.GetModel(PartList::Glasses, 0),
            {.picture = &picture,
             .paint = Paint::Times(Pick(GlassesColors, glasses.color)),
             .place = nose_place +
                      Vec3f{0.0f, 5.0f - 1.5f * (static_cast<float>(glasses.y) - 11.0f), 0.0f},
             .size = 0.4f + 0.15f * static_cast<float>(glasses.scale),
             .is_lit = false,
             .is_solid = false});
    }
    return canvas.Finish();
}

} // namespace Fusion::Miis
