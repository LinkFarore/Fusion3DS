// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

// Metalheart: the renderer. Built and called by make.py, see the note there.
//
// Curves with changing cross-sections are blended into one signed distance field (exponential
// smooth minimum), the field is turned into a fine mesh whose vertices and normals are taken from
// the exact field, and the mesh is path traced: chrome with GGX microfacets, Fresnel, reflections of
// reflections, a studio of light cards, depth of field. Output is a raw file of float RGBA (linear,
// premultiplied) with depth and the share of plate; the backdrop, haze and film look are added in make.py.
#include <immintrin.h>
#include <omp.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <string>
#include <vector>
using std::vector;

template <class T> struct V {
    T x, y, z;
    V() : x(0), y(0), z(0) {}
    explicit V(T a) : x(a), y(a), z(a) {}
    V(T a, T b, T c) : x(a), y(b), z(c) {}
    template <class U> explicit V(const V<U>& o) : x(T(o.x)), y(T(o.y)), z(T(o.z)) {}
    V operator+(const V& o) const { return {x + o.x, y + o.y, z + o.z}; }
    V operator-(const V& o) const { return {x - o.x, y - o.y, z - o.z}; }
    V operator*(const V& o) const { return {x * o.x, y * o.y, z * o.z}; }
    V operator*(T s) const { return {x * s, y * s, z * s}; }
    V operator/(T s) const { return {x / s, y / s, z / s}; }
    V operator-() const { return {-x, -y, -z}; }
    V& operator+=(const V& o) { x += o.x; y += o.y; z += o.z; return *this; }
    V& operator*=(const V& o) { x *= o.x; y *= o.y; z *= o.z; return *this; }
    T operator[](int i) const { return i == 0 ? x : i == 1 ? y : z; }
};
typedef V<float> V3;
typedef V<double> D3;
template <class T> T dot(const V<T>& a, const V<T>& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
template <class T> V<T> cross(const V<T>& a, const V<T>& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
template <class T> T len(const V<T>& a) { return std::sqrt(dot(a, a)); }
template <class T> V<T> norm(const V<T>& a) { T l = len(a); return l > T(1e-20) ? a / l : V<T>(0, 0, 1); }
static float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
static float mixf(float a, float b, float t) { return a + (b - a) * t; }
static V3 mix(V3 a, V3 b, float t) { return a + (b - a) * t; }
static float sstep(float a, float b, float x) { float t = clampf((x - a) / (b - a), 0, 1); return t * t * (3 - 2 * t); }
static const float PI = 3.14159265f;

// ---------------------------------------------------------------- random numbers and noise
static uint32_t hash32(uint32_t x) { x ^= x >> 16; x *= 0x7feb352dU; x ^= x >> 15; x *= 0x846ca68bU; x ^= x >> 16; return x; }
struct Rng {
    uint64_t s;
    explicit Rng(uint64_t seed) : s(seed * 0x9E3779B97F4A7C15ull + 0x1234567) { next(); next(); }
    uint32_t next() { s = s * 6364136223846793005ull + 1442695040888963407ull; uint32_t x = uint32_t(((s >> 18) ^ s) >> 27), r = uint32_t(s >> 59); return (x >> r) | (x << ((-r) & 31)); }
    float f() { return (next() >> 8) * (1.f / 16777216.f); }
    float r(float a, float b) { return a + (b - a) * f(); }
    float g() { float u = f() + 1e-7f, v = f(); return std::sqrt(-2 * std::log(u)) * std::cos(2 * PI * v); }
};
static uint32_t h3(int x, int y, int z) { return hash32(uint32_t(x) * 73856093u ^ hash32(uint32_t(y) * 19349663u ^ hash32(uint32_t(z) * 83492791u))); }
static float vnoise(V3 p) {  // value noise with a quintic fade, -1..1
    float fx = std::floor(p.x), fy = std::floor(p.y), fz = std::floor(p.z);
    int X = int(fx), Y = int(fy), Z = int(fz);
    float u = p.x - fx, v = p.y - fy, w = p.z - fz;
    u = u * u * u * (u * (u * 6 - 15) + 10); v = v * v * v * (v * (v * 6 - 15) + 10); w = w * w * w * (w * (w * 6 - 15) + 10);
    auto H = [&](int a, int b, int c) { return float(h3(X + a, Y + b, Z + c)) * (2.f / 4294967296.f) - 1.f; };
    float a = mixf(mixf(H(0, 0, 0), H(1, 0, 0), u), mixf(H(0, 1, 0), H(1, 1, 0), u), v);
    float b = mixf(mixf(H(0, 0, 1), H(1, 0, 1), u), mixf(H(0, 1, 1), H(1, 1, 1), u), v);
    return mixf(a, b, w);
}
static float fbm(V3 p, int oct) { float s = 0, a = .5f; for (int i = 0; i < oct; i++) { s += a * vnoise(p); p = V3(p.y * 2.03f + 7.1f, p.z * 2.01f - 3.7f, p.x * 2.05f + 1.9f); a *= .5f; } return s; }

// Sobol (0,2) pairs with hash based Owen scrambling (Burley 2020)
static uint32_t revbits(uint32_t x) { x = __builtin_bswap32(x); x = ((x & 0x0f0f0f0fu) << 4) | ((x >> 4) & 0x0f0f0f0fu); x = ((x & 0x33333333u) << 2) | ((x >> 2) & 0x33333333u); return ((x & 0x55555555u) << 1) | ((x >> 1) & 0x55555555u); }
static uint32_t lk(uint32_t x, uint32_t s) { x += s; x ^= x * 0x6c50b47cu; x ^= x * 0xb82f1e52u; x ^= x * 0xc7afe638u; x ^= x * 0x8d22f6e6u; return x; }
static uint32_t owen(uint32_t x, uint32_t s) { return revbits(lk(revbits(x), s)); }
static uint32_t sobol1(uint32_t n) { uint32_t r = 0; for (uint32_t v = 1u << 31; n; n >>= 1, v ^= v >> 1) if (n & 1) r ^= v; return r; }
struct Sampler {
    uint32_t idx, seed; int dim = 0;
    void get(float& a, float& b) {
        uint32_t s = hash32(seed + uint32_t(dim++) * 0x9E3779B9u), i = owen(idx, s);
        a = (owen(revbits(i), hash32(s ^ 0x1111)) >> 8) * (1.f / 16777216.f);
        b = (owen(sobol1(i), hash32(s ^ 0x2222)) >> 8) * (1.f / 16777216.f);
    }
};

// ---------------------------------------------------------------- curves and the distance field
enum { ELLIPSE, LENS, BOX };
struct CP { V3 p; float rx, ry, ang; V3 n; };
struct Curve {
    vector<CP> c; int shape = ELLIPSE;
    float fAmp = 0, fN = 0, fTw = 0;   // flutes: amplitude (part of the radius), count, turns along the curve
    float bAmp = 0, bFreq = 0;         // beads along the length
    vector<V3> poly;
    static const int SUB = 5;
    int spans() const { return int(c.size()) - 3; }
    void finish() {  // frames by parallel transport, then samples for the first guess of the closest point
        V3 t0 = norm(c[1].p - c[0].p), n = norm(cross(std::fabs(t0.y) < .9f ? V3(0, 1, 0) : V3(1, 0, 0), t0));
        for (size_t i = 0; i < c.size(); i++) {
            V3 t = norm(c[std::min(i + 1, c.size() - 1)].p - c[i ? i - 1 : 0].p);
            n = norm(n - t * dot(n, t)); c[i].n = n;
        }
        for (int i = 0; i <= spans() * SUB; i++) { CP q; V3 d; eval(float(i) / SUB, q, d); poly.push_back(q.p); }
    }
    void eval(float t, CP& q, V3& d) const {
        int i = int(t); i = i < 0 ? 0 : i >= spans() ? spans() - 1 : i; float u = t - i, v = 1 - u;
        float w[4] = {v * v * v / 6, (3 * u * u * u - 6 * u * u + 4) / 6, (-3 * u * u * u + 3 * u * u + 3 * u + 1) / 6, u * u * u / 6};
        float e[4] = {-v * v / 2, (3 * u * u - 4 * u) / 2, (-3 * u * u + 2 * u + 1) / 2, u * u / 2};
        q = CP(); q.rx = q.ry = q.ang = 0; d = V3();
        for (int k = 0; k < 4; k++) { const CP& a = c[i + k]; q.p += a.p * w[k]; q.n += a.n * w[k]; q.rx += a.rx * w[k]; q.ry += a.ry * w[k]; q.ang += a.ang * w[k]; d += a.p * e[k]; }
    }
};
template <class T> static T profile(int shape, T x, T y, T rx, T ry) {
    if (shape == LENS) {  // two arcs that meet in an edge
        rx = std::max(rx, T(.0045)); ry = std::max(ry, T(.0045)); T rd = std::max(std::min(ry, rx) * T(.18), T(.0040)); rx -= rd; ry -= rd;  // the edge stays wider than a cell of the mesh
        T R = (rx * rx + ry * ry) / (2 * ry), o = R - ry; x = std::abs(x); y = std::abs(y);
        return ((x - rx) * o > y * rx ? std::sqrt((x - rx) * (x - rx) + y * y) : std::sqrt(x * x + (y + o) * (y + o)) - R) - rd;
    }
    if (shape == BOX) {
        T rd = std::min(rx, ry) * T(.22); x = std::abs(x) - rx + rd; y = std::abs(y) - ry + rd;
        T a = std::max(x, T(0)), b = std::max(y, T(0)); return std::sqrt(a * a + b * b) + std::min(std::max(x, y), T(0)) - rd;
    }
    T a = x / rx, b = y / ry, k0 = std::sqrt(a * a + b * b), k1 = std::sqrt(a * a / (rx * rx) + b * b / (ry * ry));
    return k1 < T(1e-9) ? -std::min(rx, ry) : k0 * (k0 - 1) / k1;
}
template <class T> static T curveDist(const Curve& C, const V<T>& p, T t, V3* tangent) {
    V<T> P, D, N; T rx = 0, ry = 0, ang = 0; const T tm = T(C.spans());
    const int IT = sizeof(T) == 8 ? 4 : 3;
    for (int it = 0; it < IT; it++) {
        int i = int(t); i = i < 0 ? 0 : i >= C.spans() ? C.spans() - 1 : i; T u = t - i, v = 1 - u;
        T w[4] = {v * v * v / 6, (3 * u * u * u - 6 * u * u + 4) / 6, (-3 * u * u * u + 3 * u * u + 3 * u + 1) / 6, u * u * u / 6};
        T e[4] = {-v * v / 2, (3 * u * u - 4 * u) / 2, (-3 * u * u + 2 * u + 1) / 2, u * u / 2};
        T s[4] = {v, 3 * u - 2, 1 - 3 * u, u};
        P = V<T>(); D = V<T>(); V<T> A; bool last = it == IT - 1; if (last) { N = V<T>(); rx = ry = ang = 0; }
        for (int k = 0; k < 4; k++) {
            const CP& a = C.c[i + k]; V<T> q(a.p); P += q * w[k]; D += q * e[k];
            if (last) { N += V<T>(a.n) * w[k]; rx += a.rx * w[k]; ry += a.ry * w[k]; ang += a.ang * w[k]; } else A += q * s[k];
        }
        if (last) break;
        V<T> r = P - p; T g = dot(r, D), h = dot(D, D) + dot(r, A); T dd = dot(D, D);
        if (h < dd * T(.25)) h = dd * T(.25);
        T st = -g / h; st = std::max(T(-.6), std::min(T(.6), st)); t = std::max(T(0), std::min(tm, t + st));
    }
    V<T> Tn = norm(D); N = norm(N - Tn * dot(N, Tn)); V<T> B = cross(Tn, N); V<T> r = p - P;
    T a = dot(r, N), b = dot(r, B), h = dot(r, Tn), ca = std::cos(ang), sa = std::sin(ang), x = a * ca + b * sa, y = -a * sa + b * ca;
    if (C.bAmp != 0) { T m = 1 + T(C.bAmp) * std::sin(t * T(C.bFreq)); rx *= m; ry *= m; }
    T d = profile(C.shape, x, y, rx, ry);
    if (C.fAmp != 0) { T rr = std::sqrt(x * x + y * y), f = rr / (rr + T(.3) * std::min(rx, ry)); d -= T(C.fAmp) * std::min(rx, ry) * f * std::cos(T(C.fN) * std::atan2(y / ry, x / rx) + T(C.fTw) * t); }
    if (h * h > T(1e-14)) { T r = std::min(rx, ry), q = std::max(d + r, T(0)); d = std::sqrt(q * q + h * h) - r; }  // round ends
    if (tangent) *tangent = V3(Tn);
    return d;
}

struct Mesh { vector<V3> p, n, t; vector<uint32_t> idx; vector<uint8_t> mat; } M;  // mat per triangle

struct Chunk { int curve, seg, cnt; V3 c; float r, mr; };
struct Field {
    vector<Curve> cs; float k = .02f; vector<Chunk> chunks;
    void add(Curve& c) { c.finish(); cs.push_back(c); }
    void finish() {
        for (size_t j = 0; j < cs.size(); j++) for (int s = 0; s < int(cs[j].poly.size()) - 1; s += 3) {
            Chunk h; h.curve = int(j); h.seg = s; h.cnt = std::min(3, int(cs[j].poly.size()) - 1 - s);
            h.c = (cs[j].poly[s] + cs[j].poly[s + h.cnt]) * .5f; h.r = 0; float mr = 0;
            for (int i = 0; i <= h.cnt; i++) { CP q; V3 d; cs[j].eval(float(s + i) / Curve::SUB, q, d); h.r = std::max(h.r, len(q.p - h.c)); mr = std::max(mr, std::max(q.rx, q.ry) * (1 + cs[j].fAmp + std::fabs(cs[j].bAmp))); }
            h.r = h.r * 1.03f + mr; h.mr = mr; chunks.push_back(h);
        }
    }
    struct Near { int cv; float t, lb; };
    struct Nears { Near a[384]; int n; float ub; };
    void near(V3 fp, const vector<Chunk>& cand, Nears& N) const {  // which curves matter at a point, and roughly where along them
        N.n = 0; float ub = 1e9f; size_t i = 0;
        while (i < cand.size()) {
            int cv = cand[i].curve; const V3* P = &cs[cv].poly[0]; float bd = 1e30f, bt = 0, mr = 0;
            for (; i < cand.size() && cand[i].curve == cv; i++) { const Chunk& h = cand[i]; V3 hc = fp - h.c; float hd = std::sqrt(dot(hc, hc)); if (hd - h.r > ub + 9 * k) continue; ub = std::min(ub, hd + h.r); mr = std::max(mr, h.mr); for (int s = h.seg; s < h.seg + h.cnt; s++) {
                V3 a = P[s], ab = P[s + 1] - a, ap = fp - a; float u = clampf(dot(ap, ab) / dot(ab, ab), 0, 1); V3 q = ap - ab * u; float d2 = dot(q, q);
                if (d2 < bd) { bd = d2; bt = s + u; }
            } }
            if (bd > 1e29f) continue;
            bd = std::sqrt(bd); ub = std::min(ub, bd); if (N.n < 384) N.a[N.n++] = {cv, bt / Curve::SUB, bd - mr * 1.05f};
        }
        N.ub = ub;
    }
    template <class T> T eval(const V<T>& p, const Nears& N, V3* tan) const {
        T sum = 0, best = 1e9; V3 tsum;
        for (int j = 0; j < N.n; j++) { if (N.a[j].lb > N.ub + 9 * k || N.a[j].lb > float(best) + 9 * k) continue;
            V3 tg; T d = curveDist<T>(cs[N.a[j].cv], p, T(N.a[j].t), tan ? &tg : nullptr); best = std::min(best, d);
            T w = std::exp(std::max(T(-40), std::min(T(60), -d / T(k)))); sum += w; if (tan) tsum += tg * float(std::min(w, T(1e20)));
        }
        if (tan) *tan = norm(tsum);
        return sum > T(1e-17) ? -T(k) * std::log(sum) : best;
    }
    float eval(V3 p, const vector<Chunk>& cand) const { Nears N; near(p, cand, N); return eval<float>(p, N, nullptr); }
};
static void sweepTubes(Field& F, int mat, float cell, int ring = 10, int sub = 10) {  // thin wires need no field: rings along the curve
    if (cell <= 0) return;
    for (Curve& C : F.cs) { int n = C.spans() * sub; uint32_t b = uint32_t(M.p.size());
        for (int i = 0; i <= n; i++) { CP q; V3 d; C.eval(float(i) / sub, q, d); V3 T = norm(d), N = norm(q.n - T * dot(q.n, T)), Bn = cross(T, N); for (int j = 0; j < ring; j++) { float a = 2 * PI * j / ring; V3 o = N * std::cos(a) + Bn * std::sin(a); M.p.push_back(q.p + o * q.rx); M.n.push_back(o); M.t.push_back(T); } }
        for (int i = 0; i < n; i++) for (int j = 0; j < ring; j++) { uint32_t a = b + i * ring + j, c = b + i * ring + (j + 1) % ring; for (uint32_t k : {a, c, a + ring, c, c + ring, a + ring}) M.idx.push_back(k); M.mat.push_back(uint8_t(mat)); M.mat.push_back(uint8_t(mat)); } }
}
struct Mesher {
    const Field& F; float cell; int mat; V3 org;
    struct Vert { uint64_t key; V3 p, n, t; }; struct Quad { uint64_t a[4]; bool flip; };
    vector<vector<Vert>> vs; vector<vector<Quad>> qs;
    static uint64_t key(int x, int y, int z) { return (uint64_t(x) << 42) | (uint64_t(y) << 21) | uint64_t(z); }
    struct Node { int x, y, z, s; vector<Chunk> c; };
    Mesher(const Field& f, float ce, int m) : F(f), cell(ce), mat(m) {
        V3 lo(1e9f), hi(-1e9f);
        for (auto& h : F.chunks) { for (int a = 0; a < 3; a++) { float l = h.c[a] - h.r, u = h.c[a] + h.r; float& L = a == 0 ? lo.x : a == 1 ? lo.y : lo.z; float& U = a == 0 ? hi.x : a == 1 ? hi.y : hi.z; L = std::min(L, l); U = std::max(U, u); } }
        if (cell <= 0) return;
        double t0 = omp_get_wtime(); org = lo - V3(cell * 8); float ext = std::max(hi.x - lo.x, std::max(hi.y - lo.y, hi.z - lo.z)) + cell * 24; int n = 8; while (n * cell < ext) n *= 2;
        vector<Node> cur, leaf; cur.push_back({0, 0, 0, n, F.chunks});
        while (!cur.empty()) {  // octree, level by level
            vector<vector<Node>> out(omp_get_max_threads());
#pragma omp parallel for schedule(dynamic, 4)
            for (size_t i = 0; i < cur.size(); i++) { Node& N = cur[i]; int h = N.s / 2;
                for (int o = 0; o < 8; o++) { Node C; C.x = N.x + (o & 1) * h; C.y = N.y + (o >> 1 & 1) * h; C.z = N.z + (o >> 2) * h; C.s = h;
                    V3 c = org + V3(C.x + h * .5f, C.y + h * .5f, C.z + h * .5f) * cell; float R = (h * .5f + 1) * cell * 1.7321f; bool any = false; float infl = F.k * 2.5f;
                    for (auto& q : N.c) { float lb = len(c - q.c) - q.r - R; if (lb < 9 * F.k + 2 * cell) { C.c.push_back(q); any |= lb < infl; } }
                    if (any && C.c.size() < 200) { Field::Nears K; F.near(c, C.c, K); float lb = 1e9f; for (int j = 0; j < K.n; j++) lb = std::min(lb, K.a[j].lb); if (lb > R + infl) any = false; }
                    if (any) out[omp_get_thread_num()].push_back(std::move(C)); }
                vector<Chunk>().swap(N.c); }
            vector<Node> nx; for (auto& o : out) for (auto& q : o) (q.s == 8 ? leaf : nx).push_back(std::move(q));
            cur.swap(nx);
        }
        vs.resize(omp_get_max_threads()); qs.resize(omp_get_max_threads());
#pragma omp parallel for schedule(dynamic, 16)
        for (size_t i = 0; i < leaf.size(); i++) { doLeaf(leaf[i]); vector<Chunk>().swap(leaf[i].c); }
        size_t nv = 0; for (auto& v : vs) nv += v.size();
        size_t cap = 1; while (cap < nv * 2 + 16) cap *= 2; vector<uint64_t> hk(cap, ~0ull); vector<uint32_t> hv(cap);
        auto H = [&](uint64_t k) { k *= 0x9E3779B97F4A7C15ull; return size_t(k >> 20) & (cap - 1); };
        for (auto& v : vs) for (auto& q : v) { size_t h = H(q.key); while (hk[h] != ~0ull) h = (h + 1) & (cap - 1); hk[h] = q.key; hv[h] = uint32_t(M.p.size()); M.p.push_back(q.p); M.n.push_back(q.n); M.t.push_back(q.t); }
        size_t miss = 0;
        for (auto& v : qs) for (auto& q : v) { uint32_t id[4]; bool ok = true;
            for (int j = 0; j < 4 && ok; j++) { size_t h = H(q.a[j]); while (hk[h] != ~0ull && hk[h] != q.a[j]) h = (h + 1) & (cap - 1); if (hk[h] == ~0ull) ok = false; else id[j] = hv[h]; }
            if (!ok) { miss++; continue; }
            if (q.flip) std::swap(id[1], id[3]);
            bool d = len(M.p[id[0]] - M.p[id[2]]) < len(M.p[id[1]] - M.p[id[3]]); int o = d ? 0 : 1;
            for (int j : {0, 1, 2, 0, 2, 3}) M.idx.push_back(id[(j + o) & 3]);
            M.mat.push_back(uint8_t(mat)); M.mat.push_back(uint8_t(mat)); }
        fprintf(stderr, "mesh mat %d: %zu leaves, %zu vertices, %zu missing, %.1fs\n", mat, leaf.size(), nv, miss, omp_get_wtime() - t0);
    }
    void doLeaf(const Node& N) {
        float f[9][9][9]; bool neg = false, pos = false; bool got[9][9][9] = {}; float ctr[2][2][2]; bool full[2][2][2], anyFull = false; const float R = 3 * cell * 1.7321f;
        Field::Nears K;  // found once for each block of 4x4x4 cells, the closest points are refined from there
        auto pt = [&](float x, float y, float z) { return org + V3(N.x + x, N.y + y, N.z + z) * cell; };
        auto at = [&](float x, float y, float z) { return F.eval<float>(pt(x, y, z), K, nullptr); };
        for (int k = 0; k < 8; k++) { float& c = ctr[k >> 2][k >> 1 & 1][k & 1]; c = F.eval(pt((k & 1) * 4 + 2.f, (k >> 1 & 1) * 4 + 2.f, (k >> 2) * 4 + 2.f), N.c); anyFull |= full[k >> 2][k >> 1 & 1][k & 1] = std::fabs(c) < R * 2.2f; }
        if (!anyFull) return;
        for (int k = 0; k < 8; k++) if (full[k >> 2][k >> 1 & 1][k & 1]) { int X = (k & 1) * 4, Y = (k >> 1 & 1) * 4, Z = (k >> 2) * 4;
            const float rb = 3.5f * cell; F.near(pt(X + 2.f, Y + 2.f, Z + 2.f), N.c, K); std::sort(K.a, K.a + K.n, [](const Field::Near& p, const Field::Near& q) { return p.lb < q.lb; }); K.ub += rb; for (int j = 0; j < K.n; j++) K.a[j].lb -= rb;
            for (int z = Z; z <= Z + 4; z++) for (int y = Y; y <= Y + 4; y++) for (int x = X; x <= X + 4; x++) if (!got[z][y][x]) { got[z][y][x] = true; f[z][y][x] = at(float(x), float(y), float(z)); (f[z][y][x] < 0 ? neg : pos) = true; } }
        for (int z = 0; z < 9; z++) for (int y = 0; y < 9; y++) for (int x = 0; x < 9; x++) if (!got[z][y][x]) f[z][y][x] = ctr[std::min(z / 4, 1)][std::min(y / 4, 1)][std::min(x / 4, 1)];
        if (!neg || !pos) return;
        auto& VV = vs[omp_get_thread_num()]; auto& QQ = qs[omp_get_thread_num()];
        for (int z = 0; z < 8; z++) for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++) {
            V3 s; int cnt = 0;
            auto E = [&](int x0, int y0, int z0, int a) { float A = f[z + z0][y + y0][x + x0], B = f[z + z0 + (a == 2)][y + y0 + (a == 1)][x + x0 + (a == 0)]; if ((A < 0) != (B < 0)) { float u = A / (A - B); s += V3(x0 + (a == 0) * u, y0 + (a == 1) * u, z0 + (a == 2) * u); cnt++; } };
            for (int i = 0; i < 2; i++) for (int j = 0; j < 2; j++) { E(0, i, j, 0); E(i, 0, j, 1); E(i, j, 0, 2); }
            if (cnt) {
                D3 p = D3(org + V3(float(N.x + x), float(N.y + y), float(N.z + z)) * cell + s * (cell / cnt)), p0 = p, g; const double e = cell * .05;
                F.near(V3(p), N.c, K); auto E1 = [&](const D3& q) { return F.eval<double>(q, K, nullptr); };
                auto G = [&](const D3& q) { return D3(E1(q + D3(e, 0, 0)) - E1(q - D3(e, 0, 0)), E1(q + D3(0, e, 0)) - E1(q - D3(0, e, 0)), E1(q + D3(0, 0, e)) - E1(q - D3(0, 0, e))) / (2 * e); };
                { V3 q(p); const float d = cell * .2f; auto Ef = [&](V3 o) { return F.eval<float>(q + o, K, nullptr) - F.eval<float>(q - o, K, nullptr); }; g = D3(Ef(V3(d, 0, 0)), Ef(V3(0, d, 0)), Ef(V3(0, 0, d))) / (2. * d); }
                for (int it = 0; it < 2; it++) { double v = E1(p), l = dot(g, g); D3 st = g * (-v / std::max(l, .05)); double sl = len(st); if (sl > cell * .5) st = st * (cell * .5 / sl); p += st; }
                if (len(p - p0) > cell * 1.2) p = p0;
                g = G(p); Vert v; v.key = key(N.x + x, N.y + y, N.z + z); v.p = V3(p); v.n = V3(norm(g)); F.eval<float>(v.p, K, &v.t); VV.push_back(v);
            }
            float A = f[z][y][x]; int X = N.x + x, Y = N.y + y, Z = N.z + z; if (X < 1 || Y < 1 || Z < 1) continue;
            if ((A < 0) != (f[z][y][x + 1] < 0)) QQ.push_back({{key(X, Y - 1, Z - 1), key(X, Y, Z - 1), key(X, Y, Z), key(X, Y - 1, Z)}, A >= 0});
            if ((A < 0) != (f[z][y + 1][x] < 0)) QQ.push_back({{key(X - 1, Y, Z - 1), key(X - 1, Y, Z), key(X, Y, Z), key(X, Y, Z - 1)}, A >= 0});
            if ((A < 0) != (f[z + 1][y][x] < 0)) QQ.push_back({{key(X - 1, Y - 1, Z), key(X, Y - 1, Z), key(X, Y, Z), key(X - 1, Y, Z)}, A >= 0});
        }
    }
};
static void addTri(V3 a, V3 b, V3 c, V3 n, V3 t, int m) { uint32_t i = uint32_t(M.p.size()); for (V3 q : {a, b, c}) { M.p.push_back(q); M.n.push_back(n); M.t.push_back(t); } for (int j = 0; j < 3; j++) M.idx.push_back(i + j); M.mat.push_back(uint8_t(m)); }

// ---------------------------------------------------------------- BVH, eight wide
struct alignas(64) Node8 { float lo[3][8], hi[3][8]; uint32_t ch[8]; uint32_t leaf, valid, pad[6]; };
struct alignas(64) Tri8 { float v[3][8], e1[3][8], e2[3][8]; uint32_t id[8]; };
struct Bvh {
    vector<Node8> nodes; vector<Tri8> tris;
    struct Box { V3 l = V3(1e30f), h = V3(-1e30f); void add(V3 p) { l = V3(std::min(l.x, p.x), std::min(l.y, p.y), std::min(l.z, p.z)); h = V3(std::max(h.x, p.x), std::max(h.y, p.y), std::max(h.z, p.z)); } void add(const Box& b) { if (b.l.x <= b.h.x) { add(b.l); add(b.h); } } float area() const { V3 d = h - l; return d.x < 0 ? 0 : d.x * d.y + d.y * d.z + d.z * d.x; } };
    vector<Box> tb; vector<uint32_t> ord;
    struct Rg { uint32_t a, b; Box box; };
    bool split(const Rg& r, Rg& L, Rg& R) {
        uint32_t n = r.b - r.a; if (n <= 8) return false; Box cb; for (uint32_t i = r.a; i < r.b; i++) cb.add((tb[ord[i]].l + tb[ord[i]].h) * .5f);
        const int NB = 24; float best = 1e30f; int ba = -1, bs = 0;
        for (int a = 0; a < 3; a++) { float lo = cb.l[a], ex = cb.h[a] - lo; if (ex < 1e-9f) continue; Box b[NB]; uint32_t c[NB] = {}; float sc = NB * .9999f / ex;
            for (uint32_t i = r.a; i < r.b; i++) { const Box& q = tb[ord[i]]; int k = int(((q.l[a] + q.h[a]) * .5f - lo) * sc); k = std::max(0, std::min(NB - 1, k)); b[k].add(q); c[k]++; }
            float ra[NB]; Box t; uint32_t cc = 0; for (int k = NB - 1; k > 0; k--) { t.add(b[k]); cc += c[k]; ra[k] = t.area() * ((cc + 7) / 8); }
            t = Box(); cc = 0; for (int k = 0; k < NB - 1; k++) { t.add(b[k]); cc += c[k]; float s = t.area() * ((cc + 7) / 8) + ra[k + 1]; if (cc && cc < n && s < best) { best = s; ba = a; bs = k; } } }
        uint32_t m;
        if (ba < 0) m = r.a + n / 2;
        else { float lo = cb.l[ba], sc = NB * .9999f / (cb.h[ba] - lo); m = uint32_t(std::partition(ord.begin() + r.a, ord.begin() + r.b, [&](uint32_t i) { int k = int(((tb[i].l[ba] + tb[i].h[ba]) * .5f - lo) * sc); return std::max(0, std::min(NB - 1, k)) <= bs; }) - ord.begin()); if (m == r.a || m == r.b) m = r.a + n / 2; }
        L = {r.a, m, Box()}; R = {m, r.b, Box()}; for (uint32_t i = L.a; i < L.b; i++) L.box.add(tb[ord[i]]); for (uint32_t i = R.a; i < R.b; i++) R.box.add(tb[ord[i]]);
        return true;
    }
    void build() {
        size_t n = M.idx.size() / 3; tb.resize(n); ord.resize(n); Rg root{0, uint32_t(n), Box()};
        for (size_t i = 0; i < n; i++) { ord[i] = uint32_t(i); for (int j = 0; j < 3; j++) tb[i].add(M.p[M.idx[i * 3 + j]]); root.box.add(tb[i]); }
        struct Job { uint32_t node; Rg r; }; vector<Job> st; nodes.emplace_back(); st.push_back({0, root});
        while (!st.empty()) {
            Job j = st.back(); st.pop_back(); vector<Rg> c{j.r};
            while (c.size() < 8) { int b = -1; float ba = -1; for (size_t i = 0; i < c.size(); i++) if (c[i].b - c[i].a > 8 && c[i].box.area() > ba) { ba = c[i].box.area(); b = int(i); } if (b < 0) break; Rg L, R; if (!split(c[b], L, R)) break; c[b] = L; c.push_back(R); }
            Node8 N; memset(&N, 0, sizeof N); for (int i = 0; i < 8; i++) for (int a = 0; a < 3; a++) { N.lo[a][i] = 1e30f; N.hi[a][i] = -1e30f; }
            for (size_t i = 0; i < c.size(); i++) { N.valid |= 1u << i; for (int a = 0; a < 3; a++) { N.lo[a][i] = c[i].box.l[a]; N.hi[a][i] = c[i].box.h[a]; }
                if (c[i].b - c[i].a <= 8) { N.leaf |= 1u << i; N.ch[i] = uint32_t(tris.size()); Tri8 T; memset(&T, 0, sizeof T); for (uint32_t k = c[i].a; k < c[i].b; k++) { uint32_t id = ord[k]; V3 a = M.p[M.idx[id * 3]], e1 = M.p[M.idx[id * 3 + 1]] - a, e2 = M.p[M.idx[id * 3 + 2]] - a; int s = int(k - c[i].a); for (int q = 0; q < 3; q++) { T.v[q][s] = a[q]; T.e1[q][s] = e1[q]; T.e2[q][s] = e2[q]; } T.id[s] = id; } tris.push_back(T); }
                else { N.ch[i] = uint32_t(nodes.size()); nodes.emplace_back(); st.push_back({N.ch[i], c[i]}); } }
            nodes[j.node] = N;
        }
        vector<Box>().swap(tb); vector<uint32_t>().swap(ord); fprintf(stderr, "bvh: %zu triangles, %zu nodes\n", n, nodes.size());
    }
    struct Hit { float t, u, v; uint32_t id; };
    bool trace(V3 o, V3 d, Hit& h) const {
        h.t = 1e20f; h.id = ~0u; V3 inv(1 / (std::fabs(d.x) < 1e-9f ? 1e-9f : d.x), 1 / (std::fabs(d.y) < 1e-9f ? 1e-9f : d.y), 1 / (std::fabs(d.z) < 1e-9f ? 1e-9f : d.z));
        __m256 I[3] = {_mm256_set1_ps(inv.x), _mm256_set1_ps(inv.y), _mm256_set1_ps(inv.z)}, O[3] = {_mm256_set1_ps(o.x), _mm256_set1_ps(o.y), _mm256_set1_ps(o.z)}, D[3] = {_mm256_set1_ps(d.x), _mm256_set1_ps(d.y), _mm256_set1_ps(d.z)};
        int sg[3] = {inv.x < 0, inv.y < 0, inv.z < 0}; struct S { uint32_t n; float t; }; S st[256]; int sp = 0; st[sp++] = {0, 0};
        while (sp) { S s = st[--sp]; if (s.t > h.t) continue; const Node8& N = nodes[s.n]; __m256 tn = _mm256_setzero_ps(), tf = _mm256_set1_ps(h.t);
            for (int a = 0; a < 3; a++) { __m256 l = _mm256_load_ps(sg[a] ? N.hi[a] : N.lo[a]), u = _mm256_load_ps(sg[a] ? N.lo[a] : N.hi[a]); tn = _mm256_max_ps(tn, _mm256_mul_ps(_mm256_sub_ps(l, O[a]), I[a])); tf = _mm256_min_ps(tf, _mm256_mul_ps(_mm256_sub_ps(u, O[a]), I[a])); }
            uint32_t m = uint32_t(_mm256_movemask_ps(_mm256_cmp_ps(tn, _mm256_mul_ps(tf, _mm256_set1_ps(1.000001f)), _CMP_LE_OQ))) & N.valid; alignas(32) float tt[8]; _mm256_store_ps(tt, tn);
            uint32_t lf = m & N.leaf, in = m & ~N.leaf;
            while (lf) { int i = __builtin_ctz(lf); lf &= lf - 1; if (tt[i] > h.t) continue; tri(tris[N.ch[i]], O, D, h); }
            int b = sp; while (in) { int i = __builtin_ctz(in); in &= in - 1; if (tt[i] > h.t) continue; S q = {N.ch[i], tt[i]}; int j = sp++; while (j > b && st[j - 1].t < q.t) { st[j] = st[j - 1]; j--; } st[j] = q; } }
        return h.id != ~0u;
    }
    static inline void tri(const Tri8& T, const __m256* O, const __m256* D, Hit& h) {
#define L(a) _mm256_load_ps(a)
#define MU _mm256_mul_ps
#define SU _mm256_sub_ps
        __m256 e1x = L(T.e1[0]), e1y = L(T.e1[1]), e1z = L(T.e1[2]), e2x = L(T.e2[0]), e2y = L(T.e2[1]), e2z = L(T.e2[2]);
        __m256 px = SU(MU(D[1], e2z), MU(D[2], e2y)), py = SU(MU(D[2], e2x), MU(D[0], e2z)), pz = SU(MU(D[0], e2y), MU(D[1], e2x));
        __m256 det = _mm256_fmadd_ps(e1x, px, _mm256_fmadd_ps(e1y, py, MU(e1z, pz))), inv = _mm256_div_ps(_mm256_set1_ps(1), det);
        __m256 sx = SU(O[0], L(T.v[0])), sy = SU(O[1], L(T.v[1])), sz = SU(O[2], L(T.v[2])); __m256 u = MU(inv, _mm256_fmadd_ps(sx, px, _mm256_fmadd_ps(sy, py, MU(sz, pz))));
        __m256 qx = SU(MU(sy, e1z), MU(sz, e1y)), qy = SU(MU(sz, e1x), MU(sx, e1z)), qz = SU(MU(sx, e1y), MU(sy, e1x)); __m256 v = MU(inv, _mm256_fmadd_ps(D[0], qx, _mm256_fmadd_ps(D[1], qy, MU(D[2], qz)))), t = MU(inv, _mm256_fmadd_ps(e2x, qx, _mm256_fmadd_ps(e2y, qy, MU(e2z, qz))));
        const __m256 z = _mm256_set1_ps(-1e-5f), one = _mm256_set1_ps(1.00001f); __m256 k = _mm256_and_ps(_mm256_and_ps(_mm256_cmp_ps(u, z, _CMP_GE_OQ), _mm256_cmp_ps(v, z, _CMP_GE_OQ)), _mm256_and_ps(_mm256_cmp_ps(_mm256_add_ps(u, v), one, _CMP_LE_OQ), _mm256_and_ps(_mm256_cmp_ps(t, _mm256_set1_ps(2e-5f), _CMP_GT_OQ), _mm256_cmp_ps(t, _mm256_set1_ps(h.t), _CMP_LT_OQ))));
        k = _mm256_and_ps(k, _mm256_cmp_ps(_mm256_andnot_ps(_mm256_set1_ps(-0.f), det), _mm256_set1_ps(1e-20f), _CMP_GT_OQ));
        int m = _mm256_movemask_ps(k); if (!m) return; alignas(32) float tt[8], uu[8], vv[8]; _mm256_store_ps(tt, t); _mm256_store_ps(uu, u); _mm256_store_ps(vv, v);
        while (m) { int i = __builtin_ctz(m); m &= m - 1; if (tt[i] < h.t) h = {tt[i], uu[i], vv[i], T.id[i]}; }
#undef L
#undef MU
#undef SU
    }
} B;

#include "scenes.h"

// ---------------------------------------------------------------- path tracer
static V3 sampleGGX(V3 ve, float ax, float ay, float u1, float u2) {  // visible normals
    V3 vh = norm(V3(ax * ve.x, ay * ve.y, ve.z)); float l2 = vh.x * vh.x + vh.y * vh.y; V3 T1 = l2 > 1e-12f ? V3(-vh.y, vh.x, 0) / std::sqrt(l2) : V3(1, 0, 0), T2 = cross(vh, T1);
    float r = std::sqrt(u1), ph = 2 * PI * u2, t1 = r * std::cos(ph), t2 = r * std::sin(ph), s = .5f * (1 + vh.z); t2 = (1 - s) * std::sqrt(std::max(0.f, 1 - t1 * t1)) + s * t2;
    V3 nh = T1 * t1 + T2 * t2 + vh * std::sqrt(std::max(0.f, 1 - t1 * t1 - t2 * t2)); return norm(V3(ax * nh.x, ay * nh.y, std::max(1e-6f, nh.z)));
}
static float g1(V3 v, float ax, float ay) { float t = (ax * ax * v.x * v.x + ay * ay * v.y * v.y) / std::max(1e-9f, v.z * v.z); return 2 / (1 + std::sqrt(1 + t)); }

int main(int argc, char** argv) {
    if (argc < 7) { fprintf(stderr, "sculptor scene width height samples cell out.raw [threads]\n"); return 1; }
    std::string scene = argv[1]; int W = atoi(argv[2]), H = atoi(argv[3]), spp = atoi(argv[4]); float cell = float(atof(argv[5])); omp_set_num_threads(argc > 7 ? atoi(argv[7]) : 2);
    // MESH=file keeps the mesh between runs, PASS=n makes an independent set of samples (offset in the same sequence)
    const char* mf = getenv("MESH"); const int pass = getenv("PASS") ? atoi(getenv("PASS")) : 0; bool have = false; double t0 = omp_get_wtime(); Scene S;
    auto io = [&](FILE* f, bool wr) { auto one = [&](auto& v) { uint64_t n = v.size(); if (wr) { fwrite(&n, 8, 1, f); fwrite(v.data(), sizeof v[0], n, f); } else { if (fread(&n, 8, 1, f) != 1) return; v.resize(n); if (fread((void*)v.data(), sizeof v[0], n, f) != n) exit(2); } }; one(M.p); one(M.n); one(M.t); one(M.idx); one(M.mat); };
    if (mf) if (FILE* f = fopen(mf, "rb")) { fclose(f); have = true; }
    S = makeScene(scene, have ? 0 : cell); if (have) { FILE* f = fopen(mf, "rb"); io(f, false); fclose(f); } if (mf && !have) { FILE* f = fopen(mf, "wb"); io(f, true); fclose(f); }
    fprintf(stderr, "mesh %.1fs\n", omp_get_wtime() - t0); t0 = omp_get_wtime(); B.build(); fprintf(stderr, "bvh %.1fs\n", omp_get_wtime() - t0);
    V3 fw = norm(S.at - S.eye), rt = norm(cross(fw, V3(std::sin(S.roll), std::cos(S.roll), 0))), up = cross(rt, fw); float th = std::tan(S.fov * PI / 360), asp = float(H) / W;
    int cr[4] = {0, 0, W, H}; if (getenv("CROP")) sscanf(getenv("CROP"), "%d,%d,%d,%d", cr, cr + 1, cr + 2, cr + 3);  // look at a part only
    const int smin = std::max(6, spp / 4); const double tol = getenv("TOL") ? atof(getenv("TOL")) : .01; long total = 0; vector<float> img(size_t(W) * H * 6); int done = 0; t0 = omp_get_wtime();
#pragma omp parallel for schedule(dynamic, 1) reduction(+ : total)
    for (int ty = 0; ty < H; ty += 8) {
        for (int y = std::max(ty, cr[1]); y < std::min(cr[3], ty + 8); y++) for (int x = cr[0]; x < cr[2]; x++) {
            V3 sum; float al = 0, zs = 0, pl = 0; double l1 = 0, l2 = 0; int s = 0; uint32_t ps = hash32(uint32_t(x) + hash32(uint32_t(y) * 7919u + 17));
            for (; s < spp; s++) {
                if (s >= smin && s % 4 == 0) { if (al == 0) break; double m = l1 / s, vr = std::max(0., l2 / s - m * m); if (vr < tol * tol * s) break; }  // enough
                Sampler sm{uint32_t(s + pass * spp), ps}; float a, b, c, e; sm.get(a, b); sm.get(c, e);
                // tent filter, a little wider than a pixel
                auto tent = [](float u) { u = u * 2; return u < 1 ? std::sqrt(u) - 1 : 1 - std::sqrt(2 - u); }; float px = (x + .5f + tent(a) * .85f) / W * 2 - 1, py = 1 - (y + .5f + tent(b) * .85f) / H * 2;
                V3 o, d;
                if (S.ortho > 0) { o = S.eye + rt * (px * S.ortho) + up * (py * S.ortho * asp); d = fw; }
                else { d = norm(fw + rt * (px * th) + up * (py * th * asp)); V3 f = S.eye + d * (S.focus / dot(d, fw));
                    float r = std::sqrt(c), ph = 2 * PI * e; { float sec = PI / 3, q = std::fmod(ph, sec) - sec / 2; r *= std::cos(sec / 2) / std::cos(q) * .6f + .4f; }  // six blades, rounded
                    o = S.eye + rt * (S.aperture * r * std::cos(ph)) + up * (S.aperture * r * std::sin(ph)); d = norm(f - o); }
                V3 thr(1), L; float T = 1; bool hitAny = false;
                for (int dep = 0; dep < 12; dep++) {
                    Bvh::Hit h; if (!B.trace(o, d, h)) { if (dep) L += thr * S.env(o, d); break; }
                    uint32_t i0 = M.idx[h.id * 3], i1 = M.idx[h.id * 3 + 1], i2 = M.idx[h.id * 3 + 2]; float w = 1 - h.u - h.v;
                    V3 p = o + d * h.t, ng = norm(cross(M.p[i1] - M.p[i0], M.p[i2] - M.p[i0])), n = norm(M.n[i0] * w + M.n[i1] * h.u + M.n[i2] * h.v), t = M.t[i0] * w + M.t[i1] * h.u + M.t[i2] * h.v;
                    if (dot(ng, n) < 0) ng = -ng; if (dot(ng, d) > 0) { ng = -ng; n = -n; }
                    if (dep == 0) { hitAny = true; float z = dot(p - S.eye, fw); T = S.haze(p, z); zs += z; pl += M.mat[h.id] == PLATE; if (T < .002f) break; }
                    Surf sf = S.surf(M.mat[h.id], p, n, t); if (sf.emit.x + sf.emit.y + sf.emit.z > 0) { L += thr * sf.emit; break; }
                    n = sf.n; if (dot(n, d) > -.02f) n = norm(n - d * (dot(n, d) + .02f)); V3 tx = norm(sf.t - n * dot(sf.t, n)), ty2 = cross(n, tx), v(-dot(d, tx), -dot(d, ty2), -dot(d, n));
                    float u1, u2, u3, u4; sm.get(u1, u2); sm.get(u3, u4);
                    if (sf.diff > 0 && u3 < sf.diff) {  // dust and dull oxide: a diffuse layer
                        float r = std::sqrt(u1), ph = 2 * PI * u2; d = norm(tx * (r * std::cos(ph)) + ty2 * (r * std::sin(ph)) + n * std::sqrt(1 - u1)); thr *= sf.kd; if (dot(d, ng) <= 0) break;
                    } else {
                        V3 m = sampleGGX(v, sf.ax, sf.ay, u1, u2); float vm = dot(v, m); V3 l = m * (2 * vm) - v; if (l.z <= 0) l.z = 1e-3f - l.z; float fr = std::pow(clampf(1 - vm, 0, 1), 5.f);
                        thr *= (sf.f0 + (V3(1) - sf.f0) * (fr * sf.f90)) * g1(l, sf.ax, sf.ay); d = norm(tx * l.x + ty2 * l.y + n * l.z); float gd = dot(d, ng); if (gd <= 0.f) d = norm(d + ng * (.01f - gd));
                    }
                    o = p + ng * 3e-5f; float mx = std::max(thr.x, std::max(thr.y, thr.z)); if (dep > 3) { float q = std::min(.95f, mx * 1.2f); if (u4 > q) break; thr = thr / q; } if (mx < .004f) break;
                }
                if (hitAny) { float mx = std::max(L.x, std::max(L.y, L.z)); if (mx > S.clamp) L = L * (S.clamp / mx); L = L * T; sum += L; al += T; float q = dot(L, V3(.3f, .59f, .11f)) + (1 - T) * .1f; q = q / (.6f + q); l1 += q; l2 += q * q; } else { l1 += .143; l2 += .02; }
            }
            float* q = &img[(size_t(y) * W + x) * 6]; q[0] = sum.x / s; q[1] = sum.y / s; q[2] = sum.z / s; q[3] = al / s; q[4] = zs / s; q[5] = pl / s; total += s;
        }
#pragma omp critical
        { done += 8; if (done % 160 == 0) fprintf(stderr, "\r%d/%d %.0fs ", done, H, omp_get_wtime() - t0); }
    }
    FILE* f = fopen(argv[6], "wb"); fwrite(img.data(), 4, img.size(), f); fclose(f); fprintf(stderr, "\nrender %.1fs, %.1f samples per pixel\n", omp_get_wtime() - t0, double(total) / W / H);
}
