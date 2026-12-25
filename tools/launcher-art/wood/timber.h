// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

// Solid 3D wood and its shading. Part of the generator of the "Wood" theme, see make.py.
//
// A board is a plane cut through a trunk: growth rings are distorted cylinders around a wandering pith,
// a branch is a cone of its own, slower rings that wins where it was there first (smooth minimum of the
// two "year" fields), so that the grain flows around knots by itself. Pores and rays are little solids
// too, their dashes on the face come from the cut. All lengths are in cm.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

struct V3 {
    float x = 0, y = 0, z = 0;
};
static inline V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
static inline V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
static inline V3 operator*(V3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
static inline V3 operator*(V3 a, V3 b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }
static inline float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static inline float len(V3 a) { return std::sqrt(dot(a, a)); }
static inline V3 norm(V3 a) { return a * (1.f / (len(a) + 1e-20f)); }
static inline V3 cross(V3 a, V3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
static inline float clamp(float x, float a = 0, float b = 1) { return x < a ? a : x > b ? b : x; }
static inline float mix(float a, float b, float t) { return a + (b - a) * t; }
static inline V3 mix(V3 a, V3 b, float t) { return a + (b - a) * t; }
static inline float sstep(float a, float b, float x) {
    x = clamp((x - a) / (b - a));
    return x * x * (3 - 2 * x);
}

// ---- hashes and noise
static inline uint32_t mixh(uint32_t h) {
    h ^= h >> 15;
    h *= 0x2c1b3c6du;
    h ^= h >> 12;
    h *= 0x297a2d39u;
    h ^= h >> 15;
    return h;
}
static inline uint32_t hash3(int x, int y, int z, uint32_t s) {
    return mixh((uint32_t)x * 0x8da6b343u ^ (uint32_t)y * 0xd8163841u ^ (uint32_t)z * 0xcb1ab31fu ^
                s * 0x9e3779b9u);
}
static inline float h01(uint32_t h) { return (h >> 8) * (1.f / 16777216.f); }
static inline int ifloor(float x) {
    int i = (int)x;
    return i - (x < i);
}
typedef int32_t I8 __attribute__((vector_size(32)));
typedef uint32_t U8 __attribute__((vector_size(32)));
typedef float F8 __attribute__((vector_size(32)));
// gradient noise, about -1..1, all eight corners of the cell at once
static inline float gn(float x, float y, float z, uint32_t s) {
    const int X = ifloor(x), Y = ifloor(y), Z = ifloor(z);
    x -= X;
    y -= Y;
    z -= Z;
    const float u = x * x * x * (x * (x * 6 - 15) + 10), v = y * y * y * (y * (y * 6 - 15) + 10),
                w = z * z * z * (z * (z * 6 - 15) + 10);
    s *= 0x9e3779b9u;
    const uint32_t ax = X * 0x8da6b343u, bx = ax + 0x8da6b343u, ay = Y * 0xd8163841u, by = ay + 0xd8163841u,
                   az = (Z * 0xcb1ab31fu) ^ s, bz = ((Z + 1) * 0xcb1ab31fu) ^ s;
    U8 h = U8{ax, bx, ax, bx, ax, bx, ax, bx} ^ U8{ay, ay, by, by, ay, ay, by, by} ^ U8{az, az, az, az, bz, bz, bz, bz};
    h ^= h >> 15;
    h *= 0x2c1b3c6du;
    h ^= h >> 12;
    h *= 0x297a2d39u;
    h ^= h >> 15;
    h = (h >> 27) & 15;
    const F8 fx = x - F8{0, 1, 0, 1, 0, 1, 0, 1}, fy = y - F8{0, 0, 1, 1, 0, 0, 1, 1}, fz = z - F8{0, 0, 0, 0, 1, 1, 1, 1};
    const I8 hi = (I8)h;
    F8 a = hi < 8 ? fx : fy, b = hi < 4 ? fy : ((hi == 12) | (hi == 14) ? fx : fz);
    a = (F8)((U8)a ^ (h << 31));
    b = (F8)((U8)b ^ ((h >> 1) << 31));
    const F8 wx = {1 - u, u, 1 - u, u, 1 - u, u, 1 - u, u}, wy = {1 - v, 1 - v, v, v, 1 - v, 1 - v, v, v},
             wz = {1 - w, 1 - w, 1 - w, 1 - w, w, w, w, w};
    const F8 r = (a + b) * wx * wy * wz;
    return r[0] + r[1] + r[2] + r[3] + r[4] + r[5] + r[6] + r[7];
}
static inline float n1(float x, uint32_t s) { return gn(x, .37f, .61f, s) * 1.5f; }

struct Rng {
    uint32_t s;
    explicit Rng(uint32_t x) : s(mixh(x * 2654435761u + 12345)) {}
    float operator()() {
        s = s * 1664525u + 1013904223u;
        return h01(mixh(s));
    }
};

static inline float s2l(float c) { return c <= .04045f ? c / 12.92f : std::pow((c + .055f) / 1.055f, 2.4f); }
static inline V3 rgb(int r, int g, int b) { return {s2l(r / 255.f), s2l(g / 255.f), s2l(b / 255.f)}; }

// ---- timbers
struct Species {
    V3 light, dark;      // colour of early wood and of the darkest late wood
    float ring;          // width of a growth ring
    float contrast;      // of the rings
    float sharp;         // how late in the year the wood gets dark
    float streak;        // colour streaks that follow the rings (heartwood)
    float fibre;         // fine streaks
    float pore, porer;   // chance of a pore in a cell, cell size
    float ringporous;    // 1: pores only in early wood
    float fleck;         // medullary rays
    float curl;          // waves of the fibres, the shimmer of figured wood
    float sheen;         // strength of the highlight inside the fibres
};
//                      light               dark              ring  con  shp  strk fib  pore size  rp  flk  curl sheen
static const Species WALNUT{rgb(134, 94, 68), rgb(54, 33, 25), .42f, .62f, 2.0f, .55f, .30f, .34f, .050f, .4f, .10f, .06f, 1.0f};
static const Species DARKWALNUT{rgb(108, 70, 47), rgb(44, 26, 18), .42f, .62f, 2.0f, .5f, .30f, .34f, .050f, .4f, .10f, .10f, 1.0f};
static const Species OAK{rgb(205, 160, 108), rgb(138, 92, 52), .34f, .55f, 1.3f, .25f, .28f, .62f, .055f, 1.f, .55f, .05f, .9f};
static const Species CHERRY{rgb(202, 136, 92), rgb(134, 74, 44), .40f, .50f, 2.2f, .35f, .22f, .12f, .040f, .3f, .35f, .10f, 1.1f};
static const Species MAPLE{rgb(246, 200, 154), rgb(192, 124, 78), .45f, .42f, 3.0f, .22f, .16f, .04f, .036f, .2f, .30f, .20f, 1.2f};
static const Species BIRCH{rgb(255, 224, 180), rgb(210, 156, 104), .45f, .42f, 3.0f, .20f, .15f, .04f, .036f, .2f, .30f, .20f, 1.2f};
static const Species ASH{rgb(232, 184, 134), rgb(162, 104, 62), .40f, .60f, 1.3f, .2f, .24f, .55f, .050f, 1.f, .05f, .08f, 1.0f};
static const Species MAHOGANY{rgb(160, 94, 64), rgb(82, 40, 27), .50f, .35f, 2.0f, .45f, .30f, .40f, .046f, .1f, .15f, .16f, 1.2f};
static const Species PINE{rgb(240, 200, 138), rgb(184, 112, 54), .38f, .80f, 1.8f, .12f, .16f, .0f, .05f, 0.f, .0f, .04f, .8f};

struct Knot {
    float z0, w;  // where the branch leaves the pith, width of its rings
    V3 d;
    float dead;  // 0: grown in, 1: with a ring of dark bark
    uint32_t seed;
};

struct Wood {  // the surface at a point
    V3 alb, fibre;
    float h;      // height of the fine relief
    float gloss;  // of the finish, 0 in pores
    float sheen;
};

struct Board {
    V3 o, ax, ay, az;  // origin, across, normal, along
    float D = 5, offx = 0, offz = 0;
    Species sp = WALNUT;
    uint32_t seed = 1;
    float tint = 0;      // + darker, - lighter
    float porescale = 1;
    float wob = 1;       // how much the pith wanders
    std::vector<Knot> knots;

    // angle: direction of the grain in the picture plane; tilt: of the trunk against the face
    void place(V3 origin, float angle, float tilt, float D_, float offx_, uint32_t seed_, const Species& s,
               V3 normal = {0, 0, 1}, V3 e1 = {1, 0, 0}) {
        o = origin;
        D = D_;
        offx = offx_;
        seed = seed_;
        sp = s;
        offz = 200 * h01(mixh(seed * 77 + 5));
        V3 e2 = cross(normal, e1);
        V3 a = e1 * std::cos(angle) + e2 * std::sin(angle);
        az = norm(a + normal * tilt);
        ax = norm(cross(normal, a));
        ay = cross(az, ax);
        if (dot(ay, normal) < 0) ay = ay * -1.f;
    }
    void pith(float z, float& px, float& py) const {
        px = wob * (1.5f * n1(z * .021f, seed) + .30f * n1(z * .085f, seed + 1));
        py = wob * (1.2f * n1(z * .019f, seed + 2) + .25f * n1(z * .075f, seed + 3));
    }
    V3 toTree(V3 p) const {
        p = p - o;
        V3 q{dot(p, ax) + offx, dot(p, ay) + D, dot(p, az) + offz};
        float px, py;
        pith(q.z, px, py);
        q.x += px;
        q.y += py;
        return q;
    }
    // a knot that comes out of the face at the scene point p
    void knot(V3 p, float radius, float dead, float rise = .35f) {
        V3 q = toTree(p);
        float r = std::sqrt(q.x * q.x + q.y * q.y);
        Knot k;
        k.dead = dead;
        k.z0 = q.z - r * rise;
        k.d = norm(V3{q.x, q.y, r * rise});
        k.w = radius / (r / sp.ring);
        k.seed = seed * 31 + (uint32_t)knots.size();
        knots.push_back(k);
    }

    struct Year {
        float T;       // age of the tree when this point grew
        float T0;      // the same without branches
        float in;      // >0 inside a branch (years)
        float dead, e; // of that branch
        V3 d;
        V3 q;  // the point, moved back to where it would be without branches
    };
    struct Warp {  // the slow part of the distortions, shared by the points around a sample
        float px, py, mul, add;
    };
    Warp warp(V3 p) const {
        Warp w;
        p = p - o;
        V3 q{dot(p, ax) + offx, dot(p, ay) + D, dot(p, az) + offz};
        pith(q.z, w.px, w.py);
        q.x += w.px;
        q.y += w.py;
        const float r = std::sqrt(q.x * q.x + q.y * q.y) + 1e-4f, c = q.x / r, s = q.y / r;
        w.mul = 1 + .085f * gn(c * 1.3f, s * 1.3f, q.z * .014f, seed + 5) + .03f * gn(c * 3.1f, s * 3.1f, q.z * .03f, seed + 6);
        w.add = .11f * gn(q.x * .55f, q.y * .55f, q.z * .07f, seed + 7) + .030f * gn(q.x * 2.1f, q.y * 2.1f, q.z * .23f, seed + 8);
        return w;
    }
    V3 toTree(V3 p, const Warp& w) const {
        p = p - o;
        return {dot(p, ax) + offx + w.px, dot(p, ay) + D + w.py, dot(p, az) + offz};
    }
    Year year(V3 q, const Warp& wp) const {
        const V3 q00 = q;
        // the fibres part in front of a branch and close behind it like water around a pile
        for (const Knot& k : knots) {
            V3 a = q00 - V3{0, 0, k.z0};
            float t = dot(a, k.d);
            if (t < .2f) continue;
            V3 ev = a - k.d * t;
            float rk = std::sqrt(q00.x * q00.x + q00.y * q00.y) / sp.ring * k.w * 1.12f;
            float hl = std::sqrt(k.d.x * k.d.x + k.d.y * k.d.y) + 1e-5f;
            V3 td{k.d.y / hl, -k.d.x / hl, 0};
            float dx = dot(ev, td), dz = ev.z * .62f, d2 = dx * dx + dz * dz;
            if (d2 > rk * rk * 60) continue;
            float w = rk * rk / std::max(d2, rk * rk * .98f) * (1 - sstep(rk * rk * 25, rk * rk * 60, d2));
            q = q - td * (dx * w);
        }
        const float r = std::sqrt(q.x * q.x + q.y * q.y) * wp.mul + wp.add + 1e-4f;
        Year y{r / sp.ring, r / sp.ring, -100, 0, 0, {0, 0, 1}, q};
        float T0 = y.T;
        for (const Knot& k : knots) {
            V3 a = q00 - V3{0, 0, k.z0};
            float t = dot(a, k.d);
            if (t < -1) continue;
            V3 ev = a - k.d * t;
            float e = len(ev);
            float rk = T0 * k.w;
            if (e > rk * 5 + 2) continue;
            float na = std::min(1.f, rk * rk / (e * e + 1e-6f));
            e *= 1 + .34f * na * gn(ev.x / rk * .8f, ev.y / rk * .8f, ev.z / rk * .8f, k.seed) +
                 .10f * na * gn(ev.x / rk * 2.6f, ev.y / rk * 2.6f, ev.z / rk * 2.6f, k.seed + 1);
            float Tk = e / k.w;
            float K = T0 * .22f;  // years over which the trunk swells around the branch
            float h = std::max(K - std::fabs(y.T - Tk), 0.f) / K;
            float in = T0 - Tk;
            y.T = std::min(y.T, Tk) - h * h * h * K * (1 / 6.f);
            if (in > y.in) {
                y.in = in;
                y.dead = k.dead;
                y.d = k.d;
                y.e = e / rk;
            }
        }
        return y;
    }

    // colour density m (only when asked for) and relief h
    template <bool Colour>
    void grain(V3 q, const Year& Y, float& m, float& h, float& gloss, float& knotk) const {
        const Species& S = sp;
        float t = Y.T + .8f * n1(Y.T * .37f, seed + 11) +
                  (.05f * gn(q.x * 9, q.y * 9, q.z * .5f, seed + 12) + .03f * gn(q.x * 24, q.y * 24, q.z * 1.1f, seed + 13)) / S.ring * .5f;
        int i = ifloor(t);
        float f = t - i;
        float ri = h01(hash3(i, 3, 7, seed)), rj = h01(hash3(i, 9, 1, seed));
        // ring: slowly darker, then an abrupt end
        float late = std::pow(f, S.sharp * (0.7f + .9f * rj)) * (1 - sstep(.95f, 1.f, f));
        late = late * (.45f + 1.0f * ri);
        m = S.contrast * late;
        q = Y.q;
        float r = std::sqrt(q.x * q.x + q.y * q.y) + 1e-4f, re = Y.T * S.ring;
        float cx = q.x / r * re, cy = q.y / r * re, z = q.z;
        // the fibres wander a little
        cx += .030f * gn(cx * .9f, cy * .9f, z * .42f, seed + 20);
        cy += .030f * gn(cx * .9f, cy * .9f, z * .42f, seed + 21);
        float f1 = 0;
        if (Colour) {
            m += S.streak * (gn(re * .55f, cx * .10f, z * .012f, seed + 22) + .6f * gn(re * 1.7f, cx * .3f, z * .02f, seed + 23));
            // cloudy tone across the board
            m += .16f * gn(q.x * .12f, q.y * .12f, z * .05f, seed + 27);
            f1 = gn(cx * 5, cy * 5, z * .16f, seed + 24);
        }
        float f2 = gn(cx * 14, cy * 14, z * .45f, seed + 25),
              f3 = gn(cx * 34, cy * 34, z * 1.1f, seed + 26);
        m += S.fibre * (.75f * f1 + .75f * f2 + .8f * f3);
        h = .0010f * f2 + .0011f * f3 + .0012f * late;
        gloss = 1;
        // pores
        if (S.pore > 0) {
            float pc = S.porer * porescale, u = cx / pc, v = cy / pc;
            int a = ifloor(u), b = ifloor(v);
            float L = 1.6f * porescale;
            uint32_t ph = hash3(a, b, 17, seed);
            int zc = ifloor(z / L + h01(ph) * 8);
            uint32_t hh = hash3(a, b, zc, seed + 40);
            float dens = S.pore * mix(1.f, f < .38f ? 1.7f : .22f, S.ringporous);
            if (h01(hh) < dens) {
                uint32_t h2 = mixh(hh + 99);
                float R = .20f + .22f * h01(h2);
                float px = a + .5f + (.5f - R) * (2 * h01(mixh(h2 + 1)) - 1) * .8f,
                      py = b + .5f + (.5f - R) * (2 * h01(mixh(h2 + 2)) - 1) * .8f;
                float d = std::sqrt((u - px) * (u - px) + (v - py) * (v - py)) / R;
                float k = 1 - sstep(.45f, 1.f, d);
                float zl = z / L + h01(ph) * 8 - zc;
                k *= sstep(0, .12f, zl) * (1 - sstep(.88f, 1.f, zl));
                m += .75f * k;
                h -= .010f * porescale * k;
                gloss = 1 - .8f * k;
            }
        }
        // rays: thin plates from pith to bark, spindles where the face cuts them
        if (Colour && S.fleck > 0) {
            float R0 = std::max(D, 2.f), ang = std::atan2(q.x, q.y) * R0;
            float cu = ang / .085f + 2.f * gn(cx * .5f, cy * .5f, z * .2f, seed + 41), cz = z / .42f;
            int a = ifloor(cu);
            cz += h01(hash3(a, 1, 2, seed + 42)) * 9;
            int b = ifloor(cz);
            uint32_t hh = hash3(a, b, 5, seed + 43);
            if (h01(hh) < .5f) {
                float du = (cu - a - .5f) / .26f, dz = (cz - b - .5f) / .46f;
                float d = du * du + dz * dz;
                float k = 1 - sstep(.4f, 1.f, d);
                m += S.fleck * .45f * k * (h01(mixh(hh)) - .15f);
            }
        }
        // inside of a branch: darker, redder, dense; bark around a dead one; a few radial cracks
        knotk = 0;
        if (Y.in > -12) {
            float w = Y.in / (Y.T0 + 1);  // 0 at the edge of the branch, 1 in its middle
            knotk = sstep(-.03f, .14f, w);
            float halo = std::exp(-std::max(-w, 0.f) * 5.f) * (1 - knotk);
            m += .42f * halo + knotk * (.42f + .55f * sstep(.75f, 0.f, Y.e));
            float bark = std::exp(-w * w * 500) * (.12f + Y.dead * 1.1f);
            m += bark;
            h -= .010f * bark;
            gloss *= 1 - .6f * clamp(bark);
        }
    }

    // gn_: geometric normal, used for the relief; hx, hy: slope of the relief along t1, t2
    Wood at(V3 p, V3 n, V3 t1, V3 t2, float& hx, float& hy) const {
        const float E = .012f;
        const Warp wp = warp(p);
        V3 q0 = toTree(p, wp), q1 = toTree(p + t1 * E, wp), q2 = toTree(p + t2 * E, wp), q3 = toTree(p - n * E, wp);
        Year y0 = year(q0, wp), y1 = year(q1, wp), y2 = year(q2, wp), y3 = year(q3, wp);
        float m, h0, h1, h2, g, g_, mm, k, kk;
        grain<true>(q0, y0, m, h0, g, k);
        grain<false>(q1, y1, mm, h1, g_, kk);
        grain<false>(q2, y2, mm, h2, g_, kk);
        hx = (h1 - h0) / E;
        hy = (h2 - h0) / E;
        Wood w;
        m += tint;
        m = m < -.35f ? -.35f - .25f * (1 - std::exp((m + .35f) / .25f)) : m;
        V3 ratio{sp.dark.x / sp.light.x, sp.dark.y / sp.light.y, sp.dark.z / sp.light.z};
        // branches are redder
        ratio = mix(ratio, V3{std::pow(ratio.x, .85f), ratio.y, ratio.z}, k);
        w.alb = {sp.light.x * std::pow(ratio.x, m), sp.light.y * std::pow(ratio.y, m),
                 sp.light.z * std::pow(ratio.z, m)};
        // fibres run along the trunk but lie in the surface of the years
        V3 gr = t1 * (y1.T - y0.T) + t2 * (y2.T - y0.T) - n * (y3.T - y0.T);
        float gl = len(gr);
        V3 f = az;
        if (y0.in > 0) f = ax * y0.d.x + ay * y0.d.y + az * y0.d.z;
        else if (gl > 1e-6f) {
            gr = gr * (1 / gl);
            f = norm(az - gr * (dot(az, gr) * .9f));
        }
        float c = sp.curl;
        float cz = q0.z + .35f * q0.x + .9f * gn(q0.z * .2f, q0.x * .3f, 3.3f, seed + 59);
        float amp = clamp(.55f + 1.2f * gn(q0.z * .06f, q0.x * .17f, q0.y * .17f, seed + 58), .1f, 1.3f);
        float tn = c * amp * (1.1f * gn(cz * .85f, q0.x * .22f, q0.y * .16f, seed + 60) +
                              .7f * gn(cz * 2.1f - q0.x * .5f, q0.x * .45f, q0.y * .35f, seed + 61)) +
                   .05f * gn(q0.z * .16f, q0.x * 1.1f, q0.y * 1.1f, seed + 62) +
                   .05f * gn(q0.z * .5f, q0.x * 9.f, q0.y * 9.f, seed + 63);
        w.fibre = norm(f + n * tn);
        w.h = h0;
        w.gloss = g;
        w.sheen = sp.sheen * (1 - .7f * k) * g;
        return w;
    }
};

// ---- light on finished wood: diffuse body, highlight cone of the fibres below the finish (after
// Marschner et al., "Measuring and modeling the appearance of finished wood"), and the satin oil on top
struct Finish {
    float alpha = .22f;  // roughness of the oil
    float coat = 1;
    float beta = .17f;  // width of the highlight of the fibres, radians
    float ks = .30f;
};
static inline float fres(float c) {
    float a = 1 - clamp(c);
    float b = a * a;
    return .04f + .96f * b * b * a;
}
static inline V3 refr(V3 v, V3 n) {  // from air into the finish, both pointing away from the surface
    float c = clamp(dot(v, n));
    float s = 1 / 1.5f;
    V3 t = (v - n * c) * s;
    return t + n * std::sqrt(std::max(0.f, 1 - dot(t, t)));
}
// radiance factor for light from l, already times cos
static inline V3 brdf(const Wood& w, const Finish& F, V3 n, V3 nb, V3 l, V3 v) {
    float nl = dot(nb, l), nv = std::max(dot(nb, v), .05f);
    if (nl <= 0 || dot(n, l) <= 0) return {};
    V3 hv = norm(l + v);
    float nh = clamp(dot(nb, hv)), lh = clamp(dot(l, hv));
    float a2 = F.alpha * F.alpha, dd = nh * nh * (a2 - 1) + 1;
    float D = a2 / (3.14159f * dd * dd);
    float k = F.alpha * .5f, G = 1 / ((nl * (1 - k) + k) * (nv * (1 - k) + k));
    float spec = D * G * .25f * fres(lh) * nl * F.coat * w.gloss;
    float tr = (1 - fres(nl)) * (1 - fres(nv));
    V3 si = refr(l, n), sr = refr(v, n);
    float pi = std::asin(clamp(dot(si, w.fibre), -1, 1)), pr = std::asin(clamp(dot(sr, w.fibre), -1, 1));
    float ph = pi + pr, pd = pr - pi;
    float cd = std::cos(pd * .5f);
    float fib = std::exp(-ph * ph / (2 * F.beta * F.beta)) / (F.beta * 2.5066f) / (cd * cd) * tr * nl * F.ks * w.sheen;
    V3 fc{std::pow(w.alb.x, .62f), std::pow(w.alb.y, .66f), std::pow(w.alb.z, .72f)};
    V3 r = w.alb * (nl * tr / 3.14159f) + fc * (fib / 3.14159f);
    return r + V3{spec, spec, spec};
}
