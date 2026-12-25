// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

// Fusion3DS launcher art, theme "aero" (Frutiger Aero): path tracer for home.jpg and details.jpg.
// Usage and the whole pipeline: see make.py. Everything in the pictures is made here from numbers.
//
//   aero render <home|details> <width> <spp> <seed> <out.bin> [tmp dir for the sky cache]
//
// Contents: sky.h     gradient, volumetric cumulus, ribbons of light
//           scenes.h  camera, light, land of both pictures
//           aero.cpp  grass (real blades), dew, glass bubbles, water, wind turbines, light transport
#include "scenes.h"

struct Tri {
    V a, e1, e2;
    u32 id;       // blade, or material for others
    u32 part;     // bit 0: second half of the segment; bits 1..: segment; bits 8..: number of segments; bits 16..: material
};
enum { M_LAND, M_BLADE, M_WHITE, M_GLASS, M_PETAL, M_YELLOW };
struct Blade {
    float hue, val, h, occ; // occ: how much it shines
};
struct Ball {
    V c;
    float r;
    float in, out; // refractive index on both sides
    int kind;      // 0 dew, 1 bubble (outer face), 2 bubble (inner face), 3 solid glass
    float seed, film;
    V tint;
};

struct World {
    Scene s;
    std::vector<Tri> tri;
    std::vector<Blade> blade;
    std::vector<Ball> ball;
    BVH tb, bb;

