// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

// details.jpg: a landscape sawn out of boards of different timbers, stacked with gaps, lamps hidden
// behind the edges. Shapes are drawn as implicit functions in picture units (16 x 9, y up), turned into
// distance fields on a grid and extruded. Part of the generator, see make.py.
#pragma once
#include <functional>

#include "render.h"

struct Shape {  // <0 inside; carve: how deep the face is cut here, cm
    float f, carve = 0;
    Shape(float f_, float c = 0) : f(f_), carve(c) {}
};
static inline Shape join(Shape a, Shape b) {  // b lies on a
    return Shape(std::min(a.f, b.f), b.f < 0 ? b.carve : a.carve);
}

struct Grid {
    static inline int PU = 160, W = 0, H = 0;  // nodes per unit
    static constexpr float X0 = -1.5f, Y0 = -1.f;
    std::vector<float> d, c;

    using Fn = std::function<Shape(float, float)>;
    void from(const Fn& f) {
        W = 19 * PU + 1, H = 11 * PU + 1;
        std::vector<float> v((size_t)W * H), r((size_t)W * H);
        bool carved = false;
#pragma omp parallel for schedule(dynamic, 16) reduction(|| : carved)
        for (int j = 0; j < H; j++)
            for (int i = 0; i < W; i++) {
                Shape s = f(X0 + i / (float)PU, Y0 + j / (float)PU);
                v[(size_t)j * W + i] = s.f;
                r[(size_t)j * W + i] = s.carve;
                if (s.carve != 0) carved = true;
            }
        redistance(v);
        if (!carved) return;
        c = r;  // soft cuts
        for (int j = 1; j + 1 < H; j++)
            for (int i = 1; i + 1 < W; i++) {
                const float* q = &r[(size_t)j * W + i];
                c[(size_t)j * W + i] = .25f * q[0] + .125f * (q[1] + q[-1] + q[W] + q[-W]) + .0625f * (q[W + 1] + q[W - 1] + q[1 - W] + q[-1 - W]);
            }
    }
    // round the corners: k > 0 opens (outer corners), then closes (inner corners)
    void soften(float ro, float ri) {
        auto off = [&](float r) {
            for (float& x : d) x += r;
            std::vector<float> v;
            v.swap(d);
            redistance(v);
        };
        off(ro);
        off(-ro - ri);
        off(ri);
    }
    void redistance(const std::vector<float>& v) {
        struct S {
            float ax, ay, bx, by;
        };
        std::vector<S> seg;
        std::vector<int> near((size_t)W * H, -1);
        std::vector<float> best((size_t)W * H, 1e9f);
        auto ds = [&](int s, float x, float y) {
            const S& e = seg[s];
            float vx = e.bx - e.ax, vy = e.by - e.ay, wx = x - e.ax, wy = y - e.ay;
            float t = clamp((vx * wx + vy * wy) / (vx * vx + vy * vy + 1e-12f));
            wx -= t * vx;
            wy -= t * vy;
            return wx * wx + wy * wy;
        };
        auto put = [&](int i, int j, int s) {
            float q = ds(s, i, j);
            size_t n = (size_t)j * W + i;
            if (q < best[n]) best[n] = q, near[n] = s;
        };
        for (int j = 0; j + 1 < H; j++)
            for (int i = 0; i + 1 < W; i++) {
                size_t n = (size_t)j * W + i;
                float a = v[n], b = v[n + 1], c = v[n + W + 1], e = v[n + W];
                float px[4], py[4];
                int k = 0;
                auto cr = [&](float p, float q, float x0, float y0, float x1, float y1) {
                    if ((p < 0) != (q < 0)) {
                        float t = p / (p - q);
                        px[k] = x0 + (x1 - x0) * t;
                        py[k++] = y0 + (y1 - y0) * t;
                    }
                };
                cr(a, b, i, j, i + 1, j);
                cr(b, c, i + 1, j, i + 1, j + 1);
                cr(c, e, i + 1, j + 1, i, j + 1);
                cr(e, a, i, j + 1, i, j);
                for (int q = 0; q + 1 < k; q += 2) {
                    seg.push_back({px[q], py[q], px[q + 1], py[q + 1]});
                    int s = (int)seg.size() - 1;
                    put(i, j, s), put(i + 1, j, s), put(i, j + 1, s), put(i + 1, j + 1, s);
                }
            }
        auto rel = [&](int i, int j, int di, int dj) {
            int x = i + di, y = j + dj;
            if (x < 0 || y < 0 || x >= W || y >= H) return;
            int s = near[(size_t)y * W + x];
            if (s >= 0) put(i, j, s);
        };
        for (int pass = 0; pass < 2; pass++) {
            for (int j = 0; j < H; j++) {
                for (int i = 0; i < W; i++) rel(i, j, -1, 0), rel(i, j, 0, -1), rel(i, j, -1, -1), rel(i, j, 1, -1);
                for (int i = W - 1; i >= 0; i--) rel(i, j, 1, 0);
            }
            for (int j = H - 1; j >= 0; j--) {
                for (int i = W - 1; i >= 0; i--) rel(i, j, 1, 0), rel(i, j, 0, 1), rel(i, j, 1, 1), rel(i, j, -1, 1);
                for (int i = 0; i < W; i++) rel(i, j, -1, 0);
            }
        }
        d.resize((size_t)W * H);
        for (size_t n = 0; n < d.size(); n++) d[n] = std::sqrt(best[n]) / PU * (v[n] < 0 ? -1.f : 1.f);
    }
    float at(float x, float y) const { return at(d, x, y); }
    static float at(const std::vector<float>& d, float x, float y) {
        x = clamp((x - X0) * PU, 0, W - 1.001f);
        y = clamp((y - Y0) * PU, 0, H - 1.001f);
        int i = (int)x, j = (int)y;
        x -= i;
        y -= j;
        const float* q = &d[(size_t)j * W + i];
        return mix(mix(q[0], q[1], x), mix(q[W], q[W + 1], x), y);
    }
};

