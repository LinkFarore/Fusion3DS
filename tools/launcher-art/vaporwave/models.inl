// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

// Procedural models: Ionic column, entablature, arch, palm, islet, solids. Included by vapor.cpp.
using Pr = vector<std::array<float, 2>>;
static std::function<V(V)> at(V o, float s = 1, float yaw = 0) { return [=](V p) { return rotY(p * s, yaw) + o; }; }

static Mesh shaft(float R, float h, int flutes, int nv, float cut = 9) { // fluted, with entasis; cut: broken off above that height
    static const float X[8] = {0, .11f, .17f, .30f, .50f, .70f, .83f, .89f};
    Mesh m; int nu = flutes * 8;
    for (int j = 0; j <= nv; j++) {
        float t = j / (float)nv; t = t < .5f ? .5f * std::pow(2 * t, 1.7f) : 1 - .5f * std::pow(2 - 2 * t, 1.7f); // denser at the ends
        for (int i = 0; i <= nu; i++) {
            float a = 2 * PI * (i / 8 + X[i % 8]) / flutes, x = X[i % 8]; float hh = h;
            if (cut < h) hh = cut + .16f * R / .3f * (perlin({std::cos(a) * 1.7f, std::sin(a) * 1.7f, 3.3f}) + .35f * perlin({std::cos(a) * 5, std::sin(a) * 5, 1.3f}));
            float y = t * hh, k = y / h, r = R * (1 - .15f * std::pow(k, 1.7f)), e = std::min(y, h - y) / (R * .30f);
            float w = e < .35f ? 0 : e > 1.35f ? 1 : std::sqrt(std::max(0.f, 1 - (1.35f - e) * (1.35f - e))), q = (x - .5f) / .39f, dep = std::fabs(q) < w ? .088f * std::sqrt(w * w - q * q) : 0;
            float fl = e < .35f ? .07f * (1 - e / .35f) * (1 - e / .35f) : 0; r *= 1 - dep + fl; m.v({r * std::cos(a), y, r * std::sin(a)}, a, y);
        }
    }
    for (int j = 0; j < nv; j++) for (int i = 0; i < nu; i++) { int a = j * (nu + 1) + i; m.quad(a, a + nu + 1, a + nu + 2, a + 1); }
    if (cut < h) { // rough broken top
        int c = m.v({0, cut + .05f * R, 0}), o = nv * (nu + 1), pr = o; vector<V> rim(m.p.begin() + o, m.p.begin() + o + nu + 1);
        for (int k = 1; k < 5; k++) { int b = (int)m.p.size(); for (int i = 0; i <= nu; i++) { V p = rim[i]; float f = 1 - k / 5.f; m.v({p.x * f, mix(cut, p.y, f) + .10f * R * perlin(V{p.x * f, 0, p.z * f} * (6 / R * .3f)), p.z * f}); } for (int i = 0; i < nu; i++) m.quad(pr + i, b + i, b + i + 1, pr + i + 1); pr = b; }
        for (int i = 0; i < nu; i++) m.f.push_back({pr + i, c, pr + i + 1});
    }
    return m;
}
static Mesh tube(const vector<V>& c, const vector<float>& r, int seg, V up, float flat = 1) {
    Mesh m; int n = (int)c.size();
    for (int j = 0; j < n; j++) { V t = norm(c[std::min(j + 1, n - 1)] - c[std::max(j - 1, 0)]), b = norm(cross(t, up)), u = cross(b, t);
        for (int i = 0; i <= seg; i++) { float a = 2 * PI * i / seg; m.v(c[j] + b * (r[j] * std::cos(a)) + u * (r[j] * flat * std::sin(a)), i / (float)seg, j / (n - 1.f)); } }
    for (int j = 0; j + 1 < n; j++) for (int i = 0; i < seg; i++) { int a = j * (seg + 1) + i; m.quad(a, a + 1, a + seg + 2, a + seg + 1); }
    return m;
}
static Mesh ellipsoid(V r, int n) { Mesh m; grid(m, n * 2, n, [&](float u, float v) { float a = u * 2 * PI, b = (v - .5f) * PI; return V{r.x * std::cos(a) * std::cos(b), r.y * std::sin(b), r.z * std::sin(a) * std::cos(b)}; }); return m; }

