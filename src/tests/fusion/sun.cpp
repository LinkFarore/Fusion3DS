// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <optional>
#include <random>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include "fusion/gfx/sun.h"

using Fusion::Affine;
using Fusion::Sun;
using Fusion::SunAngles;
using Fusion::Vector;

namespace {

constexpr double Degree = std::numbers::pi / 180.0;

double Dot(const Vector& a, const Vector& b) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

/// Numbers that are the same with every compiler
class Random {
public:
    explicit Random(u32 seed) : numbers{seed} {}

    double Between(double low, double high) {
        return low + (high - low) * static_cast<double>(numbers()) / 4294967296.0;
    }

private:
    std::mt19937 numbers;
};

/// A camera in a place whose y axis points up, x to the east and z to the south, in degrees. `turn`
/// goes clockwise from the north, and `down` is how far it looks towards the ground.
struct Camera {
    Vector at{};
    double turn = 0.0;
    double down = 0.0;

    /// From the place to what the camera sees: x up, y to the left and z away from it. The
    /// console's picture stands on its side.
    [[nodiscard]] Affine View() const {
        const double sin = std::sin(turn * Degree), cos = std::cos(turn * Degree);
        const double sink = std::sin(down * Degree), level = std::cos(down * Degree);
        const std::array<Vector, 3> rows{Vector{sin * sink, level, -cos * sink},
                                         Vector{-cos, 0.0, -sin},
                                         Vector{sin * level, -sink, -cos * level}};
        Affine view;
        for (std::size_t row = 0; row < 3; ++row) {
            for (std::size_t axis = 0; axis < 3; ++axis) {
                view.axes[axis][row] = rows[row][axis];
            }
            view.origin[row] = -Dot(rows[row], at);
        }
        return view;
    }
};

/// A box, which begins at a corner of its own as things do in Sun
struct Box {
    u64 key = 0;
    Affine to_place{};
    Vector size{};
    u32 vertices = 36;
    bool is_round = false;