struct Details : Scene {
    static constexpr float U = 5;  // cm per picture unit
    struct Layer {
        Grid g;
        float z, th, r, pw, ph;  // front face, thickness, rounding, width and height of the pillow
        int group;
        Board b;
        float scale;
        V3 mean;
    };
    std::vector<Layer> L;  // front to back
    struct Wedge {
        float a;
        Board b;
        V3 mean;
    };
    std::vector<Wedge> wed;
    float sx = 5.85f, sy = 7.15f;
    struct Lamp {
        float gap, in, k;
    };
    std::vector<Lamp> lamp;  // by group
    float lampk = 1.35f;

    V3 uv(V3 p, float s) const {  // where the point is seen in the picture, for a layer with scale s
        return {(cam.x + (p.x - cam.x) / s) / U + 8, (cam.y + (p.y - cam.y) / s) / U + 4.5f, 0};
    }
    V3 pos(float x, float y, float z) const {
        float s = (cam.z - z) / cam.z;
        return {cam.x + ((x - 8) * U - cam.x) * s, cam.y + ((y - 4.5f) * U - cam.y) * s, z};
    }

    static float ridge(float x, float x0, float h, float sl, float sr, uint32_t seed) {
        float d = x - x0;
        float y = h - (d < 0 ? -d * sl : d * sr);
        float a = std::min(1.f, std::fabs(d) * 1.6f);
        return y + a * (.16f * gn(x * 1.7f, 0, 0, seed) + .10f * gn(x * 4.3f, 0, 0, seed + 1) + .035f * gn(x * 11.f, 0, 0, seed + 2));
    }
    // carved in steps, each whorl of branches lies on the one below
    static Shape pine(float x, float y, float x0, float y0, float h, float lean = 0, Shape ground = 99.f) {
        float sx = x - x0 - lean * (y - y0) / h;
        x = std::fabs(sx);
        if (x > h * .4f || y < y0 - .5f || y > y0 + h * 1.1f) return join(std::max(x - h * .3f, std::max(y0 - .3f - y, y - y0 - h)) + .02f, ground);
        const float depth = std::min(.55f, .16f * std::pow(h, .8f));
        Shape s(std::max(x - .035f * h, std::max(y0 - .4f - y, y - y0 - .5f * h)), depth);  // trunk
        s = join(s, ground);
        const int n = h > 4 ? 10 : h > 2 ? 8 : h > 1 ? 6 : 5;
        for (int k = 0; k < n; k++) {
            float t = k / (float)n, w = h * .215f * std::pow(1 - t, .85f) + .014f * h, yb = y0 + h * (.09f + .81f * std::pow(t, .95f));
            // left and right differ a little, as cut by hand
            w *= 1 + .13f * std::sin(k * 2.3f + x0 * 7 + (sx > 0 ? 2.1f : 0.f));
            float hh = k == n - 1 ? y0 + h - yb : std::min(w * 1.9f, y0 + h - yb);
            float q = x / w;
            // the branches hang, with fingers at the lower edge
            float u = (y - yb + .30f * w * q * q) / hh;
            float wu = w * std::pow(clamp(1 - u), 1.5f), side = (x - wu) * .7f;
            float yl = yb - w * (.30f * q * q - .03f), cut = depth * clamp(u * 1.1f);
            if (h > 1.4f) {  // gouge strokes that fan out from the stem, a finger between each two
                float fan = std::cos((sx / std::max(wu, .02f)) * 3.14159f * (h > 4 ? 5.f : 3.f) + k * 1.9f);
                yl -= w * (h > 4 ? .085f : .10f) * fan;
                float v = .5f - .5f * fan;
                cut += depth * .30f * v * v * v * clamp(1.15f - u * 1.6f);
            }
            s = join(s, Shape(std::max(side, std::max(yl - y, (u - 1) * hh)), cut));
        }
        return s;
    }