static void ionicCapital(V o, float R, int q) { // R: radius of the shaft's top; the volutes look along z
    Pr p; p.push_back({.99f, -.02f}); arc(p, 1.0f, .07f, .075f, .07f, -90, 90, 8); p.push_back({1.0f, .16f}); p.push_back({1.03f, .16f}); arc(p, 1.02f, .52f, .36f, .34f, -90, 0, 10); p.push_back({1.38f, .6f});
    put(revolve(p, 24 * q), at(o, R), M_MARBLE);
    Mesh egg = ellipsoid({.115f, .175f, .085f}, 6 * q);
    for (int i = 0; i < 18; i++) { float a = 2 * PI * (i + .5f) / 18; put(egg, [=](V v) { v = rotY(v, .0f); v = {v.x, v.y * .94f + v.z * .5f, v.z}; V w = rotY(v + V{0, .36f, 1.27f}, a); return w * R + o; }, M_MARBLE, 80); }
    const float cx = 1.40f, cy = .27f, rv = .62f, b = .112f, turns = 2.62f, zf = 1.02f;
    auto spir = [&](float t) { return rv * std::exp(-b * t); };
    for (int s = -1; s <= 1; s += 2) {
        Mesh bol; const int nu = 64; // the roll between the two faces
        grid(bol, nu, 14, [&](float u, float v) { float t = u * 2 * PI, r = spir(t), z = mix(-1.f, 1.f, v), w = 1 - .20f * std::pow(std::max(0.f, std::cos(z * PI / 2)), .8f); if (std::fabs(z) < .16f) w += .07f; r *= w * .97f; return V{s * (cx + r * std::sin(t)), cy + r * std::cos(t), z * zf}; }, s < 0);
        put(bol, at(o, R), M_MARBLE);
        for (int f = -1; f <= 1; f += 2) {
            vector<V> c; vector<float> r; int n = 60 * q; for (int i = 0; i <= n; i++) { float t = turns * 2 * PI * i / n, k = spir(t); c.push_back({s * (cx + k * std::sin(t) * .95f), cy + k * std::cos(t) * .95f, f * zf}); r.push_back(.020f + .062f * k / rv); }
            put(tube(c, r, 8, {0, 0, 1}, .95f), at(o, R), M_MARBLE);
            put(ellipsoid({.105f, .105f, .09f}, 7), at(o + V{s * cx, cy, f * zf} * R, R), M_MARBLE);
            Mesh fan; int ce = fan.v({s * cx, cy, f * (zf - .055f)}); for (int i = 0; i <= 48; i++) { float t = 2 * PI * i / 48.f, k = spir(t); fan.v({s * (cx + k * std::sin(t)), cy + k * std::cos(t), f * (zf - .012f)}); } for (int i = 0; i < 48; i++) fan.f.push_back({ce, ce + 1 + i, ce + 2 + i});
            put(fan, at(o, R), M_MARBLE);
        }
    }
    put(roundBox({cx, .125f, zf - .03f}, .03f), at(o + V{0, .745f, 0} * R, R), M_MARBLE);
    for (int f = -1; f <= 1; f += 2) for (int k = 0; k < 2; k++) put(roundBox({cx, .030f, .05f}, .028f), at(o + V{0, k ? .853f : .625f, f * (zf - .01f)} * R, R), M_MARBLE);
    Pr ab{{1.40f, 0}, {1.42f, .02f}, {1.45f, .07f}, {1.52f, .115f}, {1.57f, .13f}, {1.57f, .20f}, {1.55f, .22f}};
    Mesh a; for (auto& e : ab) for (int i = 0; i < 4; i++) { float sx = i == 0 || i == 3 ? -1.f : 1.f, sz = i < 2 ? -1.f : 1.f; a.v({sx * e[0], e[1], sz * (e[0] - .28f)}); }
    for (int j = 0; j + 1 < (int)ab.size(); j++) for (int i = 0; i < 4; i++) { int k = (i + 1) % 4; a.quad(j * 4 + i, j * 4 + 4 + i, j * 4 + 4 + k, j * 4 + k); }
    int tp = 4 * ((int)ab.size() - 1); a.quad(tp + 3, tp + 2, tp + 1, tp); a.quad(0, 1, 2, 3); put(a, at(o + V{0, .87f, 0} * R, R), M_MARBLE, 30);
}
constexpr float CAPITAL = 1.09f * .85f; // height of the capital in shaft radii
static void atticBase(V o, float R, int seg) {
    put(roundBox({1.40f, .17f, 1.40f}, .02f), at(o + V{0, .17f, 0} * R, R), M_MARBLE);
    Pr p; p.push_back({1.1f, .34f}); arc(p, 1.18f, .47f, .20f, .13f, -90, 90, 12); p.push_back({1.17f, .60f}); p.push_back({1.17f, .63f}); arc(p, 1.18f, .73f, .10f, .10f, -100, -260, 8); p.push_back({1.15f, .83f}); p.push_back({1.15f, .86f}); arc(p, 1.10f, .945f, .13f, .085f, -90, 90, 10); p.push_back({1.09f, 1.03f}); p.push_back({1.075f, 1.07f});
    put(revolve(p, seg), at(o, R), M_MARBLE);
}
static float column(V o, float R, float h, int q) { // returns the height of the top
    atticBase(o, R, 48 * q); float b = 1.05f * R, s = h - b - CAPITAL * R;
    put(shaft(R, s, 24, 26 * q), at(o + V{0, b, 0}), M_MARBLE, 34); ionicCapital(o + V{0, b + s, 0}, R * .85f, q); return o.y + h;
}
// beam with mouldings along z from z0 to z1, w: half width of its lowest band
static float entablature(float x, float y, float w, float z0, float z1, int dent) {
    const float k = w; Pr p{{1, 0}, {1, .42f}, {1.05f, .44f}, {1.05f, .86f}, {1.10f, .88f}, {1.10f, 1.30f}, {1.14f, 1.33f}, {1.20f, 1.42f}, {1.24f, 1.44f}, {1.24f, 1.52f}, {1.06f, 1.53f}, {1.06f, 2.35f}, {1.12f, 2.38f}, {1.18f, 2.48f}, {1.18f, 2.86f}, {1.42f, 2.88f}, {1.50f, 2.97f}, {1.86f, 2.99f}, {1.88f, 3.02f}, {1.88f, 3.30f}, {1.92f, 3.33f}, {1.95f, 3.42f}, {2.05f, 3.55f}, {2.16f, 3.62f}, {2.16f, 3.72f}};
    Mesh m; int n = (int)p.size();
    for (auto& e : p) { m.v({x + e[0] * k, y + e[1] * k, z0}); m.v({x + e[0] * k, y + e[1] * k, z1}); m.v({x - e[0] * k, y + e[1] * k, z1}); m.v({x - e[0] * k, y + e[1] * k, z0}); }
    for (int j = 0; j + 1 < n; j++) for (int i = 0; i < 4; i++) { int l = (i + 1) % 4; m.quad(4 * j + i, 4 * j + 4 + i, 4 * j + 4 + l, 4 * j + l); }
    m.quad(0, 1, 2, 3); m.quad(4 * n - 1, 4 * n - 2, 4 * n - 3, 4 * n - 4); put(m, [](V v) { return v; }, M_MARBLE, 30);
    float st = (z1 - z0) / dent; Mesh d = roundBox({.11f * k, .155f * k, st * .31f}, .012f * k, 2);
    for (int i = 0; i < dent; i++) for (int s = -1; s <= 1; s += 2) put(d, at({x + s * 1.28f * k, y + 2.68f * k, z0 + (i + .5f) * st}), M_MARBLE, 30);
    return y + 3.72f * k;
}
static void archway(V o, float half, float spring, float w, float yaw) { // free-standing round arch on two piers, w: half thickness
    auto X = at(o, 1, yaw); float pw = w * 1.15f;
    for (int s = -1; s <= 1; s += 2) { V c{s * (half + pw), 0, 0}; auto Y = [=](V v) { return X(v + c); };
        put(roundBox({pw, spring * .5f, w}, .02f), [=](V v) { return Y(v + V{0, spring * .5f, 0}); }, M_MARBLE);
        put(roundBox({pw * 1.22f, spring * .055f, w * 1.22f}, .03f), [=](V v) { return Y(v + V{0, spring * .055f, 0}); }, M_MARBLE);
        for (int k = 0; k < 3; k++) put(roundBox({pw * (1.08f + .09f * k), w * .10f, w * (1.08f + .09f * k)}, .02f), [=](V v) { return Y(v + V{0, spring - w * (.5f - .2f * k), 0}); }, M_MARBLE); }
    Pr s{{0, 1}, {.42f, 1}, {.44f, 1.07f}, {.86f, 1.07f}, {.90f, 1.14f}, {1.05f, 1.22f}, {1.15f, 1.22f}, {1.15f, -1.22f}, {1.05f, -1.22f}, {.90f, -1.14f}, {.86f, -1.07f}, {.44f, -1.07f}, {.42f, -1}, {0, -1}, {0, 1}}; int n = (int)s.size() - 1; Mesh m; const int N = 72;
    for (int j = 0; j <= N; j++) { float a = PI * j / N; for (int i = 0; i <= n; i++) { float r = half + s[i][0] * pw * 1.9f; m.v({r * std::cos(a), spring + r * std::sin(a), s[i][1] * w * .98f}); } }
    for (int j = 0; j < N; j++) for (int i = 0; i < n; i++) { int a = j * (n + 1) + i; m.quad(a, a + n + 1, a + n + 2, a + 1); }
    put(m, X, M_MARBLE, 30); Mesh key = roundBox({pw * .46f, pw * 1.2f, w * 1.36f}, .03f); for (auto& v : key.p) v.x *= 1 + .22f * v.y / pw; put(key, [=](V v) { return X(v + V{0, spring + half + pw * 1.05f, 0}); }, M_MARBLE);
}
static void palm(V o, float h, V lean, float size, uint32_t seed, int fr = 26, float low = -.55f, float bend = 1) {
    Rand R{seed}; vector<V> c; vector<float> r; int n = (int)(h / .035f);
    for (int i = 0; i <= n; i++) { float t = i / (float)n, y = t * h, k = y / .17f; k -= std::floor(k); V p = o + V{0, y, 0} + lean * (std::pow(t, 1.8f)) + V{.05f * std::sin(t * 7 + seed), 0, .04f * std::cos(t * 5 + seed)} * (t * h * .3f);
        c.push_back(p); r.push_back(size * (mix(.105f, .062f, std::pow(t, .6f)) + .10f * std::exp(-t * 26) + .012f * (1 - k)) * (1 + .15f * std::exp(-std::pow((t - .97f) / .03f, 2.f)))); }
    put(tube(c, r, 18, {.3f, .1f, 1}), [](V v) { return v; }, M_TRUNK, 60); V top = c.back();
    Mesh nut = ellipsoid({.085f, .10f, .085f}, 8); for (int i = 0; i < 6; i++) { float a = i * 1.05f + seed; put(nut, at(top + V{.14f * std::cos(a), -.10f - .05f * (i & 1), .14f * std::sin(a)} * size, size), M_TRUNK, 80); }
    Mesh lf;
    for (int f = 0; f < fr; f++) {
        float q = (f + .5f) / fr, az = f * 2.39996f + R.r(-.2f, .2f), el = mix(1.25f, low, std::pow(q, .85f)) + R.r(-.1f, .1f), L = size * mix(1.75f, 2.35f, std::sin(q * PI * .8f)) * R.r(.88f, 1.1f), drop = bend * mix(1.0f, 1.9f, q) * R.r(.85f, 1.15f);
        vector<V> sp; V p = top, hd{std::cos(az), 0, std::sin(az)}; const int K = 30; float tw = R.r(-.35f, .35f);
        for (int i = 0; i <= K; i++) { sp.push_back(p); float t = i / (float)K, e = el - drop * (t * .35f + t * t * .75f); p = p + (hd * std::cos(e) + V{0, 1, 0} * std::sin(e)) * (L / K); }
        vector<float> rr; for (int i = 0; i <= K; i++) rr.push_back(size * mix(.020f, .003f, i / (float)K)); Mesh st = tube(sp, rr, 5, norm(cross(hd, {0, 1, 0}))); lf.add(st, [](V v) { return v; });
        const int M = 62; for (int i = 0; i < M; i++) for (int s = -1; s <= 1; s += 2) {
            float t = mix(.09f, 1.f, (i + .5f + R.r(-.3f, .3f)) / M), x = t * K; int j = std::min((int)x, K - 1); V b = mix(sp[j], sp[j + 1], x - j), T1 = norm(sp[j + 1] - sp[j]), side1 = norm(cross(T1, V{0, 1, 0} + hd * .001f)), up = cross(side1, T1);
            float roll = tw * t; V S1 = side1 * std::cos(roll) + up * std::sin(roll); float ll = size * .56f * std::pow(std::max(0.f, std::sin(PI * std::pow(clampf(t * .93f + .07f, 0, 1), .62f))), .7f) * R.r(.86f, 1.1f) + .03f, fw = mix(.55f, 1.35f, t);
            V dir = norm(S1 * (float)s * std::cos(fw) + T1 * std::sin(fw) + up * .30f), wd = norm(cross(dir, up)) * (size * .017f); V a = b; int o1 = -1; const int G = 5;
            for (int g = 0; g <= G; g++) { float u = g / (float)G, w = std::sin(PI * std::min(.98f, .22f + .78f * u)) * 1.05f + .02f; int k = lf.v(a + wd * w, u, q); lf.v(a - wd * w, u, q); if (o1 >= 0) lf.quad(o1, o1 + 1, k + 1, k); o1 = k; dir = norm(dir + V{0, -.20f - .14f * q, 0} * (.55f + u)); a = a + dir * (ll / G); }
        }
    }
    put(lf, [](V v) { return v; }, M_LEAF, 60);
}
static void islet(V o, V r, uint32_t seed, int stones = 7) { // a flat sandbar that slips under the water, with wind ripples and a few stones
    Mesh m; grid(m, 220, 70, [&](float u, float v) { float a = u * 2 * PI, c = std::cos(a), s = std::sin(a), n = 1 + .30f * fbm({c * 1.3f + seed, s * 1.3f, 2.2f}, 3), x = c * v * n * r.x, z = s * v * n * r.z;
        float h = std::pow(std::max(0.f, 1 - v * v), 1.25f) * (1 + .55f * perlin({x * .8f, seed + .5f, z * .8f})) + .035f * perlin({x * 2.6f, 4, z * 7.f}) * (1 - v); return V{o.x + x, o.y - .06f + r.y * h, o.z + z}; }, true); put(m, [](V v) { return v; }, M_ROCK, 70);
    Rand R{seed * 77 + 5}; for (int i = 0; i < stones; i++) { float a = R.r(0, 2 * PI), q = R.r(.55f, .92f), k = R.r(.10f, .30f); Mesh e = ellipsoid({1, .62f, .8f}, 18); for (auto& p : e.p) p = p * (1 + .30f * fbm(p * 1.4f + V{i * 3.f, 0, (float)seed}, 3)); put(e, at({o.x + std::cos(a) * q * r.x, o.y + .10f * r.y, o.z + std::sin(a) * q * r.z}, k, a), M_STONE, 50); }
}
static void cone(V o, float r, float h, V up, float spin) { Pr p; p.push_back({0, 0}); arc(p, r - .05f * r, .05f * r, .05f * r, .05f * r, -90, 30, 6); for (int i = 1; i <= 24; i++) p.push_back({mix(r * .99f, .03f * r, i / 24.f), mix(.07f * r, h, i / 24.f)}); arc(p, 0, h, .03f * r, .03f * r, 20, 90, 5); Mesh m = revolve(p, 168);
    for (size_t i = 0; i < m.p.size(); i++) m.uv[i][1] = m.p[i].y / h; V t, b; up = norm(up); basis(up, t, b); put(m, [=](V v) { v = rotY(v, spin); return o + t * v.x + up * (v.y - h * .4f) + b * v.z; }, M_CONE); }