    [[nodiscard]] Vector Corner(std::size_t i) const {
        return {i & 1 ? size[0] : 0.0, i & 2 ? size[1] : 0.0, i & 4 ? size[2] : 0.0};
    }
};

/// A box on the ground, turned around its middle
Box PutDown(u64 key, Vector middle, Vector size, double turn = 0.0, u32 vertices = 36) {
    const double sin = std::sin(turn * Degree), cos = std::cos(turn * Degree);
    Box box{.key = key, .size = size, .vertices = vertices};
    box.to_place.axes = {{{cos, 0.0, sin}, {0.0, 1.0, 0.0}, {-sin, 0.0, cos}}};
    const Vector half{size[0] / 2.0, 0.0, size[2] / 2.0};
    box.to_place.origin = {middle[0] - cos * half[0] + sin * half[2], middle[1],
                           middle[2] - sin * half[0] - cos * half[2]};
    return box;
}

/// Half the picture's height and width at a distance of 1
constexpr double Height = 0.4142;
constexpr double Width = Height * 400.0 / 240.0;

/// What a game draws of these with this camera: nothing that is out of the picture
std::vector<Sun::Object> Draw(Sun& sun, const std::vector<Box>& boxes, const Camera& camera) {
    const Affine view = camera.View();
    std::vector<Sun::Object> objects;
    for (const Box& box : boxes) {
        const Affine to_view = view * box.to_place;
        // Each side of the picture hides a box that is wholly on its other side.
        std::array<bool, 5> hides;
        hides.fill(true);
        for (std::size_t i = 0; i < 8; ++i) {
            const Vector corner = to_view * box.Corner(i);
            const std::array<double, 5> inside{
                corner[2] * Height - corner[0], corner[2] * Height + corner[0],
                corner[2] * Width - corner[1], corner[2] * Width + corner[1], corner[2] - 0.1};
            for (std::size_t side = 0; side < hides.size(); ++side) {
                hides[side] = hides[side] && inside[side] < 0.0;
            }
        }
        if (std::ranges::find(hides, true) != hides.end()) {
            continue;
        }
        if (Sun::Shape* const shape = sun.FindShape(box.key); shape == nullptr) {
            Sun::Shape& made = sun.AddShape(box.key);
            for (std::size_t i = 0; i < made.points.size(); ++i) {
                made.points[i] = box.Corner(i % 8);
            }
            made.step = 1.0f;
            made.is_round = box.is_round;
        }
        Sun::Object object{.key = box.key, .vertices = box.vertices, .depth = {-1.0, 0.1}};
        const auto to_picture = [](const Vector& there) {
            return Vector{there[0] / Height, there[1] / Width, there[2]};
        };
        for (std::size_t axis = 0; axis < 3; ++axis) {
            object.to_picture.axes[axis] = to_picture(to_view.axes[axis]);
        }
        object.to_picture.origin = to_picture(to_view.origin);
        objects.push_back(object);
    }
    return objects;
}

/// The ground and seven boxes on it, one of them round
std::vector<Box> SmallPlace() {
    std::vector<Box> boxes{
        PutDown(1, {0, -1, 0}, {60, 1, 60}, 0, 600),  PutDown(2, {-6, 0, -8}, {5, 4, 5}, 30, 300),
        PutDown(3, {7, 0, -12}, {4, 6, 4}, -50, 300), PutDown(4, {3, 0, -5}, {1, 1, 1}, 10),
        PutDown(5, {-2, 0, -4}, {1, 2, 1}, 75, 900),  PutDown(6, {12, 0, 3}, {3, 3, 8}, 0, 200),
        PutDown(7, {-11, 0, 4}, {2, 7, 2}, 45, 200),  PutDown(8, {1, 0, -20}, {9, 5, 3}, 90, 200),
    };
    boxes[4].is_round = true;
    return boxes;
}

/// Three ways to come into the small place, each of which goes on for a while
Camera Walk(int way, int picture) {
    const double t = picture / 30.0;
    switch (way) {
    case 0:
        return {{0, 3, 12 - 4 * t}, 0, 15};
    case 1:
        return {{14 - 2 * t, 4, 9}, -50 - 10 * t, 20};
    default:
        return {{-3 + t, 2.5, -30 + 3 * t}, 170 + 8 * t, 12};
    }
}

/// Of a sun, from what the shader gets: its direction clockwise from the north, and its height
struct Stand {
    double direction;
    double height;
    double low; ///< What the shader is told about a sun that is lower than usual
    double round_reach;
};

Stand StandOf(const Sun::View& view, const Camera& camera) {
    const Affine to_view = camera.View();
    const auto& row = view.from_view[2];
    const Vector seen{-row[0], -row[1], -row[2]};
    const double length = std::sqrt(Dot(seen, seen));
    Vector way{};
    for (std::size_t axis = 0; axis < 3; ++axis) {
        way[axis] = Dot(to_view.axes[axis], seen) / length;
    }
    return {std::atan2(way[0], -way[2]) / Degree, std::asin(way[1]) / Degree, view.low,
            view.round_reach};
}

/// How many degrees there are between two directions
double Between(double a, double b) {
    return std::abs(std::remainder(a - b, 360.0));
}

/// What the shader gets at the end of a way, which begins with the first picture of the place
template <typename Way>
std::optional<Stand> GoThrough(const std::vector<Box>& boxes, const Way& way,
                               const SunAngles& angles, int pictures = 45) {
    Sun sun;
    std::optional<Stand> stand;
    for (int picture = 0; picture < pictures; ++picture) {
        const Camera camera = way(picture);
        const auto view = sun.Find(Draw(sun, boxes, camera), 1, 2, 1.0f, angles);
        REQUIRE(view);
        stand = StandOf(*view, camera);
    }
    return stand;
}

} // Anonymous namespace

