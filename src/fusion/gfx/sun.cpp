// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <tuple>
#include <utility>
#include "common/settings.h"
#include "fusion/gfx/sun.h"

namespace Fusion {

namespace {

Vector Add(const Vector& a, const Vector& b, double factor = 1.0) {
    return {a[0] + b[0] * factor, a[1] + b[1] * factor, a[2] + b[2] * factor};
}

Vector Scale(const Vector& a, double factor) {
    return {a[0] * factor, a[1] * factor, a[2] * factor};
}

double Dot(const Vector& a, const Vector& b) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

Vector Cross(const Vector& a, const Vector& b) {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}

double Length(const Vector& a) {
    return std::sqrt(Dot(a, a));
}

Vector Normalize(const Vector& a) {
    return Scale(a, 1.0 / Length(a));
}

/// Turns a direction without moving it.
Vector Turn(const Affine& way, const Vector& direction) {
    return {
        way.axes[0][0] * direction[0] + way.axes[1][0] * direction[1] +
            way.axes[2][0] * direction[2],
        way.axes[0][1] * direction[0] + way.axes[1][1] * direction[1] +
            way.axes[2][1] * direction[2],
        way.axes[0][2] * direction[0] + way.axes[1][2] * direction[1] +
            way.axes[2][2] * direction[2],
    };
}

/// How far apart two ways bring what is around a point, up to a distance of `size` from it, as a
/// part of that distance
double Difference(const Affine& a, const Affine& b, const Vector& point, double size) {
    const Vector off = Scale(Add(a * point, b * point, -1.0), 1.0 / size);
    double most = 0.0;
    for (std::size_t i = 0; i < 3; ++i) {
        most = std::max(most, std::abs(off[i]));
        for (std::size_t j = 0; j < 3; ++j) {
            most = std::max(most, std::abs(off[j] + a.axes[i][j] - b.axes[i][j]));
        }
    }
    return most;
}

/// The point in the world that a camera sees in front of it at a distance. Far from the world's
/// origin, small errors of a camera's axes would count too much there.
Vector PointAhead(const Affine& camera, double distance) {
    const auto view_to_world = camera.Inverse();
    return view_to_world ? *view_to_world * Vector{0.0, 0.0, distance} : Vector{};
}

/// Whether two cameras look nearly the same way, up to about 15 degrees.
bool IsAlike(const Affine& a, const Affine& b) {
    double sum = 0.0;
    for (std::size_t i = 0; i < 3; ++i) {
        sum += Dot(a.axes[i], b.axes[i]);
    }
    return sum > 1.0 + 2.0 * 0.966;
}

/// Ways that differ by less are the same.
constexpr double Same = 0.01;

constexpr double Degree = std::numbers::pi / 180.0;

/// Whether a way only turns and moves things, as a camera does.
bool IsRigid(const Affine& way) {
    for (std::size_t i = 0; i < 3; ++i) {
        for (std::size_t j = i; j < 3; ++j) {
            if (!(std::abs(Dot(way.axes[i], way.axes[j]) - (i == j ? 1.0 : 0.0)) < 0.02)) {
                return false;
            }
        }
    }
    return true;
}

/// Makes a way that is nearly rigid so.
void MakeRigid(Affine& way) {
    for (int turn = 0; turn < 4; ++turn) {
        const auto& [a, b, c] = way.axes;
        const std::array<Vector, 3> across{Cross(b, c), Cross(c, a), Cross(a, b)};
        const double volume = Dot(a, across[0]);
        for (std::size_t i = 0; i < 3; ++i) {
            way.axes[i] = Scale(Add(way.axes[i], across[i], 1.0 / volume), 0.5);
        }
    }
}

/// The camera's picture stands on its side, so x is up in it. Cameras do not lean to a side.
bool CanBeUp(const Vector& axis) {
    return std::abs(axis[1]) < 0.1 && axis[0] > -0.05 && (axis[0] > 0.2 || axis[2] < -0.9);
}

/// The value that a part of the weight lies below
double Percentile(const std::vector<std::pair<double, double>>& sorted, double part) {
    double all = 0.0;
    for (const auto& [value, weight] : sorted) {
        all += weight;
    }
    double passed = 0.0;
    for (const auto& [value, weight] : sorted) {
        passed += weight;
        if (passed >= all * part) {
            return value;
        }
    }
    return sorted.back().first;
}

} // namespace

Vector Affine::operator*(const Vector& point) const {
    return Add(Turn(*this, point), origin);
}

Affine Affine::operator*(const Affine& other) const {
    Affine result;
    for (std::size_t i = 0; i < 3; ++i) {
        result.axes[i] = Turn(*this, other.axes[i]);
    }
    result.origin = *this * other.origin;
    return result;
}

std::optional<Affine> Affine::Inverse() const {
    const std::array<Vector, 3> rows{Cross(axes[1], axes[2]), Cross(axes[2], axes[0]),
                                     Cross(axes[0], axes[1])};
    const double volume = Dot(axes[0], rows[0]);
    const double size = Length(axes[0]) * Length(axes[1]) * Length(axes[2]);
    if (!(std::abs(volume) > 0.001 * size) || !std::isfinite(Dot(origin, origin))) {
        return std::nullopt;
    }
    Affine result;
    for (std::size_t i = 0; i < 3; ++i) {
        for (std::size_t j = 0; j < 3; ++j) {
            result.axes[j][i] = rows[i][j] / volume;
        }
    }
    result.origin = Turn(result, Scale(origin, -1.0));
    return result;
}

Sun::Shape* Sun::FindShape(u64 key) {
    const auto it = shapes.find(key);
    if (it == shapes.end()) {
        return nullptr;
    }
    it->second.seen = picture;
    return &it->second;
}

Sun::Shape& Sun::AddShape(u64 key) {
    Shape& shape = shapes[key];
    shape = {.seen = picture};
    return shape;
}

std::optional<Sun::View> Sun::Find(const std::vector<Object>& objects, u32 target, u32 corner,
                                   float wider, const SunAngles& angles) {
    ++picture;
    constexpr std::size_t MostShapes = 16384;
    if (shapes.size() > MostShapes) {
        std::erase_if(shapes,
                      [this](const auto& entry) { return entry.second.seen + 60 < picture; });
    }
    // One thing alone may as well be what moves.
    const auto lens = FindLens(objects);
    const auto things = lens ? FindThings(objects, *lens) : std::vector<Thing>{};
    if (things.size() < 2) {
        return std::nullopt;
    }

    // Other scenes may be drawn in between, and games take turns with their buffers.
    constexpr u64 Recently = 24;
    std::erase_if(lasts, [this](const Last& last) { return last.seen + Recently < picture; });
    const auto find_last = [&](const World& world) {
        const auto last = std::ranges::find_if(lasts, [&](const Last& other) {
            return other.target == target && other.corner == corner && other.world == world.number;
        });
        return last != lasts.end() ? &*last : nullptr;
    };
    struct Candidate {
        World* world;
        Guess camera;
        u64 last_seen; ///< When this scene was there, or 0
    };
    std::vector<Candidate> candidates;
    for (World& other : worlds) {
        const Last* const last = find_last(other);
        const auto guess = FindCamera(other, things, last != nullptr ? &last->camera : nullptr);
        if (!guess) {
            continue;
        }
        double all = 0.0;
        double unknown = 0.0;
        for (const Thing& thing : things) {
            all += thing.weight;
            unknown += other.known.contains(thing.key) ? 0.0 : thing.weight;
        }
        if (guess->weight >= 0.3 * (guess->weight + unknown) && guess->weight >= 0.02 * all) {
            candidates.push_back({&other, *guess, last != nullptr ? last->seen : 0});
        }
    }
    World* world = nullptr;
    Guess camera;
    if (!candidates.empty()) {
        // Two worlds may know the same place. Each has its own sun, so the scene stays in the one
        // where it was until another is much better.
        // A scene that is new goes to the world where the others are.
        const World* const last =
            std::ranges::max_element(candidates, {}, [](const Candidate& candidate) {
                return std::tuple{candidate.last_seen, candidate.world->seen};
            })->world;
        const auto best = std::ranges::max_element(candidates, {}, [&](const Candidate& candidate) {
            return candidate.camera.weight * (candidate.world == last ? 1.5 : 1.0);
        });
        world = best->world;
        camera = best->camera;
    }
    if (world == nullptr) {
        // This is a new place. Its world is what the camera sees now.
        constexpr std::size_t MostWorlds = 4;
        if (worlds.size() < MostWorlds) {
            world = &worlds.emplace_back();
        } else {
            world = &*std::ranges::min_element(worlds, {}, &World::seen);
            *world = {};
        }
        world->number = picture;
        camera.camera = {{{{1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}, {0.0, 0.0, 1.0}}}, {}};
    }
    world->seen = picture;
    ++world->pictures;
    Last* last = find_last(*world);
    if (last == nullptr) {
        last =
            &lasts.emplace_back(Last{.target = target, .corner = corner, .world = world->number});
    }
    last->seen = picture;
    last->camera = camera.camera;
    Remember(*world, things, camera.camera);
    FindUp(*world, things, camera.camera);
    const auto view_to_world = camera.camera.Inverse();
    if (!world->up || !view_to_world) {
        return std::nullopt;
    }

    // The sun stays exactly where it is, down to the last bit, unless the player has moved it.
    const Vector to_sun =
        angles.direction != 0.0 || angles.height != 0.0 ? MoveSun(*world, angles) : world->to_sun;
    const double steepness = Dot(to_sun, *world->up);
    const double longer = angles.height != 0.0 ? Dot(world->to_sun, *world->up) / steepness : 1.0;

    // The sun's picture has to hold all that is seen up to the farthest thing.
    const double farthest = FindRange(*world, things, *lens, corner, wider);
    if (farthest <= 0.0) {
        return std::nullopt;
    }
    const auto& [height, width, height_middle, width_middle, slope, base] = *lens;
    const Vector ahead{-height_middle * height, -width_middle * width, 1.0};
    const double side = std::hypot(height, width * wider);
    const double center_distance = std::min(farthest * (1.0 + side * side) / 2.0, farthest);
    const double behind = 1.0 - center_distance / farthest;
    const double needed = Length({height + std::abs(ahead[0]) * behind,
                                  width * wider + std::abs(ahead[1]) * behind, behind}) *
                          farthest;
    // It stays the same until it is off, as each change moves the edges of shadows a little.
    Range& range = *std::ranges::find(world->ranges, corner, &Range::corner);
    if (!(range.radius > needed && range.radius < needed * 1.05)) {
        range.radius = needed * 1.03;
    }
    const double radius = range.radius;
    const double reach = farthest * 0.2;
    // This one changes slowly, as things move in and out of the picture.
    const double round_reach = FindRoundReach(things, *lens, wider, farthest, longer);
    range.round_reach =
        range.round_reach == 0.0
            ? round_reach
            : std::clamp(std::lerp(range.round_reach, round_reach, 0.1), reach, farthest * 0.6);

    const Vector up_or_so =
        std::abs(Dot(to_sun, *world->up)) > 0.99
            ? Normalize(Cross(*world->up, std::abs((*world->up)[0]) < 0.7 ? Vector{1.0, 0.0, 0.0}
                                                                          : Vector{0.0, 1.0, 0.0}))
            : *world->up;
    const Vector away = Scale(to_sun, -1.0);
    const Vector across = Normalize(Cross(up_or_so, away));
    const Vector along = Cross(away, across);

    // The sun's picture moves by whole pixels, or the edges of shadows would crawl.
    const Vector center = *view_to_world * Scale(ahead, center_distance);
    const double pixel =
        2.0 * radius / MapSizes[Settings::values.lighter_effects.GetValue() ? 1 : 0];
    const auto snap = [pixel](double value) { return std::floor(value / pixel) * pixel; };
    const std::array<Vector, 3> directions{across, along, away};
    const std::array<double, 3> places{snap(Dot(across, center)), snap(Dot(along, center)),
                                       Dot(away, center) - radius - reach};
    const std::array<double, 3> sizes{radius, radius, 2.0 * radius + reach};

    View view{
        .lens = {static_cast<float>(height), static_cast<float>(width * wider),
                 static_cast<float>(height_middle), static_cast<float>(width_middle / wider)},
        .reach = static_cast<float>(reach),
        .round_reach = static_cast<float>(range.round_reach),
        .low = longer > 1.0 ? static_cast<float>(steepness) : 0.0f,
        .depth = {slope, base},
    };
    for (std::size_t row = 0; row < 3; ++row) {
        // From the camera to the world, and from there to the sun's picture
        std::array<double, 4> values{};
        for (std::size_t i = 0; i < 3; ++i) {
            values[i] = Dot(directions[row], view_to_world->axes[i]) / sizes[row];
        }
        values[3] = (Dot(directions[row], view_to_world->origin) - places[row]) / sizes[row];
        const std::array<double, 4> of_picture{values[0] * height, values[1] * width,
                                               values[2] - values[0] * height * height_middle -
                                                   values[1] * width * width_middle,
                                               values[3]};
        for (std::size_t i = 0; i < 4; ++i) {
            view.from_view[row][i] = static_cast<float>(values[i]);
            view.from_picture[row][i] = static_cast<float>(of_picture[i]);
        }
    }
    return view;
}

std::optional<Sun::Lens> Sun::FindLens(const std::vector<Object>& objects) {
    struct Group {
        std::vector<Lens> all;
        double weight = 0.0;
    };
    constexpr std::size_t MostGroups = 16;
    std::vector<Group> groups;
    for (const Object& object : objects) {
        // How x, y and w change along the axes tells it, unless the thing is stretched.
        const auto product = [&](std::size_t a, std::size_t b) {
            double sum = 0.0;
            for (const Vector& axis : object.to_picture.axes) {
                sum += axis[a] * axis[b];
            }
            return sum;
        };
        const double away = product(2, 2);
        const double up_away = product(0, 2) / away;
        const double side_away = product(1, 2) / away;
        const double up = product(0, 0) - up_away * up_away * away;
        const double side = product(1, 1) - side_away * side_away * away;
        const double both = product(0, 1) - up_away * side_away * away;
        const Lens lens{std::sqrt(away / up), std::sqrt(away / side), up_away, side_away,
                        object.depth[0],      object.depth[1]};
        const auto is_size = [](double value) { return value > 0.05 && value < 3.0; };
        const auto is_middle = [](double value) { return std::abs(value) < 4.0; };
        if (!is_size(lens[0]) || !is_size(lens[1]) || !is_middle(lens[2]) || !is_middle(lens[3]) ||
            !(both * both < 0.0009 * up * side)) {
            continue;
        }
        const auto same = std::ranges::find_if(groups, [&](const Group& group) {
            const Lens& other = group.all.front();
            return std::abs(other[0] - lens[0]) < 0.02 * lens[0] &&
                   std::abs(other[1] - lens[1]) < 0.02 * lens[1] &&
                   std::abs(other[2] - lens[2]) < 0.03 && std::abs(other[3] - lens[3]) < 0.03;
        });
        if (same == groups.end() && groups.size() == MostGroups) {
            continue;
        }
        Group& group = same != groups.end() ? *same : groups.emplace_back();
        group.all.push_back(lens);
        group.weight += std::sqrt(static_cast<double>(object.vertices));
    }
    if (groups.empty()) {
        return std::nullopt;
    }
    // What is far away gives numbers that are less exact, but the one in the middle is good.
    std::vector<Lens>& best = std::ranges::max_element(groups, {}, &Group::weight)->all;
    const auto half = best.begin() + static_cast<std::ptrdiff_t>(best.size() / 2);
    Lens result;
    for (std::size_t i = 0; i < result.size(); ++i) {
        std::ranges::nth_element(best, half, {}, [i](const Lens& lens) { return lens[i]; });
        result[i] = (*half)[i];
    }
    return result;
}

std::vector<Sun::Thing> Sun::FindThings(const std::vector<Object>& objects, const Lens& lens) {
    std::vector<Thing> things;
    things.reserve(objects.size());
    std::vector<double> distances;
    distances.reserve(objects.size() * 4);
    const auto to_view = [&](const Vector& point) {
        return Vector{(point[0] - lens[2] * point[2]) * lens[0],
                      (point[1] - lens[3] * point[2]) * lens[1], point[2]};
    };
    for (const Object& object : objects) {
        const auto shape = shapes.find(object.key);
        if (shape == shapes.end()) {
            continue;
        }
        Thing thing{
            .key = object.key,
            .vertices = std::sqrt(static_cast<double>(object.vertices)),
            .shape = &shape->second,
        };
        for (std::size_t i = 0; i < 3; ++i) {
            thing.to_view.axes[i] = to_view(object.to_picture.axes[i]);
        }
        thing.to_view.origin = to_view(object.to_picture.origin);
        if (!thing.to_view.Inverse()) {
            continue;
        }
        Vector least{INFINITY, INFINITY, INFINITY};
        Vector most{-INFINITY, -INFINITY, -INFINITY};
        for (std::size_t i = 0; i < thing.shape->points.size(); ++i) {
            const Vector place = thing.to_view * thing.shape->points[i];
            for (std::size_t j = 0; j < 3; ++j) {
                least[j] = std::min(least[j], place[j]);
                most[j] = std::max(most[j], place[j]);
            }
            if (i % 4 == 0) {
                distances.push_back(std::abs(place[2]));
            }
        }
        thing.size = Length(Add(most, least, -1.0)) / 2.0;
        things.push_back(thing);
    }
    if (things.empty()) {
        return things;
    }
    const auto half = distances.begin() + static_cast<std::ptrdiff_t>(distances.size() / 2);
    std::ranges::nth_element(distances, half);
    middle = std::max(*half, 1.0e-6);
    // Small things tell less, and move more often. The ground may be large with few vertices.
    for (Thing& thing : things) {
        thing.weight = thing.vertices * std::clamp(thing.size / middle, 0.15, 2.0);
    }
    std::ranges::stable_sort(things, std::ranges::greater{}, &Thing::weight);
    constexpr std::size_t MostThings = 512;
    things.resize(std::min(things.size(), MostThings));
    return things;
}

std::optional<Sun::Guess> Sun::FindCamera(const World& world, const std::vector<Thing>& things,
                                          const Affine* last) const {
    const auto trust_of = [](const Place& place) {
        return 1.0 + static_cast<double>(std::min(place.trust, 7u));
    };
    struct Known {
        const Thing* thing;
        const std::vector<Place>* places;
        double weight;
    };
    std::vector<Known> known;
    for (const Thing& thing : things) {
        if (const auto it = world.known.find(thing.key); it != world.known.end()) {
            double trust = 0.0;
            for (const Place& place : it->second) {
                trust = std::max(trust, trust_of(place));
            }
            known.push_back({&thing, &it->second, thing.weight * trust});
        }
    }
    std::ranges::stable_sort(known, std::ranges::greater{}, &Known::weight);

    // Each thing tells where the camera is if the thing still stands where it stood.
    constexpr std::size_t MostAsked = 40;
    std::vector<Guess> guesses;
    double left = 0.0;
    for (std::size_t i = 0; i < std::min(known.size(), MostAsked); ++i) {
        for (const Place& place : *known[i].places) {
            const Guess guess{known[i].thing->to_view * place.from_world,
                              known[i].thing->weight * trust_of(place)};
            if (IsRigid(guess.camera)) {
                guesses.push_back(guess);
                left += guess.weight;
            }
        }
    }
    std::ranges::stable_sort(guesses, std::ranges::greater{}, &Guess::weight);
    // Where many things of the same shape stand around, a camera that is turned from one to the
    // next fits as well. The right one looks nearly where the last one looked.
    std::optional<Guess> alike;
    constexpr std::size_t MostGroups = 4;
    std::vector<Guess> groups;
    std::vector<bool> is_taken(guesses.size());
    for (std::size_t i = 0; i < guesses.size(); ++i) {
        if (is_taken[i]) {
            continue;
        }
        if (groups.size() == MostGroups && left <= groups.back().weight) {
            break;
        }
        Guess group{guesses[i].camera, 0.0};
        const Vector ahead = PointAhead(group.camera, middle);
        for (std::size_t j = 0; j < guesses.size(); ++j) {
            if (Difference(guesses[j].camera, group.camera, ahead, middle) < Same) {
                group.weight += guesses[j].weight;
                left -= is_taken[j] ? 0.0 : guesses[j].weight;
                is_taken[j] = true;
            }
        }
        if (last != nullptr && IsAlike(group.camera, *last) &&
            (!alike || group.weight > alike->weight)) {
            alike = group;
        }
        const auto place =
            std::ranges::upper_bound(groups, group.weight, std::ranges::greater{}, &Guess::weight);
        groups.insert(place, group);
        groups.resize(std::min(groups.size(), MostGroups));
    }
    if (alike) {
        // It may not be among them any longer. If it is, asking about it twice does no harm.
        groups.push_back(*alike);
    }

    // Now all of them are asked about the best guesses.
    struct Asked {
        Guess camera;
        Vector ahead{};
        double votes = 0.0;
        double clear_votes = 0.0; ///< Those of things that fit in many places count less.
        std::vector<Guess> voters;
    };
    std::optional<Asked> best;
    std::optional<Asked> best_alike;
    for (const Guess& group : groups) {
        Asked asked{.camera = {group.camera, 0.0}, .ahead = PointAhead(group.camera, middle)};
        for (const Known& entry : known) {
            const Place* nearest = nullptr;
            Affine nearest_camera;
            double least = Same;
            for (const Place& place : *entry.places) {
                const Affine camera = entry.thing->to_view * place.from_world;
                const double off = Difference(camera, group.camera, asked.ahead, middle);
                if (off < least) {
                    least = off;
                    nearest = &place;
                    nearest_camera = camera;
                }
            }
            if (nearest != nullptr) {
                const double votes = entry.thing->weight * trust_of(*nearest);
                asked.votes += votes;
                asked.clear_votes += votes / static_cast<double>(entry.places->size());
                asked.camera.weight += entry.thing->weight;
                asked.voters.push_back({nearest_camera, votes});
            }
        }
        if (last != nullptr && IsAlike(group.camera, *last) &&
            asked.votes > (best_alike ? best_alike->votes : 0.0)) {
            best_alike = asked;
        }
        if (asked.votes > (best ? best->votes : 0.0)) {
            best = std::move(asked);
        }
    }
    if (!best) {
        return std::nullopt;
    }
    if (best_alike && best_alike->clear_votes > 0.5 * best->clear_votes) {
        best = std::move(best_alike);
    }

    // Some of them move slowly. Those that stand still agree far better than the others.
    constexpr double Exact = 0.0015;
    constexpr std::size_t MostVoters = 48;
    std::vector<Guess>& voters = best->voters;
    std::ranges::stable_sort(voters, std::ranges::greater{}, &Guess::weight);
    voters.resize(std::min(voters.size(), MostVoters));
    double most = 0.0;
    Affine camera;
    for (const Guess& center : voters) {
        Affine sum;
        double weight = 0.0;
        for (const Guess& voter : voters) {
            if (Difference(voter.camera, center.camera, best->ahead, middle) < Exact) {
                for (std::size_t i = 0; i < 3; ++i) {
                    sum.axes[i] = Add(sum.axes[i], voter.camera.axes[i], voter.weight);
                }
                sum.origin = Add(sum.origin, voter.camera.origin, voter.weight);
                weight += voter.weight;
            }
        }
        if (weight > most * 1.0001) {
            most = weight;
            for (std::size_t i = 0; i < 3; ++i) {
                camera.axes[i] = Scale(sum.axes[i], 1.0 / weight);
            }
            camera.origin = Scale(sum.origin, 1.0 / weight);
        }
    }
    // What is seen stays where it is.
    const Vector seen = camera * best->ahead;
    MakeRigid(camera);
    camera.origin = Add(seen, Turn(camera, best->ahead), -1.0);
    return Guess{camera, best->camera.weight};
}

void Sun::Remember(World& world, const std::vector<Thing>& things, const Affine& camera) {
    constexpr std::size_t MostPlaces = 8;
    const auto view_to_world = camera.Inverse();
    if (!view_to_world) {
        return;
    }
    const Vector ahead = PointAhead(camera, middle);
    for (const Thing& thing : things) {
        std::vector<Place>& places = world.known[thing.key];
        Place* nearest = nullptr;
        double least = Same;
        for (Place& place : places) {
            const double off = Difference(thing.to_view * place.from_world, camera, ahead, middle);
            if (off < least) {
                least = off;
                nearest = &place;
            }
        }
        if (nearest != nullptr) {
            ++nearest->trust;
            nearest->seen = picture;
            continue;
        }
        const auto from_world = (*view_to_world * thing.to_view).Inverse();
        if (!from_world) {
            continue;
        }
        if (places.size() == MostPlaces) {
            // Those that were not seen for a while go first, or new ones would never stay when the
            // camera turns past many things of the same shape.
            constexpr u64 Long = 12;
            places.erase(std::ranges::min_element(places, {}, [this](const Place& place) {
                const bool is_old = place.seen + Long < picture;
                return std::tuple{!is_old, is_old ? 0 : place.trust, place.seen};
            }));
        }
        places.push_back(
            {.from_world = *from_world, .weight = WeightForNorth(thing), .seen = picture});
    }
    constexpr std::size_t MostKnown = 8192;
    if (world.known.size() > MostKnown) {
        std::erase_if(world.known, [this](const auto& entry) {
            return std::ranges::all_of(
                entry.second, [this](const Place& place) { return place.seen != picture; });
        });
    }
}

void Sun::FindUp(World& world, const std::vector<Thing>& things, const Affine& camera) {
    // More of the world may be seen later, but most is known after some pictures.
    if (world.pictures > 30 && world.pictures % 16 != 0) {
        return;
    }
    const auto view_to_world = camera.Inverse();
    if (!view_to_world) {
        return;
    }
    // Models are made with their y axis upwards, rarely with another one, and even more rarely
    // upside down.
    constexpr std::array<double, 3> Likely{0.3, 1.0, 0.6};
    constexpr std::size_t MostThings = 128;
    constexpr std::size_t MostDirections = 24;
    double all = 0.0;
    for (std::size_t i = 0; i < std::min(things.size(), MostThings); ++i) {
        all += things[i].weight;
    }
    for (Direction& direction : world.directions) {
        direction.votes *= 0.95;
    }
    for (std::size_t i = 0; i < std::min(things.size(), MostThings); ++i) {
        for (std::size_t j = 0; j < 6; ++j) {
            const bool is_reverse = j >= 3;
            const Vector axis =
                Scale(Normalize(things[i].to_view.axes[j % 3]), is_reverse ? -1.0 : 1.0);
            // Flat pictures often face the camera, which is not a view from straight above then.
            const bool is_front = j % 3 != 1 && axis[2] < -0.99;
            if (!CanBeUp(axis) || is_front) {
                continue;
            }
            const double votes = things[i].weight / all * Likely[j % 3] * (is_reverse ? 0.3 : 1.0);
            const Vector in_world = Turn(*view_to_world, axis);
            const auto same =
                std::ranges::find_if(world.directions, [&](const Direction& direction) {
                    return Dot(direction.axis, in_world) > 0.9995;
                });
            if (same != world.directions.end()) {
                same->votes += votes;
            } else if (world.directions.size() < MostDirections) {
                world.directions.push_back({in_world, votes});
            } else if (const auto least =
                           std::ranges::min_element(world.directions, {}, &Direction::votes);
                       least->votes < votes) {
                *least = {in_world, votes};
            }
        }
    }
    if (world.directions.empty()) {
        return;
    }
    const auto best = std::ranges::max_element(world.directions, {}, &Direction::votes);
    if (world.up) {
        const auto now = std::ranges::find_if(world.directions, [&](const Direction& direction) {
            return Dot(direction.axis, *world.up) > 0.9995;
        });
        if (now != world.directions.end() && best->votes < now->votes * 1.5) {
            return;
        }
    }
    world.up = Normalize(best->axis);
    // The sun stands behind the camera, to its left. The picture's y axis points there.
    const Vector up = Turn(camera, *world.up);
    const Vector side = Normalize(Cross(Vector{0.0, 1.0, 0.0}, up));
    const Vector left = Cross(up, side);
    const Vector back =
        side[2] < 0.0 || (side[2] == 0.0 && side[0] < 0.0) ? side : Scale(side, -1.0);
    world.to_sun = Normalize(Turn(*view_to_world, Add(Add(up, left, 0.6), back, 0.35)));
}

double Sun::WeightForNorth(const Thing& thing) const {
    // The ground and the walls are larger than people and trees, which turn as they like.
    const double size = std::min(thing.size / middle, 4.0);
    // Something around the camera, which stands in its middle, is mostly a sky that goes with it.
    // That may turn slowly.
    const auto view_to_own = thing.to_view.Inverse();
    std::array<std::pair<double, double>, 3>
        widths{}; // The half of each, and how far off its middle
    for (std::size_t i = 0; view_to_own && i < widths.size(); ++i) {
        const auto [low, high] = std::ranges::minmax(thing.shape->points, {},
                                                     [i](const Vector& point) { return point[i]; });
        const double half = (high[i] - low[i]) / 2.0;
        widths[i] = {half, std::abs(view_to_own->origin[i] - low[i] - half)};
    }
    std::ranges::sort(widths, std::ranges::greater{});
    const auto is_within = [](const std::pair<double, double>& width, double part) {
        return width.second < part * width.first;
    };
    const bool is_sky =
        is_within(widths[0], 0.15) && is_within(widths[1], 0.15) && is_within(widths[2], 1.1);
    return is_sky ? std::min(size * size, 1.0) * 0.3 : size * size;
}

void Sun::FindNorth(World& world) {
    const Vector& up = *world.up;
    if (world.north && std::abs(Dot(*world.north, up)) > 0.001) {
        world.north.reset(); // Another way is upwards now.
    }
    // More is known later, but not every picture has something new.
    if (world.north && world.pictures > 30 && world.pictures % 16 != 0) {
        return;
    }
    // Most of a place is built in one direction: the ground, the walls, the roads. Their own x axis
    // is that of the place. All that was ever seen here counts and not only what is in the picture.
    struct Vote {
        double all = 0.0;
        double most = 0.0;  ///< That of the largest thing
        double angle = 0.0; ///< The one of the largest thing
    };
    const Vector ahead =
        Normalize(Cross(up, std::abs(up[0]) < 0.7 ? Vector{1.0, 0.0, 0.0} : Vector{0.0, 1.0, 0.0}));
    const Vector aside = Cross(up, ahead);
    constexpr int Around = 360;
    std::array<Vote, Around> votes{}; // One for each degree
    const auto index_of = [](double angle) {
        return (static_cast<int>(std::floor(angle / Degree)) + 2 * Around) % Around;
    };
    for (const auto& [key, places] : world.known) {
        // What moves has stood in many places, each for a moment.
        constexpr u32 Stands = 2;
        const auto standing =
            std::ranges::count_if(places, [](const Place& place) { return place.trust >= Stands; });
        for (const Place& place : places) {
            if (standing != 0 && place.trust < Stands) {
                continue;
            }
            const auto axis = [&](std::size_t i) {
                const auto& axes = place.from_world.axes;
                return Normalize({axes[0][i], axes[1][i], axes[2][i]});
            };
            constexpr double Level = 0.05;
            Vector side = axis(0);
            if (std::abs(Dot(side, up)) > 1.0 - Level) {
                side = axis(2); // This one stands on its side.
            }
            if (!(std::abs(Dot(side, up)) < Level)) {
                continue;
            }
            // In the first pictures, nothing has stood anywhere for long.
            const double weight =
                place.weight * (standing != 0 ? 1.0 / static_cast<double>(standing)
                                              : 0.001 / static_cast<double>(places.size()));
            const double angle = std::atan2(Dot(side, aside), Dot(side, ahead));
            Vote& vote = votes[static_cast<std::size_t>(index_of(angle))];
            vote.all += weight;
            if (weight > vote.most) {
                vote.most = weight;
                vote.angle = angle;
            }
        }
    }
    // Things that belong together can be on both sides of a full degree.
    const auto votes_at = [&](int index) {
        Vote sum;
        for (const int near : {index, index + Around - 1, index + 1}) {
            const Vote& vote = votes[static_cast<std::size_t>(near % Around)];
            sum.all += vote.all;
            if (vote.most > sum.most) {
                sum.most = vote.most;
                sum.angle = vote.angle;
            }
        }
        return sum;
    };
    Vote best;
    for (int i = 0; i < Around; ++i) {
        if (const Vote vote = votes_at(i); vote.all > best.all) {
            best = vote;
        }
    }
    if (best.all == 0.0) {
        return;
    }
    if (world.north) {
        // The sun must not jump because of little, least of all once somebody has seen it for a
        // while.
        const double angle = std::atan2(Dot(*world.north, aside), Dot(*world.north, ahead));
        const double better = world.pictures > 30 ? 3.0 : 1.5;
        if (best.all < votes_at(index_of(angle)).all * better) {
            return;
        }
    }
    world.north = Add(Scale(ahead, std::cos(best.angle)), aside, std::sin(best.angle));
}

Vector Sun::MoveSun(World& world, const SunAngles& angles) {
    const Vector& up = *world.up;
    const double height = Dot(world.to_sun, up);
    // Not so low that all is dark, and not straight above, where nothing throws a shadow
    const double lift =
        std::clamp(std::asin(height) + angles.height * Degree, 15.0 * Degree, 85.0 * Degree);
    Vector level = Normalize(Add(world.to_sun, up, -height));
    if (angles.direction != 0.0) {
        FindNorth(world);
        const Vector north = world.north.value_or(level);
        // What the camera sees is mirrored: x is up, y to the left and z away from it.
        const Vector clockwise = Cross(up, north);
        level = Add(Scale(north, std::cos(angles.direction * Degree)), clockwise,
                    std::sin(angles.direction * Degree));
    }
    return Normalize(Add(Scale(up, std::sin(lift)), level, std::cos(lift)));
}

bool Sun::IsInPicture(const Vector& place, const Lens& lens, double wider) {
    return place[2] > 0.0 && std::abs(place[0] / (place[2] * lens[0]) + lens[2]) < 1.0 &&
           std::abs(place[1] / (place[2] * lens[1]) + lens[3]) < wider;
}

double Sun::FindRange(World& world, const std::vector<Thing>& things, const Lens& lens, u32 corner,
                      double wider) const {
    std::vector<std::pair<double, double>> seen;
    std::vector<std::pair<double, double>> ahead;
    for (const Thing& thing : things) {
        // The sky is around everything.
        if (thing.size > 40.0 * middle) {
            continue;
        }
        for (const Vector& point : thing.shape->points) {
            const Vector place = thing.to_view * point;
            if (place[2] <= 0.0) {
                continue;
            }
            ahead.emplace_back(place[2], thing.vertices);
            if (IsInPicture(place, lens, wider)) {
                seen.emplace_back(place[2], thing.vertices);
            }
        }
    }
    auto range = std::ranges::find(world.ranges, corner, &Range::corner);
    constexpr std::size_t Enough = 8;
    if (seen.size() < Enough) {
        seen = std::move(ahead);
    }
    if (seen.size() < Enough) {
        return range != world.ranges.end() ? range->farthest : 0.0;
    }
    std::ranges::sort(seen);
    // Near things matter more than those far away, whose shadows are small in the picture.
    const double wanted = std::min(Percentile(seen, 0.75) * 1.3, Percentile(seen, 0.1) * 6.0);
    const double rounded = std::exp2(std::ceil(std::log2(wanted) * 4.0) / 4.0);
    if (range == world.ranges.end()) {
        world.ranges.push_back({.corner = corner, .farthest = rounded});
        return rounded;
    }
    // It stays the same until it is off for some time, as shadows change a little with it. Only
    // what is much farther away cannot wait. Something near may pass the camera in a moment.
    const double part = wanted / range->farthest;
    range->off = part > 1.1 || part < 0.55 ? range->off + 1 : 0;
    constexpr u32 LongEnough = 12;
    if (range->off > LongEnough || part > 2.5) {
        range->farthest = rounded;
        range->off = 0;
    }
    return range->farthest;
}

double Sun::FindRoundReach(const std::vector<Thing>& things, const Lens& lens, double wider,
                           double farthest, double longer) {
    // Shadows do not reach far, or whole rooms would be dark below their ceilings. But somebody who
    // stands near the camera needs a whole shadow. Landscapes are round too, but larger.
    double tallest = 0.0;
    for (const Thing& thing : things) {
        const double height = 2.0 * thing.size;
        if (!thing.shape->is_round || height <= tallest || height > 0.6 * farthest) {
            continue;
        }
        const auto& points = thing.shape->points;
        const auto in_picture = std::ranges::count_if(points, [&](const Vector& point) {
            return IsInPicture(thing.to_view * point, lens, wider);
        });
        if (static_cast<std::size_t>(in_picture) * 2 >= points.size()) {
            tallest = height;
        }
    }
    // The sun's light comes down at an angle, and a shadow fades out before its end.
    return std::clamp(1.22 * longer * tallest + 0.1 * farthest, 0.2 * farthest, 0.6 * farthest);
}

} // namespace Fusion