    void add(V a, V b, V c, u32 id, u32 part) { tri.push_back({a, b - a, c - a, id, part}); }
    // a blade of grass: a bent, slightly turned strip that ends in a point. Returns points on it for dew.
    V addBlade(V root, float h, float w, float yaw, float bend, float twist, int n, Blade info, Rng&, std::vector<std::pair<V, V>>* rail = nullptr) {
        V dir(std::cos(yaw), 0, std::sin(yaw)), side(-dir.z, 0, dir.x);
        u32 id = u32(blade.size());
        info.h = h;
        blade.push_back(info);
        V L, R, tip;
        for (int i = 0; i <= n; i++) {
            float t = float(i) / n;
            V p = root + V(0, h * (t - .42f * bend * t * t * t), 0) + dir * V(h * bend * (.25f * t + .60f * t * t));
            float a = twist * t, wd = w * .5f * (.62f + .55f * t) * std::pow(std::max(0.f, 1 - std::pow(t, 2.6f)), .75f);
            V sd = side * V(std::cos(a)) + dir * V(std::sin(a) * .8f) + V(0, std::sin(a) * .35f, 0);
            V l = p - sd * V(wd), q = p + sd * V(wd);
            if (rail) rail->push_back({p, sd * V(wd)});
            if (i) {
                u32 pt = u32((i - 1) << 1 | n << 8 | M_BLADE << 16);
                if (i < n) {
                    add(L, R, q, id, pt);
                    add(L, q, l, id, pt | 1);
                } else add(L, R, p, id, pt);
            }
            L = l, R = q, tip = p;
        }
        return tip;
    }
    void land() {
        // a fan of cells around the viewer, finer close to him
        const int NA = 700, NR = 620;
        auto P = [&](int a, int k) {
            float A = float(a) / NA * 2 * PI, r = .02f * std::pow(9000.f, float(k) / NR);
            // more cells in the view
            A = A + .75f * std::sin(A);
            float x = r * std::sin(A + PI), z = r * std::cos(A + PI);
            return V(x, s.h(x, z), z);
        };
        std::vector<V> prev(NA + 1), cur(NA + 1);
        for (int k = 0; k <= NR; k++) {
            for (int a = 0; a <= NA; a++) cur[a] = P(a, k);
            if (k)
                for (int a = 0; a < NA; a++) {
                    add(prev[a], cur[a], cur[a + 1], 0, M_LAND << 16);
                    add(prev[a], cur[a + 1], prev[a + 1], 0, M_LAND << 16);
                }
            std::swap(prev, cur);
        }
    }
    void grass(float z0, float z1, float dens, float h, float w, int seg, u64 seed, float dewP) {
        Rng r(seed, 99);
        float t = s.tanx * 1.42f, m = .35f; // wider than the view: the glass looks around the corner
        float cell = 1 / std::sqrt(dens);
        for (float z = z0; z < z1; z += cell) {
            float lim = std::max(0.f, z) * t + m;
            for (float x = -lim; x < lim; x += cell) {
                float X = x + r.f() * cell, Z = z + r.f() * cell, q = r.f(), q2 = r.f(), q3 = r.f(), q4 = r.f(), q5 = r.f(), q6 = r.f();
                if (X * X + Z * Z < .16f * .16f) continue;
                float y = s.h(X, Z);
                if (y < s.water + .02f * h) continue;
                float c = gnoise(V(X * 2.2f, 1, Z * 2.2f)), c2 = gnoise(V(X * .5f, 8, Z * .5f)), c3 = fbm(V(X * 6, 4, Z * 6), 2);
                float hh = h * (.55f + .55f * q) * (1 + .30f * c + .25f * c3);
                if (Z < .75f && std::fabs(X) < Z * .45f) hh *= mixf(.55f, 1, sstep(.3f, .75f, Z)); // nothing big in the middle of the lens
                float wind = .9f + 1.5f * gnoise(V(X * .8f, 20, Z * .8f));
                float yaw = q2 < .55f ? wind + (q3 - .5f) * 1.6f : q3 * 2 * PI;
                Blade b{clampf(.5f + .55f * c2 + .5f * (q4 - .5f)), .82f + .36f * q5, 0, z0 > 10 ? 0.f : z0 > 4 ? .3f : z0 > 1 ? .6f : 1.f};
                std::vector<std::pair<V, V>> rail;
                bool dew = q6 < dewP;
                addBlade(V(X, y - .004f, Z), hh, w * (.7f + .6f * q4), yaw, .15f + .95f * q5 * q5 + .2f * q, (q3 - .5f) * 2.2f, seg, b, r, dew ? &rail : nullptr);
                if (dew) {
                    int n = 1 + int(3 * q3);
                    for (int i = 0; i < n; i++) {
                        float u = (i == 0 && q < .6f ? .97f : .32f + .20f * i + .12f * r.f()) * seg;
                        int j = std::min(seg - 1, int(u));
                        V p = mix(rail[j].first, rail[j + 1].first, u - j), sd = mix(rail[j].second, rail[j + 1].second, u - j);
                        float R = w * (.16f + .42f * std::pow(r.f(), 2.f));
                        V nn = norm(cross(sd, rail[j + 1].first - rail[j].first));
                        if (nn.y < 0) nn = -nn;
                        ball.push_back({p + sd * V(r.r(-.5f, .5f)) + nn * V(R * .75f), R, 1.33f, 1.f, 0, r.f(), 0, V(1)});
                    }
                }
            }
        }
    }
    // daisies: bent stem, two rings of petals, a yellow dome
    void daisy(float x, float z, float h, float size, Rng& r) {
        V root(x, s.h(x, z) - .005f, z);
        std::vector<std::pair<V, V>> rail;
        addBlade(root, h, .0022f, r.r(0, 2 * PI), r.r(.05f, .35f), 0, 8, Blade{.35f, .8f, 0, .3f}, r, &rail);
        V c = rail.back().first, up = norm(norm(rail[8].first - rail[7].first) + norm(s.cam - c) * V(r.r(.25f, .9f)) + V(r.g(), 0, r.g()) * V(.18f)), u = norm(cross(up, V(.3f, .1f, 1))), v = cross(up, u);
        int n = 15 + int(r.f() * 5);
        for (int ring = 0; ring < 2; ring++)
            for (int k = 0; k < n; k++) {
                float a = (k + .5f * ring + r.r(-.18f, .18f)) * 2 * PI / n, L = size * .5f * r.r(.88f, 1.08f) * (ring ? .94f : 1.f), lift = r.r(.02f, .22f) + .10f * ring, wd = size * .072f;
                V d = u * V(std::cos(a)) + v * V(std::sin(a)), sd = cross(up, d), pl, pr;
                u32 id = u32(blade.size());
                blade.push_back({1, 1, 0, 0});
                const int m = 5;
                for (int i = 0; i <= m; i++) {
                    float t = float(i) / m, w = wd * (i == m ? .45f : .55f + .75f * std::sin(std::min(1.f, t * 1.15f) * 2.2f));
                    V p = c + d * V(size * .07f + L * t) + up * V(L * (lift * std::sin(t * 2.4f) - .10f * t * t) + .0006f * ring), l = p - sd * V(w), q = p + sd * V(w);
                    if (i) {
                        u32 pt = u32((i - 1) << 1 | (m + 1) << 8 | M_PETAL << 16);
                        add(pl, pr, q, id, pt), add(pl, q, l, id, pt | 1);
                    }
                    pl = l, pr = q;
                }
            }
        const int NA = 18, NE = 6;
        float R = size * .125f;
        auto P = [&](int a, int e) {
            float A = a * 2 * PI / NA, E = e * PI / 2 / NE;
            return c + (u * V(std::cos(A) * std::cos(E)) + v * V(std::sin(A) * std::cos(E))) * V(R) + up * V(R * .62f * std::sin(E) + .0012f);
        };
        for (int e = 0; e < NE; e++)
            for (int a = 0; a < NA; a++) add(P(a, e), P(a + 1, e), P(a + 1, e + 1), 0, M_YELLOW << 16), add(P(a, e), P(a + 1, e + 1), P(a, e + 1), 0, M_YELLOW << 16);
    }
    void daisies(int n, float z0, float z1, float h, float size, u64 seed) {
        Rng r(seed, 21);
        for (int i = 0; i < n * 20 && n > 0; i++) {
            float z = std::sqrt(r.r(z0 * z0, z1 * z1)), x = r.r(-1.f, 1.f) * z * s.tanx * 1.1f, y = s.h(x, z);
            if (y < s.water + .05f || gnoise(V(x * 1.6f, 40, z * 1.6f)) < r.r(.02f, .35f)) continue;
            daisy(x, z, h * r.r(.80f, 1.15f), size * r.r(.8f, 1.1f), r);
            n--;
        }
    }
    // tall blades with dew close to the lens, thick at both sides, few in the middle
    void tufts() {
        Rng r(7, 7);
        for (int i = 0; i < 520; i++) {
            float z = r.r(.36f, .95f), u = r.r(-1.15f, 1.15f), x = u * z * s.tanx * 1.05f, side = sstep(.25f, 1.f, std::fabs(u));
            if (r.f() > .10f + .9f * side) continue;
            float h = mixf(.10f, .235f, side * r.r(.35f, 1.f)) * r.r(.75f, 1.1f), wd = r.r(.0055f, .0105f), q = r.f();
            std::vector<std::pair<V, V>> rail;
            const int n = 16;
            addBlade(V(x, s.h(x, z) - .01f, z), h, wd, (u > 0 ? PI : 0) + r.r(-1.2f, 1.2f), .15f + .60f * q * q, r.r(-1.3f, 1.3f), n, Blade{r.r(.25f, 1.f), r.r(.85f, 1.2f), 0, .35f}, r, &rail);
            for (int k = 0; k < 4; k++) {
                float f = (.32f + .15f * k + r.r(0, .12f)) * n;
                int j = std::min(n - 1, int(f));
                V p = mix(rail[j].first, rail[j + 1].first, f - j), sd = mix(rail[j].second, rail[j + 1].second, f - j), nn = norm(cross(sd, rail[j + 1].first - rail[j].first));
                if (nn.y < 0) nn = -nn;
                float R = wd * (.09f + .36f * std::pow(r.f(), 2.5f));
                ball.push_back({p + sd * V(r.r(-.7f, .7f)) + nn * V(R * .7f), R, 1.33f, 1.f, 0, r.f(), 0, V(1)});
            }
        }
    }
    void bubble(float X, float Y, float z, float rad, int kind, u64 seed, V tint = V(1), float wall = .035f) {
        // X,Y: tangent plane position; rad: radius there
        V c = Scene::dir(X, Y) * V(z) + s.cam;
        float R = rad * z, q = Rng(seed, 3).f();
        if (kind == 1) {
            ball.push_back({c, R, 1.36f, 1.f, 1, q, 1, tint});
            ball.push_back({c, R * (1 - wall), 1.f, 1.36f, 2, q, 1, tint});
        } else ball.push_back({c, R, 1.45f, 1.f, 3, q, .35f, tint});
    }
    void turbine(float x, float z, float H, float phase, float yaw) {
        float y0 = s.h(x, z) - .05f * H;
        V o(x, y0, z), ax(std::sin(yaw), 0, -std::cos(yaw)), sd(std::cos(yaw), 0, std::sin(yaw));
        auto cone = [&](V a, V b, float ra, float rb, int n) {
            V d = norm(b - a), u = norm(cross(d, std::fabs(d.y) > .9f ? V(1, 0, 0) : V(0, 1, 0))), v = cross(d, u);
            for (int i = 0; i < n; i++) {
                float A = i * 2 * PI / n, B = (i + 1) * 2 * PI / n;
                V p = u * V(std::cos(A)) + v * V(std::sin(A)), q = u * V(std::cos(B)) + v * V(std::sin(B));
                add(a + p * V(ra), a + q * V(ra), b + q * V(rb), 0, M_WHITE << 16);
                add(a + p * V(ra), b + q * V(rb), b + p * V(rb), 0, M_WHITE << 16);
            }
        };
        V hub = o + V(0, H, 0);
        cone(o, hub, .020f * H, .011f * H, 20);
        cone(hub - ax * V(.035f * H), hub + ax * V(.03f * H), .017f * H, .017f * H, 14);
        cone(hub + ax * V(.03f * H), hub + ax * V(.055f * H), .017f * H, .003f * H, 14);
        V c = hub + ax * V(.038f * H);
        for (int k = 0; k < 3; k++) {
            float A = phase + k * 2 * PI / 3;
            V d = sd * V(std::cos(A)) + V(0, std::sin(A), 0), e = cross(d, ax);
            V pl, pr;
            const int n = 12;
            for (int i = 0; i <= n; i++) {
                float t = float(i) / n, w = H * .030f * (t < .18f ? mixf(.45f, 1.1f, t / .18f) : mixf(1.1f, .12f, std::pow((t - .18f) / .82f, .8f)));
                V p = c + d * V(t * .60f * H) + ax * V(.012f * H * t * t), tw = norm(e + ax * V(.5f * (1 - t)));
                V l = p - tw * V(w * .35f), r = p + tw * V(w * .65f);
                if (i) add(pl, pr, r, 0, M_WHITE << 16), add(pl, r, l, 0, M_WHITE << 16);
                pl = l, pr = r;
            }
        }
    }
    // a slim tower of glass: lens shaped floor plan that turns and narrows with the height, cut at a slant
    void tower(float x, float z, float H, float w, float slim, float turn, float cut) {
        const int NA = 40, NH = 28;
        float y0 = -1.5f;
        auto P = [&](int a, int k) {
            float A = a * 2 * PI / NA, t = float(k) / NH, q = w * (1 - .42f * std::pow(t, 2.2f)) * (.92f + .30f * std::sin(t * 2.6f)), T = turn + .5f * t;
            float u = q * std::cos(A), v = q * slim * std::sin(A);
            float top = H * (1 + cut * u / w);
            return V(x + u * std::cos(T) - v * std::sin(T), y0 + t * top, z + u * std::sin(T) + v * std::cos(T));
        };
        for (int k = 0; k < NH; k++)
            for (int a = 0; a < NA; a++) add(P(a, k), P(a + 1, k), P(a + 1, k + 1), 0, M_GLASS << 16), add(P(a, k), P(a + 1, k + 1), P(a, k + 1), 0, M_GLASS << 16);
        V m = (P(0, NH) + P(NA / 2, NH)) * V(.5f);
        for (int a = 0; a < NA; a++) add(P(a, NH), P(a + 1, NH), m, 0, M_WHITE << 16);
    }
    void build() {
        std::vector<Box> b(tri.size());
        for (size_t i = 0; i < b.size(); i++) b[i].add(tri[i].a), b[i].add(tri[i].a + tri[i].e1), b[i].add(tri[i].a + tri[i].e2);
        tb.build(b);
        std::vector<Tri> t(tri.size());
        for (size_t i = 0; i < t.size(); i++) t[i] = tri[tb.idx[i]];
        tri.swap(t);
        b.assign(ball.size(), Box());
        for (size_t i = 0; i < b.size(); i++) b[i].add(ball[i].c - V(ball[i].r)), b[i].add(ball[i].c + V(ball[i].r));
        bb.build(b);
        std::vector<Ball> u(ball.size());
        for (size_t i = 0; i < u.size(); i++) u[i] = ball[bb.idx[i]];
        ball.swap(u);
    }