TEST_CASE("Without the sliders the sun stands where it always stood", "[fusion]") {
    // What 0.2.0 gave for the last of 45 pictures on each way: the row that says how far a point is
    // from the sun, and how far shadows reach
    struct Known {
        std::array<float, 4> away;
        float reach;
        float round_reach;
    };
    const std::array known{
        Known{{-0.0118394708f, -0.00811534841f, 0.00807332527f, 0.339805931f}, 6.4f, 6.95028257f},
        Known{{-0.00798908435f, -0.00610294845f, 0.00471987016f, 0.362651497f},
              7.61092567f,
              7.96330118f},
        Known{{-0.0084309876f, -0.00493779266f, 0.00633576466f, 0.316421092f},
              9.05096722f,
              9.05096722f},
    };
    const auto place = SmallPlace();
    for (int way = 0; way < 3; ++way) {
        INFO("way " << way);
        const float wider = way == 1 ? 1.4f : 1.0f;
        Sun sun;
        Sun moved_back;
        std::optional<Sun::View> view;
        for (int picture = 0; picture < 45; ++picture) {
            const Camera camera = Walk(way, picture);
            view = sun.Find(Draw(sun, place, camera), 1, 2, wider);
            // Somebody turns this one for a while.
            const bool is_moved = picture >= 10 && picture < 20;
            const SunAngles angles{.direction = is_moved ? 120.0 : 0.0};
            const auto same = moved_back.Find(Draw(moved_back, place, camera), 1, 2, wider, angles);
            REQUIRE(view);
            REQUIRE(same);
            if (is_moved) {
                REQUIRE(same->from_view != view->from_view);
                continue;
            }
            // Before and after that, it is the same to the last bit.
            REQUIRE(same->from_view == view->from_view);
            REQUIRE(same->from_picture == view->from_picture);
            REQUIRE(same->reach == view->reach);
            REQUIRE(same->round_reach == view->round_reach);
            REQUIRE(view->low == 0.0f);
        }
        // Not to the last bit, as each library has its own mathematics.
        const Known& before = known[static_cast<std::size_t>(way)];
        for (std::size_t i = 0; i < before.away.size(); ++i) {
            CHECK(std::abs(view->from_view[2][i] - before.away[i]) < 1.0e-5f);
        }
        CHECK(std::abs(view->reach - before.reach) < 1.0e-4f);
        CHECK(std::abs(view->round_reach - before.round_reach) < 1.0e-4f);
    }
}

TEST_CASE("The sun goes where the sliders say", "[fusion]") {
    const auto place = SmallPlace();
    const auto way = [](int picture) { return Walk(0, picture); };
    const Stand usual = *GoThrough(place, way, {});
    CHECK(std::abs(usual.height - 55.2) < 0.1);

    // The ground's own x axis points to the east, and the directions go on from there clockwise.
    for (const double direction : {1.0, 90.0, 180.0, 270.0, 359.0, 360.0}) {
        INFO("direction " << direction);
        const Stand stand = *GoThrough(place, way, {.direction = direction});
        CHECK(Between(stand.direction, 90.0 + direction) < 0.1);
        CHECK(std::abs(stand.height - usual.height) < 0.01);
    }
    // It never gets so low that all is dark, nor straight above.
    for (const auto& [height, expected] : {std::pair{-40.0, 15.2}, std::pair{-10.0, 45.2},
                                           std::pair{20.0, 75.2}, std::pair{30.0, 85.0}}) {
        INFO("height " << height);
        const Stand stand = *GoThrough(place, way, {.height = height});
        CHECK(Between(stand.direction, usual.direction) < 0.1);
        CHECK(std::abs(stand.height - expected) < 0.1);
        const double low = height < 0 ? std::sin(expected * Degree) : 0;
        CHECK(std::abs(stand.low - low) < 0.002);
        // The person's shadow gets longer or shorter.
        CHECK((height < 0 ? stand.round_reach > usual.round_reach * 1.05
                          : stand.round_reach < usual.round_reach));
    }
    const Stand both = *GoThrough(place, way, {.direction = 200.0, .height = -30.0});
    CHECK(Between(both.direction, 290.0) < 0.1);
    CHECK(std::abs(both.height - 25.2) < 0.1);
}