static void torus(V o, float R, float r, V up, int mat) { Mesh m; grid(m, 220, 72, [&](float u, float v) { float a = u * 2 * PI, b = v * 2 * PI; return V{(R + r * std::cos(b)) * std::cos(a), r * std::sin(b), (R + r * std::cos(b)) * std::sin(a)}; }); V t, b; up = norm(up); basis(up, t, b); put(m, [=](V v) { return o + t * v.x + up * v.y + b * v.z; }, mat, 60); }
static void slab(V lo, V hi, float r, int mat) { V h = (hi - lo) * .5f, c = (hi + lo) * .5f; put(roundBox(h, r), at(c), mat); }
static void urn(V o, float r, float h, uint32_t seed) { // a cycad in a marble urn
    Pr p; p.push_back({.0f, 0}); p.push_back({.62f, 0}); arc(p, .62f, .05f, .05f, .05f, -90, 90, 6); p.push_back({.50f, .12f}); arc(p, .50f, .20f, .09f, .07f, 250, 110, 8); arc(p, .46f, .72f, .50f, .45f, -85, 0, 16); p.push_back({.95f, .80f}); arc(p, 1.0f, .90f, .09f, .07f, -90, 90, 10); p.push_back({.90f, .96f}); p.push_back({.86f, .90f}); p.push_back({0, .90f});
    for (auto& e : p) { e[0] *= r; e[1] *= h; } put(revolve(p, 96), at(o), M_MARBLE, 34); palm(o + V{0, h * .86f, 0}, .20f, {0, 0, 0}, .62f, seed, 30, .28f, .74f);
}