    // ------------------------------------------------------------------------------------ light transport
    struct Hit {
        float t = 1e9f, u = 0, v = 0;
        int tri = -1, ball = -1;
        bool water = false;
    };
    Hit hit(V o, V d, float tmax = 1e9f) const {
        Hit h;
        h.t = tmax;
        tb.walk(o, d, h.t, [&](int a, int n, float& tm) {
            for (int i = a; i < a + n; i++) {
                const Tri& T = tri[i];
                V p = cross(d, T.e2);
                float det = dot(T.e1, p);
                if (std::fabs(det) < 1e-16f) continue;
                float iv = 1 / det;
                V s = o - T.a;
                float u = dot(s, p) * iv;
                if (u < 0 || u > 1) continue;
                V q = cross(s, T.e1);
                float v = dot(d, q) * iv;
                if (v < 0 || u + v > 1) continue;
                float t = dot(T.e2, q) * iv;
                if (t > 1e-5f && t < tm) tm = t, h.tri = i, h.u = u, h.v = v;
            }
            return false;
        });
        bb.walk(o, d, h.t, [&](int a, int n, float& tm) {
            for (int i = a; i < a + n; i++) {
                const Ball& B = ball[i];
                V q = o - B.c;
                float b = dot(q, d);
                V f = q - d * V(b);
                float D = B.r * B.r - dot(f, f);
                if (D <= 0) continue;
                D = std::sqrt(D);
                float eps = std::max(1e-6f, B.r * 2e-4f), t = -b - D;
                if (t < eps) t = -b + D;
                if (t > eps && t < tm) tm = t, h.ball = i, h.tri = -1;
            }
            return false;
        });
        if (d.y != 0) {
            float t = (s.water - o.y) / d.y;
            if (t > 1e-4f && t < h.t) h.t = t, h.tri = h.ball = -1, h.water = true;
        }
        return h;
    }
    bool shadow(V o, V d) const {
        bool hitAny = false;
        float tm = 1e9f;
        tb.walk(o, d, tm, [&](int a, int n, float&) {
            for (int i = a; i < a + n; i++) {
                const Tri& T = tri[i];
                V p = cross(d, T.e2);
                float det = dot(T.e1, p);
                if (std::fabs(det) < 1e-16f) continue;
                float iv = 1 / det;
                V s = o - T.a;
                float u = dot(s, p) * iv;
                if (u < 0 || u > 1) continue;
                V q = cross(s, T.e1);
                float v = dot(d, q) * iv;
                if (v < 0 || u + v > 1) continue;
                if (dot(T.e2, q) * iv > 1e-5f) return hitAny = true;
            }
            return false;
        });
        return hitAny;
    }
    V env(V d, bool spec) const {
        V c = s.sky.look(d.y < 0 ? norm(V(d.x, .002f, d.z)) : d);
        if (spec) {
            float a = dot(d, s.sun);
            if (a > .9994f) c += V(70, 66, 56) * V(sstep(.9994f, .9998f, a));
        }
        return c;
    }
    static V onb(V n, float a, float b, float c) {
        V t = norm(std::fabs(n.y) > .9f ? cross(n, V(1, 0, 0)) : cross(n, V(0, 1, 0))), u = cross(n, t);
        return t * V(a) + u * V(b) + n * V(c);
    }
    static V cosine(V n, Rng& r) {
        float a = 2 * PI * r.f(), q = std::sqrt(r.f());
        return norm(onb(n, q * std::cos(a), q * std::sin(a), std::sqrt(std::max(0.f, 1 - q * q))));
    }
    static float fresnel(float c, float n1, float n2) {
        float s2 = n1 * n1 / (n2 * n2) * (1 - c * c);
        if (s2 >= 1) return 1;
        float t = std::sqrt(1 - s2), a = (n1 * c - n2 * t) / (n1 * c + n2 * t), b = (n1 * t - n2 * c) / (n1 * t + n2 * c);
        return .5f * (a * a + b * b);
    }
    // colours of a thin film: path difference 2 n d cos
    V film(V n, float c, float seed) const {
        float th = 380 + 330 * (.5f - .5f * n.y) + 150 * fbm(V(n.x * 1.6f + seed * 40, n.y * 2.6f, n.z * 1.6f), 3);
        float ct = std::sqrt(1 - (1 - c * c) / (1.33f * 1.33f)), k = 4 * PI * 1.33f * th * ct;
        return V(.5f - .5f * std::cos(k / 640), .5f - .5f * std::cos(k / 540), .5f - .5f * std::cos(k / 450));
    }
    // the bright upper reflection of a glass ball: a cap with a clear lower edge, as if a bank of light
    // stood above and behind the viewer
    static float cap(V n) {
        float x = n.x + .10f, y = n.y;
        float out = 1 - sstep(.885f, .925f, std::sqrt(n.x * n.x + n.y * n.y));
        float low = y - (.36f + .34f * x * x - .10f * x);
        return out * sstep(-.012f, .030f, low) * mixf(.22f, 1.f, sstep(0.f, .62f, low));
    }