TEST_CASE("The sun stays where it is while the camera moves", "[fusion]") {
    const auto place = SmallPlace();
    for (const SunAngles& angles : {SunAngles{}, SunAngles{120.0, -20.0}}) {
        for (int way = 0; way < 3; ++way) {
            INFO("direction " << angles.direction << ", way " << way);
            Sun sun;
            std::optional<Stand> first;
            for (int picture = 0; picture < 150; ++picture) {
                const Camera camera = Walk(way, picture);
                const auto view = sun.Find(Draw(sun, place, camera), 1, 2, 1.0f, angles);
                REQUIRE(view);
                const Stand now = StandOf(*view, camera);
                first = first.value_or(now);
                REQUIRE(Between(now.direction, first->direction) < 0.1);
                REQUIRE(std::abs(now.height - first->height) < 0.1);
            }
        }
    }
}

namespace {

/// Made-up places in which most is built in one direction, and where that is
struct Kind {
    const char* name;
    std::vector<Box> (*make)(Random& random);
    double size;
    double north; ///< Of the axis where the directions begin
};

void AddThings(std::vector<Box>& boxes, Random& random, int count, double reach, double smallest,
               double largest) {
    for (int i = 0; i < count; ++i) {
        const Vector middle{random.Between(-reach, reach), 0, random.Between(-reach, reach)};
        const Vector size{random.Between(smallest, largest), random.Between(smallest, largest),
                          random.Between(smallest, largest)};
        const double turn = random.Between(0, 360);
        const auto vertices = static_cast<u32>(random.Between(36, 1500));
        boxes.push_back(PutDown(1000 + static_cast<u64>(i), middle, size, turn, vertices));
    }
}

const std::array Kinds{
    Kind{"a large ground with 40 things on it",
         [](Random& random) {
             std::vector<Box> boxes{PutDown(1, {0, -1, 0}, {200, 1, 200}, 0, 900)};
             AddThings(boxes, random, 40, 60, 1, 8);
             return boxes;
         },
         60, 90},
    Kind{"a town whose streets are turned, and half of the houses as they like",
         [](Random& random) {
             std::vector<Box> boxes{PutDown(1, {0, -1, 0}, {120, 1, 120}, 17, 900)};
             for (u64 i = 0; i < 30; ++i) {
                 const Vector middle{random.Between(-50, 50), 0, random.Between(-50, 50)};
                 const double turn = i % 2 ? 17 : random.Between(0, 360);
                 boxes.push_back(PutDown(100 + i, middle, {8, 6, 8}, turn, 500));
             }
             AddThings(boxes, random, 30, 50, 1, 3);
             return boxes;
         },
         45, 107},
    Kind{"a floor of tiles, of which half are turned by quarters",
         [](Random& random) {
             std::vector<Box> boxes;
             for (u64 i = 0; i < 64; ++i) {
                 const Vector middle{static_cast<double>(i % 8) * 10 - 35, -1,
                                     static_cast<double>(i / 8) * 10 - 35};
                 const double turn = i % 2 ? 0 : 90 * static_cast<double>(i / 2 % 4);
                 boxes.push_back(PutDown(1 + i, middle, {10, 1, 10}, turn, 200));
             }
             AddThings(boxes, random, 40, 30, 1, 6);
             return boxes;
         },
         30, 90},
    Kind{"a room with four sides of its own",
         [](Random& random) {
             std::vector<Box> boxes{PutDown(1, {0, -0.2, 0}, {10, 0.2, 8}, 0, 900),
                                    PutDown(2, {0, 0, -4}, {10, 4, 0.2}, 0, 900),
                                    PutDown(3, {5, 0, 0}, {8, 4, 0.2}, 90, 900),
                                    PutDown(4, {-5, 0, 0}, {8, 4, 0.2}, -90, 900)};
             AddThings(boxes, random, 25, 4, 0.3, 1.5);
             return boxes;
         },
         4, 90},
    Kind{"a valley of one piece",
         [](Random& random) {
             std::vector<Box> boxes{PutDown(1, {0, -10, 0}, {150, 40, 150}, 0, 3000)};
             AddThings(boxes, random, 60, 60, 1, 8);
             return boxes;
         },
         60, 90},
};

} // Anonymous namespace

