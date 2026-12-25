// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

// Vaporwave launcher theme: the renderer of the pictures. Not part of the emulator's build.
// A small path tracer (triangle BVH, analytic spheres and sea, volumetric clouds baked into sky maps)
// and the procedural models of the scene. Everything in the pictures comes from this file.
// It is compiled and run by build.py, see the run note there.
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <string>
#include <thread>
#include <vector>
using std::vector;
constexpr float PI = 3.14159265358979f;

// ------------------------------------------------------------------ math
struct V {
    float x = 0, y = 0, z = 0;
};
static inline V operator+(V a, V b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
static inline V operator-(V a, V b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
static inline V operator-(V a) { return {-a.x, -a.y, -a.z}; }
static inline V operator*(V a, float s) { return {a.x * s, a.y * s, a.z * s}; }
static inline V operator*(V a, V b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }
static inline V operator/(V a, float s) { return a * (1.f / s); }
static inline V& operator+=(V& a, V b) { return a = a + b; }
static inline float dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static inline V cross(V a, V b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
static inline float len(V a) { return std::sqrt(dot(a, a)); }
static inline V norm(V a) { return a / std::max(1e-20f, len(a)); }
static inline float clampf(float x, float a, float b) { return x < a ? a : x > b ? b : x; }
static inline float sat(float x) { return clampf(x, 0, 1); }
static inline float mix(float a, float b, float t) { return a + (b - a) * t; }
static inline V mix(V a, V b, float t) { return a + (b - a) * t; }
static inline float sstep(float a, float b, float x) {
    x = sat((x - a) / (b - a));
    return x * x * (3 - 2 * x);
}
static inline float lum(V c) { return .2126f * c.x + .7152f * c.y + .0722f * c.z; }
static inline float maxc(V c) { return std::max(c.x, std::max(c.y, c.z)); }
static float lin1(float c) { return c <= .04045f ? c / 12.92f : std::pow((c + .055f) / 1.055f, 2.4f); }
static V rgb(uint32_t h) {
    return {lin1(((h >> 16) & 255) / 255.f), lin1(((h >> 8) & 255) / 255.f), lin1((h & 255) / 255.f)};
}
static inline V rotY(V p, float a) {
    float c = std::cos(a), s = std::sin(a);
    return {c * p.x + s * p.z, p.y, -s * p.x + c * p.z};
}
static inline void basis(V n, V& t, V& b) {
    float s = std::copysign(1.f, n.z), a = -1.f / (s + n.z), c = n.x * n.y * a;
    t = {1.f + s * n.x * n.x * a, s * c, -s * n.x};
    b = {c, s + n.y * n.y * a, -n.y};
}

// ------------------------------------------------------------------ random numbers
static inline uint32_t hash32(uint32_t x) {
    x ^= x >> 16; x *= 0x7feb352dU; x ^= x >> 15; x *= 0x846ca68bU; x ^= x >> 16;
    return x;
}
static inline uint32_t rev32(uint32_t x) {
    x = (x << 16) | (x >> 16);
    x = ((x & 0x00ff00ff) << 8) | ((x & 0xff00ff00) >> 8);
    x = ((x & 0x0f0f0f0f) << 4) | ((x & 0xf0f0f0f0) >> 4);
    x = ((x & 0x33333333) << 2) | ((x & 0xcccccccc) >> 2);
    return ((x & 0x55555555) << 1) | ((x & 0xaaaaaaaa) >> 1);
}
static inline uint32_t owen(uint32_t x, uint32_t seed) { // Laine-Karras scramble
    x = rev32(x); x += seed; x ^= x * 0x6c50b47cU; x ^= x * 0xb82f1e52U; x ^= x * 0xc7afe638U;
    x ^= x * 0x8d22f6e6U;
    return rev32(x);
}
static inline uint32_t sobol2(uint32_t i) {
    uint32_t v = 1u << 31, r = 0;
    for (; i; i >>= 1, v ^= v >> 1) if (i & 1) r ^= v;
    return r;
}
struct Rng { // padded, scrambled Sobol pairs
    uint32_t pix, idx, dim = 0;
    void two(float& a, float& b) {
        uint32_t s = hash32(pix + 0x9e3779b9u * ++dim), i = owen(idx, s);
        a = owen(rev32(i), hash32(s ^ 0xa511e9b3u)) * 2.3283062e-10f;
        b = owen(sobol2(i), hash32(s ^ 0x63d83595u)) * 2.3283062e-10f;
        a = std::min(a, .9999999f); b = std::min(b, .9999999f);
    }
    float one() { float a, b; two(a, b); return a; }
};
struct Rand { // plain generator for the models
    uint32_t s;
    float f() { s = hash32(s + 0x9e3779b9u); return s * 2.3283062e-10f; }
    float r(float a, float b) { return a + (b - a) * f(); }
};

// ------------------------------------------------------------------ noise
static inline float hgrad(int x, int y, int z, float fx, float fy, float fz) {
    uint32_t h = hash32((uint32_t)x * 73856093u ^ (uint32_t)y * 19349663u ^ (uint32_t)z * 83492791u);
    switch (h & 15) {
    case 0: return fx + fy; case 1: return -fx + fy; case 2: return fx - fy; case 3: return -fx - fy;
    case 4: return fx + fz; case 5: return -fx + fz; case 6: return fx - fz; case 7: return -fx - fz;
    case 8: return fy + fz; case 9: return -fy + fz; case 10: return fy - fz; case 11: return -fy - fz;
    case 12: return fx + fy; case 13: return -fx + fy; case 14: return -fy + fz; default: return -fy - fz;
    }
}
static float perlin(V p) {
    float ix = std::floor(p.x), iy = std::floor(p.y), iz = std::floor(p.z);
    int X = (int)ix, Y = (int)iy, Z = (int)iz;
    float x = p.x - ix, y = p.y - iy, z = p.z - iz;
    auto f = [](float t) { return t * t * t * (t * (t * 6 - 15) + 10); };
    float u = f(x), v = f(y), w = f(z);
    float a = mix(mix(hgrad(X, Y, Z, x, y, z), hgrad(X + 1, Y, Z, x - 1, y, z), u),
                  mix(hgrad(X, Y + 1, Z, x, y - 1, z), hgrad(X + 1, Y + 1, Z, x - 1, y - 1, z), u), v);
    float b = mix(mix(hgrad(X, Y, Z + 1, x, y, z - 1), hgrad(X + 1, Y, Z + 1, x - 1, y, z - 1), u),
                  mix(hgrad(X, Y + 1, Z + 1, x, y - 1, z - 1), hgrad(X + 1, Y + 1, Z + 1, x - 1, y - 1, z - 1), u), v);
    return mix(a, b, w);
}
static float fbm(V p, int oct, float gain = .5f) {
    float a = 1, s = 0;
    for (int i = 0; i < oct; i++) { s += a * perlin(p); p = {p.y * 2.03f + 7.1f, p.z * 2.03f - 3.7f, p.x * 2.03f + 1.3f}; a *= gain; }
    return s;
}
static float billow(V p, int oct, float gain = .5f) {
    float a = 1, s = 0;
    for (int i = 0; i < oct; i++) { s += a * (1 - 2.2f * std::fabs(perlin(p))); p = {p.y * 2.07f + 7.1f, p.z * 2.07f - 3.7f, p.x * 2.07f + 1.3f}; a *= gain; }
    return s;
}

// ------------------------------------------------------------------ meshes
struct Mesh {
    vector<V> p;
    vector<std::array<float, 2>> uv;
    vector<std::array<int, 3>> f;
    int v(V a, float u = 0, float w = 0) { p.push_back(a); uv.push_back({u, w}); return (int)p.size() - 1; }
    void quad(int a, int b, int c, int d) { f.push_back({a, b, c}); f.push_back({a, c, d}); }
    void add(const Mesh& m, const std::function<V(V)>& x) {
        int o = (int)p.size();
        for (size_t i = 0; i < m.p.size(); i++) v(x(m.p[i]), m.uv[i][0], m.uv[i][1]);
        for (auto t : m.f) f.push_back({t[0] + o, t[1] + o, t[2] + o});
    }
};
// a grid of (nu+1) x (nv+1) points
static void grid(Mesh& m, int nu, int nv, const std::function<V(float, float)>& fn, bool flip = false) {
    int o = (int)m.p.size();
    for (int j = 0; j <= nv; j++) for (int i = 0; i <= nu; i++) m.v(fn(i / (float)nu, j / (float)nv), i / (float)nu, j / (float)nv);
    for (int j = 0; j < nv; j++) for (int i = 0; i < nu; i++) {
        int a = o + j * (nu + 1) + i, b = a + 1, c = b + nu + 1, d = a + nu + 1;
        if (flip) m.quad(a, d, c, b); else m.quad(a, b, c, d);
    }
}
static Mesh roundBox(V half, float r, int seg = 3) {
    Mesh m;
    auto axis = [&](float h) {
        vector<float> g;
        for (int i = 0; i < seg; i++) g.push_back(-h + r - r * std::tan((1 - i / (float)seg) * PI / 4));
        g.push_back(-h + r); g.push_back(h - r);
        for (int i = seg - 1; i >= 0; i--) g.push_back(h - r + r * std::tan((1 - i / (float)seg) * PI / 4));
        return g;
    };
    vector<float> A[3] = {axis(half.x), axis(half.y), axis(half.z)};
    float H[3] = {half.x, half.y, half.z};
    for (int ax = 0; ax < 3; ax++) for (int s = -1; s <= 1; s += 2) {
        int u = (ax + 1) % 3, w = (ax + 2) % 3, o = (int)m.p.size(), nu = (int)A[u].size(), nw = (int)A[w].size();
        for (int j = 0; j < nw; j++) for (int i = 0; i < nu; i++) {
            float q[3]; q[ax] = s * H[ax]; q[u] = A[u][i]; q[w] = A[w][j];
            V P{q[0], q[1], q[2]};
            V C{clampf(P.x, -half.x + r, half.x - r), clampf(P.y, -half.y + r, half.y - r), clampf(P.z, -half.z + r, half.z - r)};
            m.v(C + norm(P - C) * r, q[u], q[w]);
        }
        for (int j = 0; j + 1 < nw; j++) for (int i = 0; i + 1 < nu; i++) {
            int a = o + j * nu + i;
            if (s > 0) m.quad(a, a + 1, a + 1 + nu, a + nu); else m.quad(a, a + nu, a + 1 + nu, a + 1);
        }
    }
    return m;
}
// surface of revolution, profile from bottom to top as (radius, height)
static Mesh revolve(const vector<std::array<float, 2>>& pr, int seg) {
    Mesh m; int n = (int)pr.size();
    for (int j = 0; j < n; j++) for (int i = 0; i <= seg; i++) {
        float a = i * 2 * PI / seg;
        m.v({pr[j][0] * std::cos(a), pr[j][1], pr[j][0] * std::sin(a)}, i / (float)seg, j / (float)(n - 1));
    }
    for (int j = 0; j + 1 < n; j++) for (int i = 0; i < seg; i++) {
        int a = j * (seg + 1) + i;
        m.quad(a, a + seg + 1, a + seg + 2, a + 1);
    }
    return m;
}
static void arc(vector<std::array<float, 2>>& pr, float cx, float cy, float rx, float ry, float a0, float a1, int n) {
    for (int i = 0; i <= n; i++) { float a = mix(a0, a1, i / (float)n) * PI / 180; pr.push_back({cx + rx * std::cos(a), cy + ry * std::sin(a)}); }
}

// ------------------------------------------------------------------ scene storage
enum Mat { M_MARBLE, M_FLOOR, M_STEP, M_CHROME, M_CONE, M_PEARL, M_LEAF, M_TRUNK, M_SEA, M_ROCK, M_STONE, M_TILE, M_BALL };
struct TriI { V v0, e1, e2; };
struct TriS { V n0, n1, n2; float uv[6]; int mat; int obj; };
struct Node { V lo; int first; V hi; int count; }; // count==0: inner, first=left child
struct Sphere { V c; float r; int mat; };
static vector<TriI> T; static vector<TriS> S; static vector<Node> N; static vector<Sphere> SP;
static int objCount = 0;

static void put(const Mesh& m, const std::function<V(V)>& x, int mat, float creaseDeg = 38) {
    vector<V> P(m.p.size()); for (size_t i = 0; i < P.size(); i++) P[i] = x(m.p[i]);
    // weld equal points so that seams of grids are smooth too
    vector<int> id(P.size()), order(P.size());
    for (size_t i = 0; i < P.size(); i++) order[i] = (int)i;
    std::sort(order.begin(), order.end(), [&](int a, int b) { return P[a].x < P[b].x; });
    for (size_t i = 0; i < P.size(); i++) id[i] = (int)i;
    for (size_t i = 0; i < order.size(); i++) {
        int a = order[i]; if (id[a] != a) continue;
        for (size_t j = i + 1; j < order.size() && P[order[j]].x - P[a].x < 1e-5f; j++) {
            int b = order[j]; if (id[b] == b && std::fabs(P[b].y - P[a].y) < 1e-5f && std::fabs(P[b].z - P[a].z) < 1e-5f) id[b] = a;
        }
    }
    vector<V> fn(m.f.size()); vector<vector<int>> adj(P.size());
    for (size_t i = 0; i < m.f.size(); i++) {
        auto t = m.f[i]; fn[i] = cross(P[t[1]] - P[t[0]], P[t[2]] - P[t[0]]);
        for (int k = 0; k < 3; k++) adj[id[t[k]]].push_back((int)i);
    }
    float cc = std::cos(creaseDeg * PI / 180); int obj = objCount++;
    for (size_t i = 0; i < m.f.size(); i++) {
        auto t = m.f[i]; if (len(fn[i]) < 1e-14f) continue;
        V fnn = norm(fn[i]), n[3];
        for (int k = 0; k < 3; k++) {
            V s{}; for (int j : adj[id[t[k]]]) if (len(fn[j]) > 1e-14f && dot(norm(fn[j]), fnn) > cc) s += fn[j];
            n[k] = norm(s);
        }
        if (!(len(P[t[0]]) + len(P[t[1]]) + len(P[t[2]]) < 1e6f)) { fprintf(stderr, "bad vertex in object %d\n", obj); continue; }
        T.push_back({P[t[0]], P[t[1]] - P[t[0]], P[t[2]] - P[t[0]]});
        TriS q{n[0], n[1], n[2], {}, mat, obj};
        for (int k = 0; k < 3; k++) { q.uv[2 * k] = m.uv[t[k]][0]; q.uv[2 * k + 1] = m.uv[t[k]][1]; }
        S.push_back(q);
    }
}
static void buildBvh() {
    int n = (int)T.size(); vector<V> lo(n), hi(n), ce(n); vector<int> ix(n);
    auto mn = [](V a, V b) { return V{std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)}; };
    auto mx = [](V a, V b) { return V{std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)}; };
    for (int i = 0; i < n; i++) {
        V a = T[i].v0, b = a + T[i].e1, c = a + T[i].e2;
        lo[i] = mn(a, mn(b, c)); hi[i] = mx(a, mx(b, c)); ce[i] = (lo[i] + hi[i]) * .5f; ix[i] = i;
    }
    auto area = [](V a, V b) { V d = b - a; return d.x * d.y + d.y * d.z + d.z * d.x; };
    N.clear(); if (!n) { N.push_back({{1e9f, 1e9f, 1e9f}, 0, {1e9f, 1e9f, 1e9f}, 1}); T.push_back({}); S.push_back({}); return; }
    N.reserve(2 * n); N.push_back({});
    struct J { int node, a, b; }; vector<J> st{{0, 0, n}};
    while (!st.empty()) {
        J j = st.back(); st.pop_back();
        V L{1e30f, 1e30f, 1e30f}, H = -L, cl = L, ch = H;
        for (int i = j.a; i < j.b; i++) { int k = ix[i]; L = mn(L, lo[k]); H = mx(H, hi[k]); cl = mn(cl, ce[k]); ch = mx(ch, ce[k]); }
        N[j.node].lo = L; N[j.node].hi = H; int c = j.b - j.a;
        float best = c * area(L, H) , bx = 0; int ax = -1, bi = 0; constexpr int B = 16;
        if (c > 2) for (int a = 0; a < 3; a++) {
            float l = (&cl.x)[a], h = (&ch.x)[a]; if (h - l < 1e-9f) continue;
            V bl[B], bh[B]; int bc[B] = {}; for (int i = 0; i < B; i++) { bl[i] = {1e30f, 1e30f, 1e30f}; bh[i] = -bl[i]; }
            float s = B / (h - l) * .9999f;
            for (int i = j.a; i < j.b; i++) { int k = ix[i], b = (int)(((&ce[k].x)[a] - l) * s); bc[b]++; bl[b] = mn(bl[b], lo[k]); bh[b] = mx(bh[b], hi[k]); }
            float la[B], ra[B]; int lc[B], rc[B]; V x = {1e30f, 1e30f, 1e30f}, y = -x; int q = 0;
            for (int i = 0; i < B; i++) { q += bc[i]; if (bc[i]) { x = mn(x, bl[i]); y = mx(y, bh[i]); } lc[i] = q; la[i] = q ? area(x, y) : 0; }
            x = {1e30f, 1e30f, 1e30f}; y = -x; q = 0;
            for (int i = B - 1; i >= 0; i--) { q += bc[i]; if (bc[i]) { x = mn(x, bl[i]); y = mx(y, bh[i]); } rc[i] = q; ra[i] = q ? area(x, y) : 0; }
            for (int i = 0; i + 1 < B; i++) if (lc[i] && rc[i + 1]) {
                float co = 1.2f * area(L, H) + lc[i] * la[i] + rc[i + 1] * ra[i + 1];
                if (co < best || (ax < 0 && c > 8)) { best = co; ax = a; bi = i; bx = s; }
            }
        }
        if (ax < 0) { N[j.node].first = j.a; N[j.node].count = c; continue; }
        float l = (&cl.x)[ax];
        int m = (int)(std::partition(ix.begin() + j.a, ix.begin() + j.b, [&](int k) { return (int)(((&ce[k].x)[ax] - l) * bx) <= bi; }) - ix.begin());
        int left = (int)N.size(); N.push_back({}); N.push_back({});
        N[j.node].first = left; N[j.node].count = 0;
        st.push_back({left, j.a, m}); st.push_back({left + 1, m, j.b});
    }
    vector<TriI> t2(n); vector<TriS> s2(n);
    for (int i = 0; i < n; i++) { t2[i] = T[ix[i]]; s2[i] = S[ix[i]]; }
    T.swap(t2); S.swap(s2);
}
struct Hit { float t = 1e30f, u = 0, v = 0; int tri = -1, sph = -1; bool sea = false; };
static bool traverse(V o, V d, float tmax, Hit& h, bool any) {
    V inv{1.f / (std::fabs(d.x) < 1e-12f ? 1e-12f : d.x), 1.f / (std::fabs(d.y) < 1e-12f ? 1e-12f : d.y), 1.f / (std::fabs(d.z) < 1e-12f ? 1e-12f : d.z)};
    h.t = std::min(h.t, tmax);
    for (size_t i = 0; i < SP.size(); i++) {
        V oc = o - SP[i].c; float b = dot(oc, d), c = dot(oc, oc) - SP[i].r * SP[i].r;
        V q = oc - d * b; float D = SP[i].r * SP[i].r - dot(q, q);
        if (D > 0) { D = std::sqrt(D); float t = -b - D; if (t < 1e-4f && c < 0) t = -b + D; if (t > 1e-3f && t < h.t) { h.t = t; h.sph = (int)i; h.tri = -1; if (any) return true; } }
    }
    auto box = [&](const Node& n) {
        float ax = (n.lo.x - o.x) * inv.x, bx = (n.hi.x - o.x) * inv.x, ay = (n.lo.y - o.y) * inv.y, by = (n.hi.y - o.y) * inv.y, az = (n.lo.z - o.z) * inv.z, bz = (n.hi.z - o.z) * inv.z;
        float a = std::max(std::max(std::min(ax, bx), std::min(ay, by)), std::max(std::min(az, bz), 0.f));
        float b = std::min(std::min(std::max(ax, bx), std::max(ay, by)), std::min(std::max(az, bz), h.t));
        return a <= b ? a : 1e30f;
    };
    int st[64], sp = 0, n = 0; if (box(N[0]) > 1e29f) return h.sph >= 0 && any;
    for (;;) {
        const Node& q = N[n];
        if (q.count) {
            for (int i = q.first; i < q.first + q.count; i++) {
                const TriI& t = T[i]; V p = cross(d, t.e2); float det = dot(t.e1, p); if (std::fabs(det) < 1e-14f) continue;
                float id = 1 / det; V s = o - t.v0; float u = dot(s, p) * id; if (u < 0 || u > 1) continue;
                V r = cross(s, t.e1); float v = dot(d, r) * id; if (v < 0 || u + v > 1) continue;
                float w = dot(t.e2, r) * id; if (w > 2e-4f && w < h.t) { h.t = w; h.u = u; h.v = v; h.tri = i; h.sph = -1; if (any) return true; }
            }
            if (!sp) break; n = st[--sp];
        } else {
            float a = box(N[q.first]), b = box(N[q.first + 1]); int l = q.first, r = l + 1;
            if (a > b) { std::swap(a, b); std::swap(l, r); }
            if (a > 1e29f) { if (!sp) break; n = st[--sp]; } else { n = l; if (b < 1e29f) st[sp++] = r; }
        }
    }
    return h.tri >= 0 || h.sph >= 0;
}

// ------------------------------------------------------------------ scene settings
struct Stop { float e; V c; };
struct DirLight { V d, col; float ang; };
struct Scene {
    V cam; float yaw = 0, fovx = 60, horizon = .6f, aperture = 0, focus = 10; // horizon: its place from the top, 0..1
    vector<Stop> front, back; // sky colours by elevation in degrees, toward the sun and away from it
    float sunU, sunV, sunR, sunGain, glow; V sunTop, sunMid, sunLow, glowCol;
    vector<DirLight> lights; V floorA, floorB, seaBody, seaNear, gridCol; float gridGain, gridStep, ripple, fogK, fogH, seaF0;
    V cloudSun, cloudKey, cloudTop, cloudLow; V keyDir; float stars;
    bool sea = true, studio = false; float streak = .5f; int cloudSet = 0;
} C;

static V ramp(const vector<Stop>& s, float e) {
    if (e <= s[0].e) return s[0].c;
    for (size_t i = 1; i < s.size(); i++) if (e < s[i].e) { float t = (e - s[i - 1].e) / (s[i].e - s[i - 1].e); t = mix(t, t * t * (3 - 2 * t), .5f); return mix(s[i - 1].c, s[i].c, t); }
    return s.back().c;
}
struct Map { int w = 0, h = 0; float a0, a1, e0, e1; vector<float> d; // rgba, premultiplied, a = opacity
    bool get(float a, float e, float* o) const {
        float x = (a - a0) / (a1 - a0) * w - .5f, y = (e - e0) / (e1 - e0) * h - .5f;
        if (!w || y < -.5f || y > h - 1 || x < 0 || x >= w - 1) return false;
        y = std::max(y, 0.f); int X = (int)x, Y = std::min((int)y, h - 2); x -= X; y -= Y;
        const float *p = &d[4 * (Y * w + X)], *q = p + 4 * w;
        for (int k = 0; k < 4; k++) o[k] = mix(mix(p[k], p[k + 4], x), mix(q[k], q[k + 4], x), y);
        return true;
    } };
static Map mapFront, mapAll; static vector<V> envLo; constexpr int EW = 96, EH = 48;

static V skyGrad(V d) {
    float e = std::asin(clampf(d.y, 0, 1)) * 180 / PI, l = std::sqrt(d.x * d.x + d.z * d.z) + 1e-6f;
    float a = .5f + .5f * d.z / l; a = mix(.5f + .5f * d.z, a, .3f);
    return mix(ramp(C.back, e), ramp(C.front, e), sstep(.12f, .88f, a));
}
// sky without disc: gradient and the glow around the sun
static V skyBase(V d) {
    V c = skyGrad(d);
    V s = norm({C.sunU, std::max(C.sunV, .05f), 1}); float k = 1 - dot(d, s);
    float g = std::exp(-k * 9.f) * .45f + std::exp(-k * 38.f) * .55f;
    return mix(c, c * .55f + C.glowCol, sat(C.glow * g));
}
static V sunDisc(V d, float& cover) {
    cover = 0; if (d.z < .05f) return {};
    float u = (d.x / d.z - C.sunU) / C.sunR, v = (d.y / d.z - C.sunV) / C.sunR, r = std::sqrt(u * u + v * v);
    if (r > 1.02f) return {};
    float m = 1 - sstep(.992f, 1.004f, r);
    // gaps between the slats grow toward the bottom
    float gap = 0, y = .40f, w = .016f;
    for (int i = 0; i < 11 && y > -1.05f; i++) { float c = y - w * .5f; gap = std::max(gap, 1 - sstep(w * .5f - .007f, w * .5f + .007f, std::fabs(v - c))); y -= w + .108f - i * .0042f; w += .0092f; }
    m *= 1 - gap;
    float t = .5f + .5f * v; V c = t > .5f ? mix(C.sunMid, C.sunTop, sstep(.5f, .95f, t)) : mix(C.sunLow, C.sunMid, sstep(.05f, .55f, t));
    c = c * (1.f + .10f * (1 - r * r)); cover = m;
    return c * C.sunGain;
}
static V studio(V d);
static V sky(V d, bool blurred) {
    if (C.studio) return studio(d);
    if (d.y < 0) d = norm({d.x, 1e-4f, d.z});
    if (blurred && !envLo.empty()) {
        float a = (std::atan2(d.x, d.z) / (2 * PI) + .5f) * EW - .5f, e = std::asin(clampf(d.y, 0, 1)) * 2 / PI * EH - .5f;
        int X = (int)std::floor(a), Y = (int)std::floor(e); a -= X; e -= Y;
        auto at = [&](int x, int y) { return envLo[std::min(std::max(y, 0), EH - 1) * EW + (x + EW) % EW]; };
        return mix(mix(at(X, Y), at(X + 1, Y), a), mix(at(X, Y + 1), at(X + 1, Y + 1), a), e);
    }
    V c = skyBase(d); float el = std::asin(clampf(d.y, 0, 1)) * 180 / PI, az = std::atan2(d.x, d.z);
    if (C.stars > 0 && el > 14) {
        float q = 210; V p = d * q; V ip{std::floor(p.x), std::floor(p.y), std::floor(p.z)};
        uint32_t h = hash32((uint32_t)(int)ip.x * 73856093u ^ (uint32_t)(int)ip.y * 19349663u ^ (uint32_t)(int)ip.z * 83492791u);
        if ((h & 1023) < 9) { V s{ip.x + .3f + .4f * ((h >> 10) & 255) / 255.f, ip.y + .3f + .4f * ((h >> 18) & 255) / 255.f, ip.z + .5f};
            float r = len(cross(norm(s) * q - p, d)), b = ((h >> 24) & 255) / 255.f; c += V{1, .93f, 1} * (C.stars * (.25f + b * b) * std::exp(-r * r * 60) * sstep(14, 30, el)); }
    }
    float cv; V s = sunDisc(d, cv); float base = d.z > 0 ? sstep(.0f, C.sunR * .10f, d.y / d.z) : 1;
    c = mix(c, s, cv * mix(.35f, 1.f, base));
    if (C.streak > 0 && d.y > 0) { // long thin veils
        V p{az * 3.2f, el * .55f, 3.7f}; float w = fbm(p * .6f, 3); float n = fbm({p.x + w * .8f, p.y * 1.3f + w * .5f, 9.1f}, 5, .55f);
        float m = sstep(.02f, .62f, n + .10f) * sstep(.8f, 4, el) * (1 - sstep(16, 34, el)) * C.streak;
        V lit = c * 1.05f + (C.cloudKey * .16f + C.glowCol * .10f) * (1 + .5f * sstep(-.5f, 1, d.z)), veil = mix(C.cloudLow, C.glowCol, .35f + .65f * sstep(-.5f, 1, d.z)); // lit cirrus on the sky, a thin shade on the sun
        c = mix(c, mix(lit, veil, cv), m * mix(.85f, .55f, cv));
    }
    float o[4]; if (mapFront.get(az, el, o) || mapAll.get(az, el, o)) c = c * (1 - o[3]) + V{o[0], o[1], o[2]};
    return c;
}

// ------------------------------------------------------------------ clouds: cumulus made of merged balls, marched into maps
struct Grid3 { int nx, ny, nz; V lo, hi; vector<float> d;
    float at(V p) const {
        float x = (p.x - lo.x) / (hi.x - lo.x) * (nx - 1), y = (p.y - lo.y) / (hi.y - lo.y) * (ny - 1), z = (p.z - lo.z) / (hi.z - lo.z) * (nz - 1);
        x = clampf(x, 0, nx - 1.001f); y = clampf(y, 0, ny - 1.001f); z = clampf(z, 0, nz - 1.001f);
        int X = (int)x, Y = (int)y, Z = (int)z; x -= X; y -= Y; z -= Z; const float* q = &d[(Z * ny + Y) * nx + X]; int b = nx, c = nx * ny;
        return mix(mix(mix(q[0], q[1], x), mix(q[b], q[b + 1], x), y), mix(mix(q[c], q[c + 1], x), mix(q[c + b], q[c + b + 1], x), y), z);
    } };
static Grid3 bakeCloud(uint32_t seed, float height) { // unit size: x in -1..1, base at y=0
    Rand R{seed}; struct Bl { V c; float r; }; vector<Bl> b;
    int n = 11 + (int)(R.f() * 4); float peak = R.r(-.35f, .35f), p2 = peak + (R.f() < .5f ? -1 : 1) * R.r(.38f, .55f);
    for (int i = 0; i < n; i++) { // heaps side by side, the higher ones are towers of balls that get smaller
        float x = mix(-.78f, .78f, (i + R.f()) / n), env = height * std::max(std::exp(-std::pow((x - peak) / .40f, 2.f)), .55f * std::exp(-std::pow((x - p2) / .26f, 2.f)));
        float r = mix(.085f, .15f, R.f()) + std::min(env, 1.f) * .06f, top = r + env * R.r(.85f, 1.12f); V c{x, r * .5f, R.r(-.18f, .18f)}; b.push_back({c, r});
        while (c.y + r < top && r > .05f) { c = c + V{R.r(-.09f, .09f), r * R.r(.55f, .9f), R.r(-.08f, .08f)}; c.x = mix(c.x, peak, .06f); r *= R.r(.86f, 1.0f); b.push_back({c, r}); for (int s = -1; s <= 1; s += 2) b.push_back({c + V{s * R.r(.5f, 1.2f) * r, R.r(-.7f, .1f) * r, R.r(-.8f, .3f) * r}, r * R.r(.5f, .85f)}); }
    }
    for (int lv = 0, a = 0; lv < 2; lv++) { int e = (int)b.size();
        for (int i = a; i < e; i++) { int k = lv ? 5 : 9; for (int j = 0; j < k; j++) { float y = R.r(-.15f, 1), t = R.r(0, 2 * PI), s = std::sqrt(1 - y * y), q = b[i].r * R.r(.30f, .56f);
            if (b[i].r > .03f) b.push_back({b[i].c + V{s * std::cos(t), y, s * std::sin(t)} * (b[i].r * .86f), q}); } } a = e; }
    Grid3 g{220, 150, 130, {-1.12f, -.12f, -.62f}, {1.12f, 1.4f, .62f}, {}}; g.d.assign((size_t)g.nx * g.ny * g.nz, 9);
    std::atomic<int> nz{0}; auto w = [&] { vector<Bl> near; for (int z; (z = nz++) < g.nz;) for (int y = 0; y < g.ny; y++) for (int x = 0; x < g.nx; x++) {
        V p{mix(g.lo.x, g.hi.x, x / (g.nx - 1.f)), mix(g.lo.y, g.hi.y, y / (g.ny - 1.f)), mix(g.lo.z, g.hi.z, z / (g.nz - 1.f))}; float s = .15f;
        if (!x) { near.clear(); for (auto& q : b) { float a = p.y - q.c.y, e = p.z - q.c.z, m = q.r + .21f; if (a * a + e * e < m * m) near.push_back(q); } }
        for (auto& q : near) { V e = p - q.c; float m = s + q.r + .05f, d2 = dot(e, e); if (m > 0 && d2 > m * m) continue; float d = std::sqrt(d2) - q.r, k = .022f, h = std::max(k - std::fabs(s - d), 0.f) / k; s = std::min(s, d) - h * h * k * .25f; }
        s = std::max(s, -(p.y - .015f) * .9f); g.d[(size_t)(z * g.ny + y) * g.nx + x] = s; } };
    std::thread t(w); w(); t.join(); return g;
}
struct Cloud { V pos; float size, yaw, flip; int shape; float dens; };
static vector<Grid3> shapes; static vector<Cloud> clouds;
static inline V toLocal(const Cloud& c, V p) { p = rotY((p - c.pos) / c.size, -c.yaw); p.x *= c.flip; return p; }
static float cloudDens(const Cloud& c, V l, bool cheap, float* sd = nullptr) {
    const Grid3& g = shapes[c.shape]; if (l.x < g.lo.x || l.x > g.hi.x || l.y < g.lo.y || l.y > g.hi.y || l.z < g.lo.z || l.z > g.hi.z) { if (sd) *sd = .1f; return 0; }
    float s = g.at(l); if (sd) *sd = s; if (s > .10f) return 0;
    V o = l * 7.f + V{c.pos.x * .13f, 3.1f * c.shape, c.pos.z * .17f};
    float k = sstep(-.02f, .14f, l.y); s -= billow(o * 1.15f, cheap ? 2 : 5, .55f) * .034f * k + (cheap ? 0 : fbm(o * .5f, 2) * .030f);
    return sat(-s / mix(.055f, .020f, k)) * c.dens;
}
static void marchClouds(V d, float el, float* out, uint32_t seed) {
    V col{}; float Tr = 1; Rand R{seed}; V sunD = norm({C.sunU, std::max(C.sunV, .12f), 1});
    for (auto& c : clouds) {
        const Grid3& g = shapes[c.shape]; V o = toLocal(c, {0, 0, 0}), q = rotY(d / c.size, -c.yaw); q.x *= c.flip;
        float t0 = 0, t1 = 1e9f; for (int a = 0; a < 3; a++) { float i = 1 / (std::fabs((&q.x)[a]) < 1e-9f ? 1e-9f : (&q.x)[a]), A = ((&g.lo.x)[a] - (&o.x)[a]) * i, B = ((&g.hi.x)[a] - (&o.x)[a]) * i; t0 = std::max(t0, std::min(A, B)); t1 = std::min(t1, std::max(A, B)); }
        if (t0 >= t1) continue;
        V ls = rotY(sunD, -c.yaw), lk = rotY(C.keyDir, -c.yaw); ls.x *= c.flip; lk.x *= c.flip; float fwd = std::max(0.f, dot(d, sunD));
        float step = .011f * c.size, t = t0 + step * R.f(); V cc{}; float ct = 1;
        while (t < t1 && ct > .01f) {
            V p = o + q * t; float sd, de = cloudDens(c, p, false, &sd);
            if (sd > .10f) { t += std::max(step, (sd - .085f) * c.size); continue; }
            if (de > .002f) {
                float a = 0, b = 0, h = .016f; V p1 = p, p2 = p;
                for (int i = 0; i < 6; i++) { p1 = p1 + ls * h; p2 = p2 + lk * h; a += cloudDens(c, p1, i > 1) * h; b += cloudDens(c, p2, i > 1) * h; h *= 1.6f; }
                const float ex = 26; float Ts = std::max(std::exp(-ex * a), .55f * std::exp(-ex * .22f * a)), Tk = std::max(std::exp(-ex * b), .5f * std::exp(-ex * .2f * b));
                float tau = de * 34 * step / c.size, pw = 1 - .55f * std::exp(-ex * (b + .02f) * 1.6f), y = sat(p.y / .8f);
                V L = C.cloudSun * (Ts * (.34f + 2.6f * std::pow(fwd, 18.f))) + C.cloudKey * (Tk * pw) + mix(C.cloudLow, C.cloudTop, sstep(0, .85f, y)) * (.72f + .28f * Tk);
                float al = 1 - std::exp(-tau); cc += L * (ct * al); ct *= 1 - al;
            }
            t += step * (de > .002f ? 1.f : 1.6f);
        }
        float hz = std::exp(-len(c.pos) / 520.f) * sstep(-.3f, 3.2f, el); // far clouds sink into the haze
        V hc = skyBase(d) * (1 - ct); cc = mix(hc, cc, hz); col += cc * Tr; Tr *= ct; if (Tr < .01f) break;
    }
    out[0] = col.x; out[1] = col.y; out[2] = col.z; out[3] = 1 - Tr;
}
static void par(int n, const std::function<void(int)>& f) { std::atomic<int> i{0}; auto w = [&] { for (int k; (k = i++) < n;) f(k); }; std::thread t(w); w(); t.join(); }
static void bakeMap(Map& m, int w, int h, float a0, float a1, float e0, float e1, int ss) {
    m.w = w; m.h = h; m.a0 = a0; m.a1 = a1; m.e0 = e0; m.e1 = e1; m.d.assign((size_t)w * h * 4, 0);
    par(h, [&](int y) { for (int x = 0; x < w; x++) for (int s = 0; s < ss; s++) {
        uint32_t sd = hash32(y * 7919u + x * 104729u + s * 31u); Rand R{sd}; float a = mix(a0, a1, (x + R.f()) / w), e = mix(e0, e1, (y + R.f()) / h) * PI / 180, o[4];
        marchClouds({std::sin(a) * std::cos(e), std::sin(e), std::cos(a) * std::cos(e)}, e * 180 / PI, o, sd ^ 0x55u); for (int k = 0; k < 4; k++) m.d[4 * ((size_t)y * w + x) + k] += o[k] / ss; } });
}
static void bakeEnvLo() {
    vector<V> e(EW * EH); par(EH, [&](int y) { for (int x = 0; x < EW; x++) { V s{}; Rand R{(uint32_t)(y * 977 + x)}; const int n = 48;
        for (int i = 0; i < n; i++) { float a = ((x + .5f + R.r(-1.5f, 1.5f)) / EW - .5f) * 2 * PI, el = sat((y + .5f + R.r(-1.5f, 1.5f)) / EH) * PI / 2; V c = sky({std::sin(a) * std::cos(el), std::sin(el), std::cos(a) * std::cos(el)}, false); s += c; }
        e[y * EW + x] = s / n; } });
    envLo = e;
}

// ------------------------------------------------------------------ surfaces
struct Surf { V n, base, emit, tint{1, 1, 1}; float rough = .5f, f0 = .04f, trans = 0; bool metal = false; };
static void tileSurface(V p, float o, Surf& s);
static V marble(V p, V a, V b, float sc) {
    V q = p * sc; V w{fbm(q, 4), fbm(q + V{5.2f, 1.3f, 8.1f}, 4), fbm(q + V{2.7f, 9.4f, 3.3f}, 4)}; V r = q + w * 1.6f;
    float v = 1 - std::fabs(fbm(r * .9f, 5)) * 2.6f; v = std::pow(sat(v), 9.f); float v2 = std::pow(sat(1 - std::fabs(fbm(r * 2.3f + V{4, 4, 4}, 4)) * 2.4f), 14.f);
    float cl = sstep(-.5f, .7f, w.x + w.y * .4f); return mix(mix(a, b, .22f * cl), b, sat(.62f * v + .30f * v2));
}
static V irid(float t) {
    static const V c[6] = {rgb(0xff8fd2), rgb(0xc79bff), rgb(0x86c8ff), rgb(0x8ff5ec), rgb(0xd7d0ff), rgb(0xffc2b0)};
    t = (t - std::floor(t)) * 6; int i = (int)t % 6; float f = t - std::floor(t); f = f * f * (3 - 2 * f); return mix(c[i], c[(i + 1) % 6], f);
}
struct Wave { float kx, kz, a, ph; }; static vector<Wave> waves;
static void makeWaves() { Rand R{77}; for (int i = 0; i < 26; i++) { float l = .16f * std::pow(1.21f, (float)i), a = R.r(-1.25f, 1.25f) + PI / 2, k = 2 * PI / l; waves.push_back({k * std::cos(a), k * std::sin(a), .0052f * l / (2 * PI) * 2.f, R.r(0, 7)}); } }
static V seaNormal(V p, float dist) {
    float dx = 0, dz = 0; float m = sstep(-.45f, .55f, perlin({p.x * .045f, 2.2f, p.z * .11f}) + .5f * perlin({p.x * .19f, 7.2f, p.z * .43f})); m = mix(.35f, 1.35f, m);
    V w{p.x + .6f * perlin({p.x * .5f, 1, p.z * .5f}), 0, p.z + .6f * perlin({p.x * .5f, 5, p.z * .5f})};
    for (auto& q : waves) { float t = (q.kx * w.x + q.kz * w.z + q.ph) * (.5f / PI); t -= std::floor(t); t = std::fabs(t - .5f) - .25f; float t2 = t * t, c = t * (6.2831f + t2 * (-41.3371f + t2 * (81.34f - 74.7f * t2))) * q.a; dx += c * q.kx; dz += c * q.kz; } // cosine by polynomial
    (void)dist; float s = C.ripple * m; return norm({-dx * s, 1, -dz * s});
}
static float gridLine(float x, float w, float g) { float d = std::fabs(x - std::floor(x + .5f)) * C.gridStep; return std::exp(-d * d / (w * w)) + .16f * std::exp(-d / g); }
static float fogAmount(V o, V d, float t) { // haze that is thick near the water
    float a = std::exp(-std::max(o.y, 0.f) / C.fogH), k = d.y / C.fogH; float i = std::fabs(k * t) < 1e-3f ? t : (1 - std::exp(-clampf(k * t, -20.f, 40.f))) / k;
    return 1 - std::exp(-C.fogK * a * std::max(i, 0.f));
}
static V fogColor(V d) { V q = norm({d.x, clampf(d.y, .012f, .5f), d.z}); return skyBase(q); }
static void surface(const Hit& h, V o, V d, V& p, V& ng, Surf& s, bool rough) {
    p = o + d * h.t; int mat; float u = 0, v = 0; V n; int obj = 0;
    if (h.sph >= 0) { const Sphere& q = SP[h.sph]; ng = n = norm(p - q.c); mat = q.mat; u = std::atan2(n.z, n.x) / (2 * PI) + .5f; v = std::asin(clampf(n.y, -1, 1)) / PI + .5f; }
    else { const TriS& q = S[h.tri]; float w = 1 - h.u - h.v; ng = norm(cross(T[h.tri].e1, T[h.tri].e2)); n = norm(q.n0 * w + q.n1 * h.u + q.n2 * h.v); u = q.uv[0] * w + q.uv[2] * h.u + q.uv[4] * h.v; v = q.uv[1] * w + q.uv[3] * h.u + q.uv[5] * h.v; mat = q.mat; obj = q.obj; }
    if (dot(ng, d) > 0) { ng = -ng; }
    if (dot(n, ng) < 0) n = -n;
    s.n = n; float c = std::max(0.f, -dot(n, d));
    switch (mat) {
    case M_MARBLE: { V q = p + V{obj * 3.7f, obj * 1.9f, 0}; s.base = rough ? rgb(0xf2e2ea) : marble(q, rgb(0xfbeff3), rgb(0xa883b4), 1.15f); s.rough = .32f; s.f0 = .045f; break; }
    case M_STEP: s.base = rough ? rgb(0xe9d3e2) : marble(p + V{obj * 2.3f, 0, 0}, rgb(0xf7e6ee), rgb(0xa47fb8), .8f); s.rough = .22f; s.f0 = .05f; break;
    case M_FLOOR: {
        const float ts = 1.0f; float x = p.x / ts, z = p.z / ts; int ix = (int)std::floor(x), iz = (int)std::floor(z); bool k = (ix + iz) & 1; uint32_t H = hash32(ix * 7349u ^ iz * 9151u); float r1 = (H & 255) / 255.f, r2 = ((H >> 8) & 255) / 255.f, r3 = ((H >> 16) & 255) / 255.f;
        if (rough) { s.base = k ? C.floorA : C.floorB; }
        else { V q{p.x + r1 * 40, p.y + r2 * 40, p.z + r3 * 40}; s.base = k ? marble(q, C.floorA, rgb(0xb186bd), .9f) : marble(q, C.floorB, C.floorB * 2.6f + V{.05f, .03f, .06f}, .9f); s.base = s.base * (.90f + .2f * r2); }
        float gx = std::min(x - ix, 1 - (x - ix)), gz = std::min(z - iz, 1 - (z - iz)), g = std::min(gx, gz) * ts, gr = 1 - sstep(.004f, .010f, g);
        s.n = norm(V{(r1 - .5f) * .0055f, 1, (r3 - .5f) * .0055f}); float ed = sstep(.022f, .006f, g); if (ed > 0) s.n = norm(s.n + (gx < gz ? V{(x - ix < .5f ? -1.f : 1.f) * ed * .10f, 0, 0} : V{0, 0, (z - iz < .5f ? -1.f : 1.f) * ed * .10f}));
        s.base = mix(s.base, rgb(0x6b4a86), gr * .8f); s.rough = mix(.055f + .05f * sat(.5f + fbm(p * 2.1f, 3)), .5f, gr); s.f0 = mix(.105f, .02f, gr); s.tint = {1.16f, .63f, .78f}; break; }
    case M_CHROME: s.metal = true; s.base = {.93f, .90f, .95f}; s.rough = .015f; break;
    case M_BALL: { int a = (int)std::floor(u * 16), b = (int)std::floor(v * 8); s.base = ((a + b) & 1) ? rgb(0xffb6dd) : rgb(0x8be6e6); s.rough = .10f; s.f0 = .06f; break; }
    case M_CONE: { int a = (int)std::floor(u * 14), b = (int)std::floor(v * 7.999f); s.base = ((a + b) & 1) ? rgb(0xfff0f6) : rgb(0x57d3d6); s.rough = .12f; s.f0 = .06f; break; }
    case M_PEARL: s.metal = true; s.base = mix(irid(1.25f * (1 - c) + .35f * v + .10f), V{1, .97f, 1}, .10f); s.rough = .10f; break;
    case M_LEAF: s.base = mix(rgb(0x2f5a66), rgb(0x54407e), sat(v)); s.rough = .34f; s.f0 = .05f; s.trans = .42f; break;
    case M_TRUNK: { float g = .75f + .35f * fbm({p.x * 6, p.y * 22, p.z * 6}, 3); s.base = rgb(0x7a567e) * g; s.rough = .7f; break; }
    case M_ROCK: s.base = mix(rgb(0xc48fae), rgb(0xf3cfd2), sat(.5f + .7f * fbm(p * 2.2f, 4) + .35f * perlin(p * 26.f))) * mix(.50f, 1.f, sstep(.02f, .16f + .05f * perlin({p.x * 1.7f, 0, p.z * 1.7f}), p.y)); s.rough = .7f; break;
    case M_STONE: s.base = mix(rgb(0x6d5688), rgb(0xb08bb0), sat(.5f + fbm(p * 5.f, 4))); s.rough = .6f; break;
    case M_TILE: tileSurface(p, v, s); break;
    }
}
static inline float ggxD(float nh, float a) { float a2 = a * a, q = nh * nh * (a2 - 1) + 1; return a2 / (PI * q * q); }
static V sampleGgx(V n, V v, float a, float u1, float u2) { // visible normals
    V t, b; basis(n, t, b); V w = norm({dot(v, t) * a, dot(v, b) * a, dot(v, n)}); V T1 = w.z < .9999f ? norm(cross({0, 0, 1}, w)) : V{1, 0, 0}, T2 = cross(w, T1);
    float r = std::sqrt(u1), f = 2 * PI * u2, x = r * std::cos(f), y = r * std::sin(f), s = .5f * (1 + w.z); y = (1 - s) * std::sqrt(std::max(0.f, 1 - x * x)) + s * y;
    V m = T1 * x + T2 * y + w * std::sqrt(std::max(0.f, 1 - x * x - y * y)); m = norm({m.x * a, m.y * a, std::max(1e-5f, m.z)}); return t * m.x + b * m.y + n * m.z;
}
struct Aov { V alb, n; float z = 1e4f; };
static V trace(V o, V d, Rng& R, Aov* av) {
    V L{}, th{1, 1, 1}; bool soft = false; float seen = 0;
    for (int dep = 0; dep < 8; dep++) {
        Hit h; traverse(o, d, 1e30f, h, false); bool sea = false;
        if (C.sea && d.y < -1e-6f) { float t = -o.y / d.y; if (t > 1e-3f && t < h.t) { h.t = t; sea = true; } }
        if (!sea && h.tri < 0 && h.sph < 0) { V c = sky(d, soft); if (soft) c = c * std::min(1.f, 2.2f / std::max(.01f, maxc(c))); L += th * c; if (av && dep == 0) av->alb = {1, 1, 1}; break; }
        if (C.fogK > 0) { float f = fogAmount(o, d, h.t); L += th * fogColor(d) * f; th = th * (1 - f); }
        if (av && dep == 0) av->z = h.t; seen += h.t;
        float u1, u2; R.two(u1, u2);
        if (sea) {
            V p = o + d * h.t; p.y = 0; V n = seaNormal(p, seen); float c = std::max(.0f, -dot(n, d)), F = C.seaF0 + (1 - C.seaF0) * std::pow(1 - c, 5.f);
            V body = mix(C.seaNear, C.seaBody, sstep(0, .35f, 1 - c)); L += th * body * (1 - F);
            if (C.gridGain > 0 && !soft) {
                float gx = p.x + n.x * 1.4f, gz = p.z + n.z * 1.4f, w = .011f + seen * .00045f, g = .07f; float q = std::max(gridLine(gx / C.gridStep, w, g), gridLine(gz / C.gridStep + .5f, w, g));
                L += th * C.gridCol * (C.gridGain * q * std::exp(-seen / 46.f) * sstep(1.2f, 7.f, seen)); }
            if (av && dep == 0) { av->alb = {1, 1, 1}; av->n = n; }
            d = d + n * (2 * c); if (d.y < 0) d.y = -d.y; d = norm(d); o = p + V{0, 1e-3f, 0}; th = th * V{1.04f, .84f, .90f} * F; if (soft) { L += th * sky(d, true); break; }
            continue;
        }
        V p, ng; Surf s; surface(h, o, d, p, ng, s, soft); L += th * s.emit; V v = -d; V n = s.n; float nv = dot(n, v); if (nv < .02f) { n = norm(n + v * (.03f - nv)); nv = std::max(.02f, dot(n, v)); }
        if (av && dep == 0) { av->alb = s.metal ? V{1, 1, 1} : s.base; av->n = n; }
        float a = std::max(.0016f, s.rough * s.rough); V q = p + ng * 1e-3f;
        if (!s.metal || s.rough > .12f) for (auto& li : C.lights) { bool shiny = s.rough > .18f; // smooth surfaces mirror the visible sun instead
            float a1, a2; R.two(a1, a2); V t, b; basis(li.d, t, b); float r = std::sqrt(a1) * li.ang; V l = norm(li.d + t * (r * std::cos(6.2831853f * a2)) + b * (r * std::sin(6.2831853f * a2))); float nl = dot(n, l);
            if (nl <= 0 && s.trans <= 0) continue; if (nl > 0 && dot(ng, l) <= 0) continue; bool back = nl <= 0; Hit sh; if (traverse(back ? p - ng * 1e-3f : q, l, 1e30f, sh, true)) continue;
            if (back) { L += th * s.base * li.col * (-nl * s.trans); continue; }
            V hv = norm(l + v); float nh = sat(dot(n, hv)), vh = sat(dot(v, hv)), ar = std::max(a, .03f), D = ggxD(nh, ar), G = .5f / (nl * std::sqrt(nv * nv * (1 - ar * ar) + ar * ar) + nv * std::sqrt(nl * nl * (1 - ar * ar) + ar * ar));
            V F = s.metal ? s.base + (V{1, 1, 1} - s.base) * std::pow(1 - vh, 5.f) : V{1, 1, 1} * (s.f0 + (1 - s.f0) * std::pow(1 - vh, 5.f));
            V f = F * (shiny ? std::min(D * G * PI, s.trans > 0 ? 1.5f : 3.f) : 0.f); if (!s.metal) f = f + s.base * ((1 - lum(F)) * (1 - s.trans)); L += th * f * li.col * nl;
        }
        float pick = R.one();
        if (s.metal) { V m = sampleGgx(n, v, a, u1, u2); float vm = dot(v, m); V r = m * (2 * vm) - v; if (dot(r, ng) <= 0) r = r - ng * (1.02f * dot(r, ng)); V F = s.base + (V{1, 1, 1} - s.base) * std::pow(1 - sat(vm), 5.f); th = th * F; d = norm(r); o = q; if (s.rough > .3f) soft = true; }
        else {
            float F = s.f0 + (1 - s.f0) * std::pow(1 - nv, 5.f) * (1 - .6f * s.rough), ps = clampf(F, .08f, .9f);
            if (pick < ps) { V m = sampleGgx(n, v, a, u1, u2); V r = m * (2 * dot(v, m)) - v; if (dot(r, ng) <= 0) break; th = th * s.tint * (F / ps); d = norm(r); o = q; if (s.rough > .28f) soft = true; }
            else { V t, b; basis(n, t, b); float r = std::sqrt(u1), f = 2 * PI * u2; V l = t * (r * std::cos(f)) + b * (r * std::sin(f)) + n * std::sqrt(std::max(0.f, 1 - u1)); bool tr = s.trans > 0 && R.one() < s.trans; if (tr) { l = -l; o = p - ng * 1e-3f; } else { if (dot(l, ng) <= 0) l = l - ng * (1.05f * dot(l, ng)); o = q; } d = norm(l); th = th * s.base * ((1 - F) / (1 - ps)); soft = true; }
        }
        if (dep > 2) { float k = std::min(.95f, maxc(th)); if (R.one() > k) break; th = th / k; }
    }
    return L;
}

// ------------------------------------------------------------------ models
#include "models.inl"
#include "scenes.inl"

// ------------------------------------------------------------------ main
static void writeRaw(const std::string& f, const vector<float>& d) { FILE* o = fopen(f.c_str(), "wb"); fwrite(d.data(), 4, d.size(), o); fclose(o); }
static bool readMap(const std::string& f, Map& m) { FILE* i = fopen(f.c_str(), "rb"); if (!i) return false; int s[2]; float r[4]; bool ok = fread(s, 4, 2, i) == 2 && fread(r, 4, 4, i) == 4; m.w = s[0]; m.h = s[1]; m.a0 = r[0]; m.a1 = r[1]; m.e0 = r[2]; m.e1 = r[3]; m.d.resize((size_t)m.w * m.h * 4); ok = ok && fread(m.d.data(), 4, m.d.size(), i) == m.d.size(); fclose(i); return ok; }
static void saveMap(const std::string& f, const Map& m) { FILE* o = fopen(f.c_str(), "wb"); int s[2] = {m.w, m.h}; float r[4] = {m.a0, m.a1, m.e0, m.e1}; fwrite(s, 4, 2, o); fwrite(r, 4, 4, o); fwrite(m.d.data(), 4, m.d.size(), o); fclose(o); }

// Non-local means over two independent halves of the samples (each half is filtered with the weights of the other),
// so only what is noise by its measured variance goes, and marble veins, leaves and edges stay.
static int denoise(int W, int H, const char* out, const char* aovf, vector<std::string> in) {
    size_t n = (size_t)W * H; auto rd = [&](const std::string& f, size_t k) { vector<float> d(k); FILE* i = fopen(f.c_str(), "rb"); if (!i || fread(d.data(), 4, k, i) != k) { fprintf(stderr, "cannot read %s\n", f.c_str()); exit(1); } fclose(i); return d; };
    vector<float> h[2] = {vector<float>(n * 3), vector<float>(n * 3)}, av = rd(aovf, n * 7); int cnt[2] = {(int)(in.size() + 1) / 2, (int)in.size() / 2};
    for (size_t k = 0; k < in.size(); k++) { auto d = rd(in[k], n * 3); for (size_t i = 0; i < n * 3; i++) h[k & 1][i] += d[i] / cnt[k & 1]; }
    vector<float> var(n * 3), tmp(n * 3); // variance of one half, smoothed
    for (size_t i = 0; i < n * 3; i++) { float d = h[0][i] - h[1][i]; tmp[i] = d * d * .5f; }
    par(H, [&](int y) { for (int x = 0; x < W; x++) for (int c = 0; c < 3; c++) { float s = 0; int m = 0; for (int j = std::max(0, y - 2); j <= std::min(H - 1, y + 2); j++) for (int i = std::max(0, x - 2); i <= std::min(W - 1, x + 2); i++) { s += tmp[3 * ((size_t)j * W + i) + c]; m++; } var[3 * ((size_t)y * W + x) + c] = s / m; } });
    constexpr int B = 64, F = 3, R = 6; vector<float> res(n * 3); const float K2 = .42f * .42f;
    int by = (H + B - 1) / B, bx = (W + B - 1) / B;
    par(by * bx, [&](int t) { int X0 = t % bx * B, Y0 = t / bx * B, X1 = std::min(W, X0 + B), Y1 = std::min(H, Y0 + B); constexpr int S = B + 2 * F; vector<float> d(S * S), e(S * S), acc(B * B * 3), ws(B * B);
        auto id = [&](int x, int y) { return (size_t)clampf(y, 0, H - 1) * W + (size_t)clampf(x, 0, W - 1); };
        for (int a = 0; a < 2; a++) { const auto &src = h[a], &g = h[1 - a]; std::fill(acc.begin(), acc.end(), 0); std::fill(ws.begin(), ws.end(), 0);
            for (int oy = -R; oy <= R; oy++) for (int ox = -R; ox <= R; ox++) {
                for (int y = 0; y < Y1 - Y0 + 2 * F; y++) for (int x = 0; x < X1 - X0 + 2 * F; x++) { size_t p = 3 * id(X0 + x - F, Y0 + y - F), q = 3 * id(X0 + x - F + ox, Y0 + y - F + oy); float s = 0; for (int c = 0; c < 3; c++) { float u = g[p + c] - g[q + c], vp = var[p + c], vq = var[q + c]; s += (u * u - (vp + std::min(vp, vq))) / (2e-6f + K2 * (vp + vq)); } d[y * S + x] = s / 3; }
                for (int y = 0; y < Y1 - Y0 + 2 * F; y++) for (int x = 0; x < X1 - X0; x++) { float s = 0; for (int k = 0; k <= 2 * F; k++) s += d[y * S + x + k]; e[y * S + x] = s; }
                for (int y = 0; y < Y1 - Y0; y++) for (int x = 0; x < X1 - X0; x++) { float s = 0; for (int k = 0; k <= 2 * F; k++) s += e[(y + k) * S + x]; s /= (2 * F + 1) * (2 * F + 1);
                    size_t p = id(X0 + x, Y0 + y), q = id(X0 + x + ox, Y0 + y + oy); float f = 0; for (int c = 0; c < 6; c++) { float u = av[7 * p + c] - av[7 * q + c]; f += u * u * (c < 3 ? 260.f : 60.f); }
                    float w = std::exp(-std::max(0.f, s)) * std::exp(-f); ws[y * B + x] += w; for (int c = 0; c < 3; c++) acc[3 * (y * B + x) + c] += w * src[3 * q + c]; } }
            for (int y = 0; y < Y1 - Y0; y++) for (int x = 0; x < X1 - X0; x++) for (int c = 0; c < 3; c++) res[3 * id(X0 + x, Y0 + y) + c] += .5f * acc[3 * (y * B + x) + c] / ws[y * B + x]; } });
    for (size_t i = 0; i < n * 3; i++) res[i] = .85f * res[i] + .15f * (h[0][i] * cnt[0] + h[1][i] * cnt[1]) / (float)in.size();
    writeRaw(out, res); return 0;
}

int main(int c, char** v) {
    // vapor clouds <scene> <quality> <map prefix>
    // vapor render <scene> <w> <h> <spp> <seed> <map prefix> <out prefix> [x0 y0 x1 y1 as fractions]
    // vapor tile <size> <spp> <out prefix>
    std::string mode = c > 1 ? v[1] : "";
    if (mode == "clouds") {
        setScene(v[2]); float q = atof(v[3]); cloudSetup(); std::string pre = v[4];
        bakeMap(mapFront, (int)(3200 * q), (int)(1300 * q), -.57f, .57f, 0, 27, 2); saveMap(pre + "-front.map", mapFront);
        bakeMap(mapAll, (int)(3600 * q), (int)(560 * q), -PI, PI, 0, 60, 1); saveMap(pre + "-all.map", mapAll); return 0;
    }
    if (mode == "denoise") return denoise(atoi(v[2]), atoi(v[3]), v[4], v[5], vector<std::string>(v + 6, v + c));
    if (mode == "tile") return renderTile(atoi(v[2]), atoi(v[3]), v[4]);
    if (mode != "render") { puts("see build.py"); return 1; }
    setScene(v[2]); int W = atoi(v[3]), H = atoi(v[4]), spp = atoi(v[5]); uint32_t seed = atoi(v[6]); std::string pre = v[7], out = v[8];
    if (!readMap(pre + "-front.map", mapFront) || !readMap(pre + "-all.map", mapAll)) puts("no cloud maps");
    makeWaves(); buildScene(v[2]); buildBvh(); bakeEnvLo(); fprintf(stderr, "%zu triangles\n", T.size());
    float x0 = 0, y0 = 0, x1 = 1, y1 = 1; if (c > 12) { x0 = atof(v[9]); y0 = atof(v[10]); x1 = atof(v[11]); y1 = atof(v[12]); }
    int X0 = (int)(x0 * W), Y0 = (int)(y0 * H), X1 = (int)(x1 * W), Y1 = (int)(y1 * H), w = X1 - X0, h = Y1 - Y0;
    vector<float> img((size_t)w * h * 3), aov((size_t)w * h * 7); float th = std::tan(C.fovx * PI / 360);
    par(h, [&](int j) { for (int i = 0; i < w; i++) {
        V s{}; Aov A{}; V al{}, an{}; float az = 0, m1 = 0, m2 = 0; int got = spp; uint32_t pid = hash32((uint32_t)((j + Y0) * W + i + X0) * 2654435761u);
        for (int k = 0; k < spp; k++) {
            Rng R{pid, seed * (uint32_t)spp + k}; float a, b; R.two(a, b); float r = .47f * std::sqrt(-2 * std::log(1 - a * .9999f)), t = 2 * PI * b, px = i + X0 + .5f + r * std::cos(t), py = j + Y0 + .5f + r * std::sin(t);
            V d{(2 * px / W - 1) * th, (C.horizon - py / H) * 2 * th * H / W, 1}, o = C.cam;
            if (C.aperture > 0) { R.two(a, b); float q = std::sqrt(a) * C.aperture; V f = d * C.focus, l{q * std::cos(6.2831853f * b), q * std::sin(6.2831853f * b), 0}; o = o + l; d = f - l; }
            d = norm(d); V L = trace(o, d, R, &A); float m = maxc(L); if (!(m < 1e9f)) continue; if (m > 12) L = L * (12 / m); s += L; m = lum(L); m1 += m; m2 += m * m; al += A.alb; an += A.n; az += std::min(A.z, 1e4f); A = {};
            if (k == 7 && m2 / 8 - m1 * m1 / 64 < 6e-6f) { got = 8; break; } // settled: plain sky
        }
        size_t q = (size_t)j * w + i; float n = 1.f / got; img[3 * q] = s.x * n; img[3 * q + 1] = s.y * n; img[3 * q + 2] = s.z * n;
        float* f = &aov[7 * q]; f[0] = al.x * n; f[1] = al.y * n; f[2] = al.z * n; f[3] = an.x * n; f[4] = an.y * n; f[5] = an.z * n; f[6] = az * n;
    } });
    writeRaw(out + ".rgb", img); writeRaw(out + ".aov", aov); printf("%d %d\n", w, h); return 0;
}