    struct Aux {
        float t = 1e9f;
        int kind = -1;
    };
    V trace(V o, V d, Rng& r, int depth, bool spec, Aux* aux) const {
        V L(0), T(1);
        bool prim = depth == 0;
        for (; depth < 14; depth++) {
            Hit h = hit(o, d);
            bool none = h.tri < 0 && h.ball < 0 && !h.water;
            if (aux) {
                aux->t = h.t;
                aux->kind = none ? -1 : h.water ? 10 : h.ball >= 0 ? 20 + ball[h.ball].kind : int(tri[h.tri].part >> 16);
                aux = nullptr;
            }
            if (!none && h.t > 3) {
                float f = std::exp(-(h.t - 3) / s.hazeD);
                L += T * s.haze * V(1 - f);
                if (prim) L += T * s.sky.ribbon(d) * V(.22f * sstep(6, 40, h.t)); // ribbons also float before the far land
                T *= V(f);
            }
            if (none || h.t > 900) {
                L += T * env(d, spec);
                break;
            }
            V p = o + d * V(h.t);
            if (h.ball >= 0) {
                const Ball& b = ball[h.ball];
                V n = (p - b.c) * V(1 / b.r);
                bool enter = dot(n, d) < 0;
                V nn = enter ? n : -n;
                float n1 = enter ? b.out : b.in, n2 = enter ? b.in : b.out, c = std::min(1.f, -dot(d, nn)), F = fresnel(c, n1, n2);
                V rd = norm(d + nn * V(2 * c)), FR(F);
                if (b.kind) {
                    float gl = std::min(1.f, F * 1.5f + .012f);
                    FR = V(gl) * mix(V(1), film(n, c, b.seed) * V(2.0f), b.kind == 2 ? 0.f : .42f * b.film);
                    FR = vmin(FR, V(1));
                }
                float e = n1 / n2, s2 = e * e * (1 - c * c);
                V td = s2 < 1 ? norm(d * V(e) + nn * V(e * c - std::sqrt(1 - s2))) : rd;
                if (prim && enter && (b.kind == 1 || b.kind == 3)) {
                    // first contact with a bubble: follow both ways, add the painterly parts of the look
                    prim = false;
                    L += T * FR * trace(p, rd, r, depth + 1, true, nullptr);
                    // the ball seen straight on: axes to the right, up and to the viewer
                    V bz = norm(s.cam - b.c), bx = norm(cross(V(0, 1, 0), bz)), by = cross(bz, bx);
                    V ln(-dot(n, bx), dot(n, by), dot(n, bz));
                    L += T * V(.55f, .92f, 1.f) * V((b.kind == 3 ? .55f : .66f) * cap(ln));
                    // sun light gathered on the far inner wall, seen as a soft crescent opposite of the sun
                    V away = norm(V(.45f, -.80f, .45f));
                    float cr = std::pow(clampf(dot(ln, away)), 5.f), rim = std::pow(1 - c, 1.6f);
                    L += T * (b.kind == 3 ? V(.55f, .95f, .60f) : V(.45f, .92f, .98f)) * V(cr * (.10f + .95f * rim) * 1.15f);
                    T *= (V(1) - FR) * mix(V(1), b.tint, .35f + .65f * (1 - c));
                    d = td;
                    o = p;
                    spec = true;
                    continue;
                }
                prim = false;
                float pr = clampf(lum(FR), .02f, 1);
                if (s2 >= 1 || r.f() < pr) {
                    if (s2 < 1) T *= FR * V(1 / pr);
                    d = rd;
                } else {
                    T *= (V(1) - FR) * V(1 / (1 - pr));
                    d = td;
                }
                o = p;
                continue;
            }
            prim = false;
            if (h.water) {
                float dist = h.t, a = .055f / (1 + dist * .045f), sc = 2.2f;
                V q(p.x * sc, 0, p.z * sc * 1.8f);
                float gx = 0, gz = 0;
                for (int i = 0; i < 4; i++) {
                    float fr = float(1 << i) * .55f, am = a / (1 + .55f * i) * (i > 1 && dist > 40 ? .5f : 1.f);
                    gx += am * gnoise(q * V(fr) + V(i * 9.f, 3, 1));
                    gz += am * gnoise(q * V(fr) + V(i * 5.f, 7, 33));
                }
                V n = norm(V(gx, 1, gz));
                float c = clampf(-dot(d, n), .02f, 1), F = .02f + .98f * std::pow(1 - c, 5.f);
                F = std::min(F, .80f);
                float dep = s.water - s.h(p.x, p.z);
                V body = mix(V(.14f, .74f, .72f), V(.008f, .30f, .52f), 1 - std::exp(-std::max(0.f, dep) * 1.1f));
                float sh = shadow(p + V(0, .001f, 0), s.sun) ? .55f : 1.f;
                L += T * body * V((1 - F) * .85f * sh);
                T *= V(F);
                d = norm(d + n * V(2 * c));
                if (d.y < .004f) d = norm(V(d.x, .004f, d.z));
                o = p + V(0, 1e-4f, 0);
                spec = true;
                continue;
            }
            // surfaces that scatter
            const Tri& t = tri[h.tri];
            int mat = int(t.part >> 16);
            if (mat == M_GLASS) { // curtain wall: mirrors the sky, floors as pale bands
                V n = norm(cross(t.e1, t.e2));
                if (dot(n, d) > 0) n = -n;
                float fl = p.y / .34f, fr = fl - std::floor(fl), band = sstep(.0f, .12f, fr) * sstep(.42f, .30f, fr);
                float c = clampf(-dot(n, d)), F = .30f + .70f * std::pow(1 - c, 3.f), key = clampf(dot(n, norm(V(-.6f, .35f, -.7f))));
                V m = d + n * V(2 * c);
                m.y = std::fabs(m.y) + .03f;
                V body = mix(V(.05f, .42f, .66f), V(.16f, .74f, .84f), clampf(p.y / 9)) * V(.55f + .75f * key);
                L += T * mix(body * V(1 - F) + s.sky.base(norm(m)) * V(F), V(.92f, .99f, 1.f) * V(.55f + .55f * key), band * .48f);
                L += T * V(1.6f * std::pow(clampf(dot(norm(m), norm(V(-.62f, .30f, -.72f)))), 60.f));
                break;
            }
            V ng = norm(cross(t.e1, t.e2)), n, kr, kt(0);
            float gloss = .0f, rough = .3f;
            if (mat == M_BLADE || mat == M_PETAL) {
                const Blade& b = blade[t.id];
                int seg = (t.part >> 1) & 127, ns = (t.part >> 8) & 255;
                bool half = t.part & 1;
                float across, along;
                V side;
                if (!half) across = -1 + 2 * (h.u + h.v), along = (seg + h.v) / ns, side = norm(t.e1);
                else across = -1 + 2 * h.u, along = (seg + h.u + h.v) / ns, side = norm(t.e1 - t.e2);
                if (seg == ns - 1) across = (h.u - (1 - h.u - h.v)) / std::max(.05f, 1 - h.v);
                n = norm(ng + side * V(.55f * across * (dot(ng, V(0, 1, 0)) < 0 ? -1.f : 1.f) * (dot(cross(side, ng), V(0, 1, 0)) > 0 ? 1.f : 1.f)));
                float vein = .92f + .08f * std::cos(across * 19), rib = 1 - .35f * std::exp(-across * across * 90);
                V young(.32f, .66f, .030f), old(.075f, .40f, .030f);
                V c = mix(old, young, clampf(b.hue + .30f * (along - .5f))) * V(b.val * vein);
                if (b.hue < .22f) c = mix(c, V(.05f, .34f, .11f), .45f); // some blades are cooler
                float root = mixf(.20f, 1, sstep(.05f, .65f, along));
                kr = c * V(.62f * root * (2 - rib) * .8f);
                kt = c * V(1.02f * root * rib) * V(1.05f, 1.0f, .5f);
                gloss = .040f * b.occ, rough = .34f;
                if (mat == M_PETAL) kr = V(.66f, .69f, .72f) * V(.88f + .12f * std::cos(across * 9)), kt = V(.34f, .37f, .33f), gloss = 0;
            } else if (mat == M_LAND) {
                n = s.normal(p.x, p.z);
                float dist = std::sqrt(p.x * p.x + p.z * p.z);
                float a = fbm(V(p.x * 1.1f, 2, p.z * 1.1f), 4), b2 = fbm(V(p.x * .16f, 5, p.z * .16f), 3);
                kr = mix(V(.13f, .46f, .025f), V(.40f, .72f, .035f), clampf(.5f + .5f * a + .9f * b2));
                kr = kr * V(dist < 12 ? .55f : .80f);
                float bank = p.y - s.water;
                kr = mix(V(.50f, .55f, .30f), kr, sstep(.0f, .10f, bank + .05f * a));
            } else {
                n = ng;
                kr = mat == M_YELLOW ? V(.95f, .60f, .02f) * V(.75f + .25f * gnoise(p * V(1500))) : V(.82f, .85f, .87f);
                gloss = .05f, rough = .25f;
            }
            if (dot(ng, d) > 0) ng = -ng;
            if (dot(n, ng) < 0) n = -n;
            if (dot(n, d) > 0) n = norm(n - d * V(1.02f * dot(n, d)));
            V op = p + ng * V(1e-4f + 1e-5f * h.t), om = p - ng * V(1e-4f + 1e-5f * h.t);
            // the sun, and far away the shadows of small clouds that drift over the land
            float cloudy = 1;
            if (h.t > 8 || p.z > 12) cloudy = 1 - .62f * sstep(12, 24, p.z) * sstep(-.02f, .22f, fbm(V(p.x * .050f + 3, 7, p.z * .075f), 2));
            V ls = norm((mat == M_WHITE ? norm(V(-.55f, .55f, -.65f)) : mat >= M_PETAL ? norm(V(-.35f, .80f, -.30f)) : s.sun) + V(r.g(), r.g(), r.g()) * V(.012f)); // turbines and flowers are lit from the front, like the clouds
            float nl = dot(n, ls), gl = dot(ng, ls);
            if (gl > 0 ? nl > 0 : lum(kt) > 0) {
                if (!shadow(gl > 0 ? op : om, ls)) {
                    if (gl > 0) {
                        L += T * s.sunE * kr * V(cloudy * nl / PI);
                        if (gloss > 0) {
                            V hv = norm(ls - d);
                            float nh = clampf(dot(n, hv)), a2 = rough * rough;
                            a2 *= a2;
                            float D = a2 / (PI * std::pow(nh * nh * (a2 - 1) + 1, 2.f)), F = gloss + (1 - gloss) * std::pow(1 - clampf(-dot(d, hv)), 5.f);
                            float nv = std::max(.08f, -dot(n, d)), kk = rough * rough * .5f;
                            float G = 1 / ((nl * (1 - kk) + kk) * (nv * (1 - kk) + kk) * 4);
                            L += T * s.sunE * V(std::min(8.f, D * F * G * nl) * .8f);
                        }
                    } else L += T * s.sunE * kt * V(cloudy * (std::fabs(nl) * .9f / PI + .06f));
                }
            }
            if (depth >= 3) break;
            if (mat == M_WHITE) L += T * V(.16f, .20f, .24f);
            // next direction
            float pk = lum(kr), pt = lum(kt), pg = 0;
            if (gloss > 0) {
                float F = gloss + (1 - gloss) * std::pow(1 - clampf(-dot(n, d)), 5.f) * .7f;
                pg = .25f;
                if (r.f() < pg) {
                    T *= V(F / pg);
                    V m = norm(n + V(r.g(), r.g(), r.g()) * V(rough * .28f));
                    d = norm(d - m * V(2 * dot(d, m)));
                    if (dot(d, ng) < 0) d = norm(d - ng * V(1.9f * dot(d, ng)));
                    o = op;
                    spec = false;
                    continue;
                }
                T *= V((1 - F) / (1 - pg));
            }
            float q = pt / (pk + pt);
            if (r.f() < q) T *= kt * V(1 / q), d = cosine(-n, r), o = om;
            else T *= kr * V(1 / (1 - q)), d = cosine(n, r), o = op;
            spec = false;
            float m = std::max(T.x, std::max(T.y, T.z));
            if (depth > 1) {
                float pc = clampf(m * 1.4f, .05f, 1);
                if (r.f() > pc) break;
                T *= V(1 / pc);
            }
        }
        if (depth >= 14) L += T * V(.10f, .34f, .16f); // light that got lost between drops
        return L;
    }
};