TEST_CASE("A direction is the same, wherever somebody comes in", "[fusion]") {
    constexpr double Direction = 50.0;
    for (const Kind& kind : Kinds) {
        INFO(kind.name);
        int all = 0;
        int right = 0;
        int right_at_once = 0;
        std::vector<double> automatic;
        for (u32 seed = 0; seed < 4; ++seed) {
            Random random{seed};
            const auto boxes = kind.make(random);
            for (int entry = 0; entry < 12; ++entry) {
                const Camera start{{random.Between(-0.8, 0.8) * kind.size,
                                    kind.size > 10 ? random.Between(2, 12) : 1.6,
                                    random.Between(-0.8, 0.8) * kind.size},
                                   random.Between(0, 360),
                                   random.Between(0, 35)};
                const double spin = random.Between(-50, 50);
                Sun sun;
                Sun as_always;
                std::optional<Stand> first;
                std::optional<Stand> last;
                for (int picture = 0; picture < 40; ++picture) {
                    Camera camera = start;
                    camera.turn += spin * picture / 30.0;
                    auto seen = boxes;
                    // Somebody in front of the camera who looks as it does, and a sky that goes
                    // with it and turns by itself
                    const double side = std::sin(camera.turn * Degree);
                    const double ahead = -std::cos(camera.turn * Degree);
                    for (u64 part = 0; part < 6; ++part) {
                        const double far = kind.size > 10 ? 5 : 2;
                        seen.push_back(
                            PutDown(5000 + part,
                                    {camera.at[0] + side * far, 0.3 * static_cast<double>(part),
                                     camera.at[2] + ahead * far},
                                    {0.4, 0.4, 0.3}, camera.turn, 300));
                    }
                    seen.push_back(PutDown(6000, {camera.at[0], -200, camera.at[2]},
                                           {500, 400, 500}, 40.0 * entry + 0.05 * picture, 200));
                    if (const auto view = sun.Find(Draw(sun, seen, camera), 1, 2, 1.0f,
                                                   {.direction = Direction})) {
                        last = StandOf(*view, camera);
                        first = first.value_or(*last);
                    }
                    if (picture == 0) {
                        if (const auto view =
                                as_always.Find(Draw(as_always, seen, camera), 1, 2, 1.0f)) {
                            automatic.push_back(StandOf(*view, camera).direction);
                        }
                    }
                }
                if (!last) {
                    continue; // Hardly anything is in the picture.
                }
                ++all;
                const auto is_right = [&](const Stand& stand) {
                    return Between(stand.direction, kind.north + Direction) < 3.0;
                };
                right_at_once += is_right(*first) ? 1 : 0;
                right += is_right(*last) ? 1 : 0;
            }
        }
        INFO(right << " of " << all << ", in the first picture " << right_at_once);
        CHECK(all >= 45);
        CHECK(right * 100 >= all * 90);
        CHECK(right_at_once * 100 >= all * 90);
        // Without a direction it goes by the camera, which looks another way each time.
        const auto alike = std::ranges::count_if(
            automatic, [&](double other) { return Between(other, automatic.front()) < 3.0; });
        CHECK(alike * 5 < static_cast<std::ptrdiff_t>(automatic.size()));
    }
}