    void add(const Grid::Fn& f, float z, float th, float r, float pw, float ph, int group, const Species& s, float angle,
             float tint, float D, uint32_t seed, float tilt, float round, V3 mean) {
        L.emplace_back();
        Layer& l = L.back();
        l.g.from(f);
        if (round > 0) l.g.soften(std::min(round, .04f), round);
        l.z = z, l.th = th, l.r = r, l.pw = pw, l.ph = ph, l.group = group;
        l.scale = (cam.z - z) / cam.z;
        l.b.place(pos(8, 3, z), angle, tilt, D, 0, seed, s);
        l.b.tint = tint;
        l.mean = mean;
    }

    explicit Details(int w) {
        W = w;
        H = w * 9 / 16;
        Grid::PU = w > 1400 ? 128 : 80;
        width = 80;
        cam = {-2, 20, 105};
        zmax = 13.6f;
        zmin = -2;
        key.c = {-62, 74, 70};
        key.u = V3{12, 10, 0};
        key.v = norm(cross(key.u, norm(key.c * -1.f))) * 13;
        key.col = V3{1.f, .87f, .70f} * 18500.f;
        sky = V3{.31f, .27f, .235f} * .62f;
        skydir = norm({-.4f, .7f, .6f});
        skyk = .7f;
        aodist = 9;
        stepk = .85f;
        thrift = w > 1400;
        fin.beta = .2f;

        // sky: a fan of veneers around the sun
        Rng R(5);
        float a = 0;
        int n = 0;
        while (a < 6.2f) {
            Wedge g;
            g.a = a;
            float da = .15f + .10f * R();
            if (a + da > 6.1f) da = 6.2832f - a;
            Species s = n % 3 == 0 ? CHERRY : n % 3 == 1 ? MAPLE : ASH;
            s.ring *= .7f;
            g.b.place(pos(sx, sy, 0), a + da / 2, .02f + .02f * R(), 2.5f + 4 * R(), 3 * (R() - .5f), 300 + n * 5, s);
            g.b.tint = (n % 3 == 0 ? -.15f : n % 3 == 1 ? .30f : .20f) + .16f * R();
            g.mean = s.light * .7f;
            wed.push_back(g);
            a += da;
            n++;
        }

        using std::max;
        using std::min;
        // --- front: ground, then the tall pines
        add([](float x, float y) {
                float h = .98f + .30f * std::cos((x - 1) * .42f) + .10f * std::sin(x * 1.3f + 1);
                return (y - h) * .93f;
            }, 13.4f, 1.3f, .30f, 2.2f, .35f, 8, DARKWALNUT, .03f, .02f, 4, 801, .02f, 0, {.05f, .025f, .015f});
        add([](float x, float y) {
                Shape f = pine(x, y, -.75f, .6f, 5.0f);
                f = join(f, pine(x, y, 16.9f, .6f, 5.4f));
                f = join(f, pine(x, y, 2.0f, .7f, 2.35f));
                f = join(f, pine(x, y, 13.85f, .6f, 1.95f));
                f = join(f, pine(x, y, .38f, .6f, 6.3f, .05f));
                f = join(f, pine(x, y, 15.62f, .5f, 7.0f, -.06f));
                return f;
            }, 11.9f, 1.2f, .26f, .9f, .22f, 7, DARKWALNUT, 1.5708f, -.12f, 3, 811, .02f, .012f, {.06f, .03f, .018f});
        // --- hills
        add([](float x, float y) {
                float h = 3.55f - .035f * x * x + .16f * std::sin(x * .9f + .4f);
                const Shape ground((y - h) * .9f);
                Shape f = ground;
                for (int i = 0; i < 5; i++) {
                    float t = 7.2f + i * .47f + .1f * std::sin(i * 5.f), hh = 3.55f - .035f * t * t + .16f * std::sin(t * .9f + .4f);
                    f = join(f, pine(x, y, t, hh - .1f, .75f + .3f * std::sin(i * 2.7f + 1), 0, ground));
                }
                return f;
            }, 10.1f, 1.2f, .28f, 2.6f, .40f, 6, WALNUT, -.10f, .15f, 3.6f, 821, .025f, .012f, {.12f, .06f, .035f});
        add([](float x, float y) {
                float d = 16 - x;
                float h = 3.35f - .040f * d * d + .14f * std::sin(d * .8f + 1);
                const Shape ground((y - h) * .9f);
                Shape f = ground;
                for (int i = 0; i < 4; i++) {
                    float t = 9.1f + i * .5f + .12f * std::sin(i * 4.f), e = 16 - t, hh = 3.35f - .040f * e * e + .14f * std::sin(e * .8f + 1);
                    f = join(f, pine(x, y, t, hh - .1f, .62f + .25f * std::sin(i * 2.1f), 0, ground));
                }
                return f;
            }, 8.3f, 1.2f, .28f, 2.6f, .40f, 5, MAHOGANY, .12f, .05f, 3.2f, 831, .025f, .012f, {.18f, .07f, .035f});
        // --- lake: pale maple, its grain is the water
        add([](float, float y) { return y - 2.42f; }, 6.7f, .9f, .12f, .1f, 0, 4, MAPLE, 0, .05f, 2.4f, 841, .05f, 0, {.6f, .4f, .24f});
        // --- wooded ridge
        add([](float x, float y) {
                auto g = [](float t) { return 2.95f + .32f * std::sin(t * .55f + 2.2f) + .16f * std::sin(t * 1.27f); };
                const Shape ground((y - g(x)) * .92f);
                Shape f = ground;
                int c = (int)std::floor(x / .34f);
                for (int i = c - 2; i <= c + 2; i++) {
                    uint32_t h = hash3(i, 1, 1, 77);
                    if (h01(h) < .12f) continue;
                    float t = (i + .5f + .5f * (h01(mixh(h)) - .5f)) * .34f;
                    f = join(f, pine(x, y, t, g(t) - .12f, .62f + .55f * h01(mixh(h + 3)), 0, ground));
                }
                return f;
            }, 5.6f, 1.1f, .20f, 1.2f, .22f, 3, OAK, .04f, .62f, 4, 851, .02f, .012f, {.25f, .14f, .07f});
        // --- mountains: caps, lit sides, shadow sides, the range behind
        struct P {
            float x, h, l, r;
            uint32_t s;
        };
        static const P A[] = {{1.05f, 7.95f, 1.15f, 1.02f, 61}, {12.35f, 8.40f, 1.00f, 1.22f, 71}};
        static const P B[] = {{-1.2f, 6.9f, 1.f, 1.1f, 161}, {4.0f, 6.35f, 1.05f, .85f, 171}, {8.9f, 7.0f, .85f, 1.f, 181}, {15.2f, 7.85f, 1.1f, .9f, 191}};
        auto big = [](float x, float y) {
            float h = -9;
            for (const P& p : A) h = max(h, ridge(x, p.x, p.h, p.l, p.r, p.s));
            return (y - h) * .7f;
        };
        // the crest that runs down from each top, zigzag; <0 left of it
        auto crest = [](float x, float y) {
            const P* q = &A[0];
            float bh = -99;
            for (const P& p : A) {
                float h = ridge(x, p.x, p.h, p.l, p.r, p.s);
                if (h > bh) bh = h, q = &p;
            }
            float t = q->h - y, k = t * 1.15f + h01(q->s);
            float tri = std::fabs(k - 2 * std::floor(k / 2 + .5f)) - .5f;
            return (x - q->x - .10f * t - tri * min(.62f, t * .34f)) * .8f;
        };
        add([=](float x, float y) {
                float f = big(x, y), cut = 9;
                for (const P& p : A) {
                    float e = std::fabs(x - p.x), s = p.h - 1.08f * (p.h / 8.f) - .30f * e;
                    float k = x * 2.7f + h01(p.s) * 3, tri = std::fabs(k - 2 * std::floor(k / 2 + .5f)) - .5f;
                    if (e < 1.7f) cut = s + tri * .62f + .1f * gn(x * 4, 0, 0, p.s);
                }
                return max(f, cut > 8.9f ? 1.f : (cut - y) * .6f);
            }, 4.35f, .9f, .12f, .45f, .10f, 2, BIRCH, .6f, -.15f, 3, 861, .03f, .008f, {.65f, .45f, .28f});
        add([=](float x, float y) { return max(big(x, y), crest(x, y) + .008f); }, 4.05f, 1.1f, .14f, .7f, .14f, 2, ASH, .82f, .32f, 3, 871, .03f, .006f, {.45f, .28f, .15f});
        add([=](float x, float y) { return max(big(x, y), .008f - crest(x, y)); }, 3.95f, 1.1f, .14f, .7f, .14f, 2, MAHOGANY, -.85f, .02f, 3, 881, .03f, .006f, {.2f, .08f, .04f});
        add([](float x, float y) {
                float h = -9;
                for (const P& p : B) h = max(h, ridge(x, p.x, p.h, p.l, p.r, p.s));
                return (y - h) * .7f;
            }, 2.5f, .9f, .16f, 1.2f, .2f, 1, CHERRY, .7f, .15f, 4, 891, .03f, .008f, {.4f, .19f, .09f});
        // --- clouds
        add([](float x, float y) {
                auto cloud = [&](float cx, float cy, float s) {  // flat below, billows above
                    static const float c[6][3] = {{-1.30f, .02f, .15f}, {-.86f, .13f, .24f}, {-.30f, .27f, .33f}, {.32f, .19f, .28f}, {.80f, .10f, .22f}, {1.22f, .01f, .14f}};
                    float X = (x - cx) / s, Y = (y - cy) / s, f = 9;
                    for (auto& k : c) f = min(f, std::hypot(X - k[0], Y - k[1]) - k[2]);
                    f = min(f, max(std::fabs(X + .04f) - 1.26f, std::fabs(Y) - .13f));
                    return max(f, -.13f - Y) * s;
                };
                return min(cloud(9.45f, 8.17f, .92f), min(cloud(2.95f, 8.33f, .60f), cloud(15.35f, 8.42f, .66f)));
            }, 1.9f, .6f, .16f, .3f, .05f, 9, BIRCH, 0, -.15f, 3, 901, .03f, .085f, {.7f, .5f, .32f});
        // --- sun: a slice of a trunk
        add([this](float x, float y) {
                float dx = x - sx, dy = y - sy, r = std::sqrt(dx * dx + dy * dy) + 1e-5f;
                return r - 1.28f - .05f * gn(dx / r * 1.6f, dy / r * 1.6f, 0, 14) - .015f * gn(dx / r * 6, dy / r * 6, 0, 15);
            }, 1.5f, 1.0f, .16f, .5f, .05f, 0, ASH, 0, .05f, 0, 911, 60, 0, {.6f, .4f, .22f});
        {
            Board& b = L.back().b;
            b.place(pos(sx, sy, 1.5f), .3f, 60, 0, 0, 911, PINE);
            b.sp.ring = .31f, b.sp.contrast = .75f, b.sp.streak = .12f, b.sp.fibre = .10f;
            b.sp.light = rgb(255, 186, 100), b.sp.dark = rgb(190, 90, 34);
            b.wob = 0;
            b.tint = -.15f;
        }
        // by group: distance of the lamp to the board behind, how far it hides, strength
        lamp = {{.6f, .7f, 3.2f}, {1.5f, 1.0f, 3.0f}, {1.0f, .8f, 2.0f}, {1.0f, .8f, 2.4f}, {.5f, .8f, 0}, {1.2f, .8f, 2.2f}, {1.0f, .8f, 2.2f}, {1.0f, .8f, 1.8f}, {.8f, .8f, 1.8f}, {1.2f, .4f, .8f}};
    }