static void populate(World& w) {
    w.land();
    if (w.s.details) {
        w.grass(-.5f, .15f, 1500, .060f, .0060f, 4, 1, 0);
        w.grass(.15f, 1.6f, 11000, .092f, .0056f, 8, 2, .16f);
        w.tufts();
        w.grass(1.6f, 4.2f, 6500, .095f, .0064f, 5, 3, .05f);
        w.grass(4.2f, 11, 1500, .11f, .011f, 3, 4, 0);
        w.grass(11, 30, 260, .17f, .026f, 3, 5, 0);
        w.grass(30, 85, 34, .34f, .075f, 2, 6, 0);
        w.daisies(80, .72f, 3.2f, .110f, .034f, 5);
        w.turbine(-27.5f, 58, 9.4f, .35f, .35f);
        w.turbine(-34.5f, 62, 9.0f, 1.2f, .30f);
        w.turbine(-21.0f, 70, 8.6f, .9f, .40f);
        w.turbine(35.5f, 70, 9.4f, .1f, .1f);
        w.tower(-14.5f, 104, 9.5f, 1.25f, .50f, .4f, .16f);
        w.tower(-11.2f, 108, 14.0f, 1.45f, .55f, -.3f, .12f);
        w.tower(-7.6f, 102, 7.5f, 1.35f, .60f, .9f, -.14f);
        w.tower(-4.6f, 110, 11.5f, 1.20f, .45f, .1f, -.18f);
        w.tower(-17.8f, 110, 6.5f, 1.30f, .60f, .2f, .10f);
        w.tower(-1.4f, 106, 5.6f, 1.30f, .55f, -.5f, .15f);
    } else {
        w.grass(-1, 1, 1200, .070f, .0065f, 4, 1, 0);
        w.grass(1, 7, 5200, .145f, .0085f, 7, 2, .08f);
        w.grass(7, 18, 900, .14f, .016f, 3, 4, 0);
        w.grass(18, 60, 110, .22f, .042f, 3, 5, 0);
        w.grass(60, 115, 16, .45f, .12f, 2, 6, 0);
        w.daisies(60, 2.4f, 5.5f, .175f, .050f, 5);
        w.turbine(20.5f, 40, 5.8f, 1.0f, .25f);
        w.turbine(25.5f, 43, 6.0f, 1.3f, .20f);
        w.turbine(14.6f, 50, 5.4f, .80f, .3f);
        w.tower(-13.2f, 128, 9.0f, 1.25f, .50f, .4f, .16f);
        w.tower(-9.6f, 132, 12.5f, 1.40f, .55f, -.3f, .12f);
        w.tower(-6.2f, 126, 7.6f, 1.30f, .60f, .9f, -.14f);
        w.tower(-3.0f, 134, 10.2f, 1.20f, .45f, .1f, -.18f);
    }
    if (w.s.details) {
        // X, Y (0 = horizon, 1 unit = 2310 px at 2560), distance, radius
        w.bubble(.468f, .262f, 1.00f, .112f, 1, 1, V(.80f, .97f, 1.f));
        w.bubble(-.488f, .012f, .86f, .088f, 1, 2, V(.80f, .98f, .98f));
        w.bubble(-.157f, .060f, 1.05f, .038f, 3, 3, V(.85f, 1.f, .97f));
        w.bubble(-.325f, .318f, 1.35f, .050f, 1, 4, V(.82f, .97f, 1.f));
        w.bubble(.120f, .335f, 1.50f, .034f, 1, 5, V(.82f, .97f, 1.f));
        w.bubble(.215f, -.045f, .95f, .044f, 3, 6, V(.85f, 1.f, .95f));
        w.bubble(.515f, .010f, .92f, .037f, 3, 7, V(.85f, 1.f, .95f));
        w.bubble(-.520f, .285f, 1.60f, .025f, 1, 8);
        w.bubble(-.120f, .225f, 1.50f, .020f, 1, 9);
        w.bubble(.262f, .375f, 1.40f, .018f, 1, 10);
        w.bubble(-.118f, -.004f, 1.10f, .018f, 1, 11);
        w.bubble(.050f, .110f, 1.70f, .024f, 1, 12);
        w.bubble(.330f, .120f, 1.60f, .030f, 1, 13);
        w.bubble(-.052f, .385f, 1.70f, .012f, 1, 14);
        w.bubble(.360f, .330f, 1.80f, .010f, 1, 15);
        w.bubble(-.300f, -.055f, .90f, .020f, 3, 16);
        w.bubble(-.395f, .125f, 1.80f, .013f, 1, 17);
        Rng r(31, 4);
        for (int i = 0, k = 0; k < 64 && i < 4000; i++) {
            float t = r.f(), X = mixf(-.47f, .50f, t), Y = mixf(.02f, .33f, t) + .10f * std::sin(t * 5.2f + .5f) + r.g() * .062f, R = .0022f + .0125f * std::pow(r.f(), 3.2f), z = r.r(1.2f, 1.9f);
            X += r.g() * .03f;
            V c = Scene::dir(X, Y);
            bool ok = Y > -.03f && len(Scene::dir(-.147f, .355f) - c) > .05f; // not before the sun
            for (size_t j = 0; j < w.ball.size() && ok; j++)
                if (w.ball[j].kind == 1 || w.ball[j].kind == 3) {
                    V q = w.ball[j].c - w.s.cam;
                    ok = len(norm(q) - c) > w.ball[j].r / len(q) + R * 1.6f;
                }
            if (ok) w.bubble(X, Y, z, R, k % 9 == 4 ? 3 : 1, 100 + k), k++;
        }
    } else {
        w.bubble(-.500f, .150f, 5.0f, .040f, 1, 1, V(.82f, .97f, 1.f));
        w.bubble(-.440f, .432f, 6.0f, .022f, 1, 2);
        w.bubble(.496f, .372f, 5.5f, .048f, 1, 3, V(.82f, .97f, 1.f));
        w.bubble(.405f, .438f, 6.0f, .015f, 1, 4);
        w.bubble(.528f, .150f, 5.0f, .018f, 1, 5);
        w.bubble(-.300f, .452f, 6.5f, .010f, 1, 6);
        w.bubble(-.470f, .040f, 4.5f, .014f, 1, 7);
        w.bubble(.250f, .055f, 7.0f, .012f, 1, 8);
        w.bubble(.130f, .446f, 6.5f, .012f, 1, 9);
    }
    w.build();
}

int main(int c, char** v) {
    if (c < 7 || strcmp(v[1], "render")) return printf("aero render <home|details> <width> <spp> <seed> <out.bin> [tmp dir]\n"), 1;
    World w;
    int W = atoi(v[3]), H = W * 9 / 16, spp = atoi(v[4]), seed = atoi(v[5]);
    w.s = makeScene(!strcmp(v[2], "details"), W, true, c > 7 ? v[7] : ".");
    populate(w);
    fprintf(stderr, "%zu triangles, %zu balls\n", w.tri.size(), w.ball.size());
    Img o, ax;
    o.init(W, H);
    ax.init(W, H);
    float th = w.s.tanx * H / W;
    int B = 16;
    parallel(((H + B - 1) / B) * ((W + B - 1) / B), [&](int k) {
        int bx = k % ((W + B - 1) / B) * B, by = k / ((W + B - 1) / B) * B;
        for (int y = by; y < std::min(H, by + B); y++)
            for (int x = bx; x < std::min(W, bx + B); x++) {
                // the work goes where it is needed: plain sky is smooth after a few samples, grass needs some, glass most
                V sum(0), a(0);
                int n = 0, sky = 0, matt = 0, want = spp;
                V lo(1e9f), hi(-1e9f);
                for (int i = 0; i < want; i++) {
                    Rng r(u64(y) * W + x, u64(seed) * 100003 + i);
                    // golden ratio sequences, shifted per pixel and pass
                    Rng q0(u64(y) * W + x, u64(seed) * 100003 + 99991);
                    float jx = q0.f() + i * .7548777f, jy = q0.f() + i * .5698403f;
                    jx -= std::floor(jx), jy -= std::floor(jy);
                    // tent filter
                    auto tent = [](float u) { return u < .5f ? std::sqrt(2 * u) - 1 : 1 - std::sqrt(2 - 2 * u); };
                    float px = x + .5f + tent(jx) * .85f, py = y + .5f + tent(jy) * .85f;
                    V d = Scene::dir((px / W * 2 - 1) * w.s.tanx, (1 - py / H * 2) * th + w.s.shift);
                    float A = 2 * PI * r.f(), R = w.s.aperture * std::sqrt(r.f());
                    V l(R * std::cos(A), R * std::sin(A), 0);
                    V f = d * V(w.s.focus / d.z);
                    World::Aux q;
                    V col = w.trace(w.s.cam + l, norm(f - l), r, 0, true, &q);
                    float m = std::max(col.x, std::max(col.y, col.z)), cl = q.kind >= 20 ? 30.f : 9.f;
                    if (!(m >= 0)) col = V(0);
                    else if (m > cl) col = col * V(cl / m);
                    sum += col;
                    lo = vmin(lo, col), hi = vmax(hi, col);
                    a += V(q.kind < 0 ? 1.f : 0.f, q.kind >= 21 ? 1.f : 0.f, std::min(200.f, q.t));
                    n++, sky += q.kind < 0, matt += q.kind == M_BLADE || q.kind == M_LAND;
                    if (n == (spp + 1) / 3 && sky == n && hi.x - lo.x < .012f && hi.y - lo.y < .012f && hi.z - lo.z < .012f) break;
                    if (n == (spp + 1) / 2 && matt == n) break;
                }
                o.at(x, y) = sum * V(1.f / n);
                ax.at(x, y) = a * V(1.f / n);
            }
    });
    o.save(v[6]);
    ax.save(std::string(v[6]) + ".aux");
}