    int wedge(float x, float y, float& edge) const {  // edge: cm to the next joint
        float dx = x - sx, dy = y - sy, a = std::atan2(dy, dx);
        if (a < 0) a += 6.28318f;
        int n = (int)wed.size(), k = n - 1;
        while (k > 0 && wed[k].a > a) k--;
        float e = std::min(a - wed[k].a, (k + 1 < n ? wed[k + 1].a : 6.28318f) - a);
        edge = std::sqrt(dx * dx + dy * dy) * std::sin(std::min(e, 1.5f)) * U;
        return k;
    }
    float map(V3 p, int& id) const override {
        float d = p.z;
        id = -1;
        if (p.z < .4f) {
            float e;
            V3 q = uv(p, 1);
            id = -1 - wedge(q.x, q.y, e);
            float g = clamp(1 - e / .10f);
            d = p.z + .09f * g * g;
        }
        for (size_t i = 0; i < L.size(); i++) {
            const Layer& l = L[i];
            float a = p.z - l.z, b = l.z - l.th - p.z;
            if (std::max(a, b) >= d) continue;
            V3 q = uv(p, l.scale);
            float e = l.g.at(q.x, q.y) * U * l.scale;
            if (e >= d) continue;
            float s = clamp(-e / l.pw);
            a += l.ph * (1 - s) * (1 - s);
            if (!l.g.c.empty() && a > -.8f && a < .3f) a += Grid::at(l.g.c, q.x, q.y);
            float X = e + l.r, Y = std::max(a, b) + l.r;
            float mx = std::max(X, 0.f), my = std::max(Y, 0.f);
            float f = std::sqrt(mx * mx + my * my) + std::min(std::max(X, Y), 0.f) - l.r;
            if (f < d) d = f, id = (int)i;
        }
        return d;
    }
    const Board& board(int id, V3) const override { return id < 0 ? wed[-1 - id].b : L[id].b; }
    V3 mean(int id) const override { return id < 0 ? wed[-1 - id].mean : L[id].mean; }
    V3 glow(V3 p, V3 n, int id) const override {
        float E = id >= 0 && L[id].group == 0 ? .30f : 0;  // the sun lets some of its lamp through
        float zp = p.z;
        for (const Layer& l : L) {
            if (l.z - l.th < zp + .05f || lamp[l.group].k == 0) continue;
            const Lamp& m = lamp[l.group];
            V3 q = uv(p, l.scale);
            float e = l.g.at(q.x, q.y) * U * l.scale;
            if (e < -m.in * .5f || e > 14) continue;
            float g = std::max(.25f, l.z - l.th - zp), x = std::max(e, 0.f) + m.in;
            // a line of light at height g, x away
            float r2 = x * x + g * g;
            E = std::max(E, m.k * g / r2 * (g / std::sqrt(r2) * .8f + .2f) * std::min(1.f, 1.6f * g) * std::exp(-std::max(0.f, g - 1.8f) * .8f) *
                                sstep(-m.in * .5f, 0.f, e));
        }
        return V3{1.f, .56f, .22f} * (E * lampk * clamp(.35f + .65f * n.z));
    }
    void touch(V3 p, V3 n, int id, Wood& w) const override {
        if (id < 0) {
            float e;
            V3 q = uv(p, 1);
            wedge(q.x, q.y, e);
            w.alb = w.alb * mix(.35f, 1.f, sstep(0.f, .07f, e));
            return;
        }
        const Layer& l = L[id];
        V3 q = uv(p, l.scale);
        float e = l.g.at(q.x, q.y) * U * l.scale;
        // the laser and the sandpaper leave the edge a little darker
        w.alb = w.alb * mix(.62f, 1.f, sstep(-.02f, -.35f, e) + .0f);
        if (l.group == 0) {  // the slice has dried and split a little, then bark
            float dx = q.x - sx, dy = q.y - sy, r = std::sqrt(dx * dx + dy * dy), a = std::atan2(dy, dx) + .05f * gn(r * 5, 0, 0, 9);
            const float at[3] = {-2.15f, .62f, 2.7f}, from[3] = {.10f, .55f, .8f}, wide[3] = {.034f, .016f, .012f};
            for (int i = 0; i < 3; i++) {
                float o = std::fabs(a - at[i]) * r, open = wide[i] * clamp((r - from[i]) / (1.25f - from[i]));
                if (o < open * 1.6f) {
                    float k = 1 - sstep(open * .5f, open * 1.6f, o);
                    w.alb = w.alb * (1 - .9f * k);
                    w.gloss *= 1 - k;
                }
            }
            float k = sstep(-.62f, -.42f, e + .10f * gn(q.x * 9, q.y * 9, 0, 3));
            w.alb = mix(w.alb, V3{.045f, .024f, .014f}, k);
            w.gloss *= 1 - .8f * k;
            w.sheen *= 1 - k;
        }
    }
};
