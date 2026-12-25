// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

// Small maths, noise, BVH and threading helpers for aero.cpp.
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <immintrin.h>
#include <string>
#include <thread>
#include <vector>
typedef uint32_t u32;
typedef uint64_t u64;
const float PI = 3.14159265f;

struct V {
    float x, y, z;
    V(float a = 0) : x(a), y(a), z(a) {}
    V(float a, float b, float c) : x(a), y(b), z(c) {}
    float operator[](int i) const { return (&x)[i]; }
};
#define OP(o)                                                                                                          \
    inline V operator o(V a, V b) { return {a.x o b.x, a.y o b.y, a.z o b.z}; }                                        \
    inline V& operator o##=(V & a, V b) { return a = a o b; }
OP(+) OP(-) OP(*) OP(/)
#undef OP
inline V operator-(V a) { return {-a.x, -a.y, -a.z}; }
inline float dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V cross(V a, V b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline float len(V a) { return std::sqrt(dot(a, a)); }
inline V norm(V a) { return a * V(1.f / std::max(1e-20f, len(a))); }
inline float clampf(float x, float a = 0, float b = 1) { return x < a ? a : x > b ? b : x; }
inline float mixf(float a, float b, float t) { return a + (b - a) * t; }
inline V mix(V a, V b, float t) { return a + (b - a) * V(t); }
inline float sstep(float a, float b, float x) {
    x = clampf((x - a) / (b - a));
    return x * x * (3 - 2 * x);
}
inline V vmin(V a, V b) { return {std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)}; }
inline V vmax(V a, V b) { return {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)}; }
inline V vexp(V a) { return {std::exp(a.x), std::exp(a.y), std::exp(a.z)}; }
inline float lum(V a) { return .25f * a.x + .65f * a.y + .1f * a.z; }

struct Rng {
    u64 s;
    Rng(u64 a, u64 b = 0) {
        s = a * 0x9E3779B97F4A7C15ull ^ (b + 0x632BE59BD9B4E019ull) * 0xD1B54A32D192ED03ull;
        next();
        next();
    }
    u32 next() {
        s += 0x9E3779B97F4A7C15ull;
        u64 z = s;
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return u32(z >> 32);
    }
    float f() { return (next() >> 8) * (1.f / 16777216.f); }
    float r(float a, float b) { return a + (b - a) * f(); }
    float g() { return std::sqrt(-2 * std::log(1 - f() * .999999f)) * std::cos(2 * PI * f()); }
};

inline u32 hash3(int x, int y, int z) {
    u32 h = u32(x) * 374761393u + u32(y) * 668265263u + u32(z) * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    h = (h ^ (h >> 15)) * 2654435761u;
    return h ^ (h >> 16);
}
inline float hgrad(u32 h, float x, float y, float z) {
    h &= 15;
    float u = h < 8 ? x : y, v = h < 4 ? y : (h == 12 || h == 14 ? x : z);
    return ((h & 1) ? -u : u) + ((h & 2) ? -v : v);
}
inline float fade(float t) { return t * t * t * (t * (t * 6 - 15) + 10); }
// gradient noise, about -1..1
inline float gnoise(V p) {
    float fx = std::floor(p.x), fy = std::floor(p.y), fz = std::floor(p.z);
    int X = int(fx), Y = int(fy), Z = int(fz);
    float x = p.x - fx, y = p.y - fy, z = p.z - fz, u = fade(x), v = fade(y), w = fade(z);
    auto G = [&](int i, int j, int k) { return hgrad(hash3(X + i, Y + j, Z + k), x - i, y - j, z - k); };
    float a = mixf(mixf(G(0, 0, 0), G(1, 0, 0), u), mixf(G(0, 1, 0), G(1, 1, 0), u), v);
    float b = mixf(mixf(G(0, 0, 1), G(1, 0, 1), u), mixf(G(0, 1, 1), G(1, 1, 1), u), v);
    return mixf(a, b, w);
}
inline float fbm(V p, int oct) {
    float a = .5f, s = 0;
    for (int i = 0; i < oct; i++) {
        s += a * gnoise(p);
        p = V(p.x * 1.63f + p.z * 1.17f + 7.1f, p.y * 2.01f + 3.7f, p.z * 1.63f - p.x * 1.17f + 1.9f);
        a *= .5f;
    }
    return s;
}
// distance to the nearest feature point, about 0..1
inline float worley(V p) {
    float fx = std::floor(p.x), fy = std::floor(p.y), fz = std::floor(p.z), best = 9;
    int X = int(fx), Y = int(fy), Z = int(fz);
    for (int k = -1; k < 2; k++)
        for (int j = -1; j < 2; j++)
            for (int i = -1; i < 2; i++) {
                u32 h = hash3(X + i, Y + j, Z + k);
                float dx = i + (h & 1023) / 1023.f - (p.x - fx), dy = j + ((h >> 10) & 1023) / 1023.f - (p.y - fy),
                      dz = k + ((h >> 20) & 1023) / 1023.f - (p.z - fz);
                best = std::min(best, dx * dx + dy * dy + dz * dz);
            }
    return std::sqrt(best);
}

inline int nThreads() {
    const char* e = getenv("THREADS");
    return e ? std::max(1, atoi(e)) : 2;
}
inline void parallel(int n, const std::function<void(int)>& f) {
    std::atomic<int> k{0};
    std::vector<std::thread> t;
    for (int i = 0; i < nThreads(); i++)
        t.emplace_back([&] {
            for (int j; (j = k++) < n;) f(j);
        });
    for (auto& x : t) x.join();
}

struct Img {
    int w = 0, h = 0;
    std::vector<V> p;
    void init(int W, int H) {
        w = W;
        h = H;
        p.assign(size_t(W) * H, V(0));
    }
    V& at(int x, int y) { return p[size_t(y) * w + x]; }
    V sample(float x, float y) const { // pixel centres at .5
        x = clampf(x - .5f, 0, w - 1.001f);
        y = clampf(y - .5f, 0, h - 1.001f);
        int X = int(x), Y = int(y);
        float a = x - X, b = y - Y;
        const V* q = &p[size_t(Y) * w + X];
        return mix(mix(q[0], q[1], a), mix(q[w], q[w + 1], a), b);
    }
    void save(const std::string& f) const {
        FILE* o = fopen(f.c_str(), "wb");
        int hd[2] = {w, h};
        fwrite(hd, 4, 2, o);
        fwrite(p.data(), 12, p.size(), o);
        fclose(o);
    }
    bool load(const std::string& f) {
        FILE* o = fopen(f.c_str(), "rb");
        if (!o) return false;
        int hd[2];
        bool ok = fread(hd, 4, 2, o) == 2;
        if (ok) {
            init(hd[0], hd[1]);
            ok = fread(p.data(), 12, p.size(), o) == p.size();
        }
        fclose(o);
        return ok;
    }
};

struct Box {
    V lo{1e30f}, hi{-1e30f};
    void add(V p) { lo = vmin(lo, p), hi = vmax(hi, p); }
    void add(const Box& b) { lo = vmin(lo, b.lo), hi = vmax(hi, b.hi); }
    float area() const {
        V d = hi - lo;
        return d.x < 0 ? 0 : d.x * d.y + d.y * d.z + d.z * d.x;
    }
};
// binned SAH tree, collapsed to 4 children per node, SSE slab test
struct BVH {
    struct alignas(16) N {
        float lo[3][4], hi[3][4];
        int c[4], n[4]; // n>0: leaf from c, n==0: inner node c, n<0: empty
    };
    std::vector<N> nodes;
    std::vector<u32> idx;
    struct B {
        Box b;
        int l, r, s, n;
    };
    std::vector<B> t;
    const Box* bx;
    int rec(int s, int n) {
        int me = int(t.size());
        t.push_back({});
        Box b, c;
        for (int i = s; i < s + n; i++) {
            b.add(bx[idx[i]]);
            c.add((bx[idx[i]].lo + bx[idx[i]].hi) * V(.5f));
        }
        t[me] = {b, -1, -1, s, n};
        if (n <= 2) return me;
        V e = c.hi - c.lo;
        int ax = e.x > e.y ? (e.x > e.z ? 0 : 2) : (e.y > e.z ? 1 : 2);
        if (e[ax] < 1e-9f) {
            if (n <= 8) return me;
        }
        const int K = 16;
        Box bb[K];
        int cnt[K] = {};
        float k0 = c.lo[ax], k1 = K * .9999f / std::max(1e-12f, e[ax]);
        auto bin = [&](u32 q) { return std::min(K - 1, std::max(0, int(((bx[q].lo[ax] + bx[q].hi[ax]) * .5f - k0) * k1))); };
        for (int i = s; i < s + n; i++) {
            int q = bin(idx[i]);
            bb[q].add(bx[idx[i]]);
            cnt[q]++;
        }
        float ra[K];
        Box a;
        int m = 0;
        for (int i = K - 1; i > 0; i--) {
            a.add(bb[i]);
            m += cnt[i];
            ra[i] = a.area() * m;
        }
        a = Box();
        m = 0;
        float best = 1e30f;
        int bi = -1;
        for (int i = 0; i < K - 1; i++) {
            a.add(bb[i]);
            m += cnt[i];
            float v = a.area() * m + ra[i + 1];
            if (m && m < n && v < best) best = v, bi = i;
        }
        int mid;
        if (bi < 0) mid = s + n / 2;
        else {
            if (n <= 4 && best > b.area() * n) return me;
            mid = int(std::partition(idx.begin() + s, idx.begin() + s + n, [&](u32 q) { return bin(q) <= bi; }) - idx.begin());
        }
        int l = rec(s, mid - s), r = rec(mid, s + n - mid);
        t[me].l = l;
        t[me].r = r;
        return me;
    }
    int col(int q) {
        int me = int(nodes.size());
        nodes.push_back({});
        int k[4], n = 0;
        if (t[q].l < 0) k[n++] = q;
        else {
            k[n++] = t[q].l;
            k[n++] = t[q].r;
            while (n < 4) {
                int bi = -1;
                float ba = -1;
                for (int i = 0; i < n; i++)
                    if (t[k[i]].l >= 0 && t[k[i]].b.area() > ba) ba = t[k[i]].b.area(), bi = i;
                if (bi < 0) break;
                int z = k[bi];
                k[bi] = t[z].l;
                k[n++] = t[z].r;
            }
        }
        N x;
        for (int i = 0; i < 4; i++) {
            for (int a = 0; a < 3; a++) {
                x.lo[a][i] = i < n ? t[k[i]].b.lo[a] : 1e30f;
                x.hi[a][i] = i < n ? t[k[i]].b.hi[a] : -1e30f;
            }
            if (i >= n) x.c[i] = 0, x.n[i] = -1;
            else if (t[k[i]].l < 0) x.c[i] = t[k[i]].s, x.n[i] = t[k[i]].n;
            else x.n[i] = 0, x.c[i] = col(k[i]);
        }
        nodes[me] = x;
        return me;
    }
    void build(const std::vector<Box>& b) {
        nodes.clear();
        if (b.empty()) return;
        bx = b.data();
        idx.resize(b.size());
        for (size_t i = 0; i < b.size(); i++) idx[i] = u32(i);
        t.reserve(b.size());
        rec(0, int(b.size()));
        nodes.reserve(t.size() / 2);
        col(0);
        std::vector<B>().swap(t);
    }
    // leaf(first,count,tmax) returns true to stop
    template <class F> void walk(V o, V d, float& tmax, F leaf) const {
        if (nodes.empty()) return;
        V iv(1 / (std::fabs(d.x) < 1e-12f ? 1e-12f : d.x), 1 / (std::fabs(d.y) < 1e-12f ? 1e-12f : d.y),
             1 / (std::fabs(d.z) < 1e-12f ? 1e-12f : d.z));
        __m128 ox = _mm_set1_ps(o.x), oy = _mm_set1_ps(o.y), oz = _mm_set1_ps(o.z), ix = _mm_set1_ps(iv.x),
               iy = _mm_set1_ps(iv.y), iz = _mm_set1_ps(iv.z);
        int st[96], sn[96];
        float sd[96];
        int sp = 1;
        st[0] = 0, sn[0] = 0, sd[0] = 0;
        while (sp) {
            sp--;
            if (sd[sp] > tmax) continue;
            if (sn[sp] > 0) {
                if (leaf(st[sp], sn[sp], tmax)) return;
                continue;
            }
            const N& n = nodes[st[sp]];
#define AX(a, o, i)                                                                                                    \
    __m128 a##0 = _mm_mul_ps(_mm_sub_ps(_mm_load_ps(n.lo[AXI]), o), i), a##1 = _mm_mul_ps(_mm_sub_ps(_mm_load_ps(n.hi[AXI]), o), i);
#define AXI 0
            AX(a, ox, ix)
#undef AXI
#define AXI 1
            AX(b, oy, iy)
#undef AXI
#define AXI 2
            AX(c, oz, iz)
#undef AXI
#undef AX
            __m128 lo = _mm_max_ps(_mm_max_ps(_mm_min_ps(a0, a1), _mm_min_ps(b0, b1)),
                                   _mm_max_ps(_mm_min_ps(c0, c1), _mm_setzero_ps()));
            __m128 hi = _mm_min_ps(_mm_min_ps(_mm_max_ps(a0, a1), _mm_max_ps(b0, b1)),
                                   _mm_min_ps(_mm_max_ps(c0, c1), _mm_set1_ps(tmax)));
            int m = _mm_movemask_ps(_mm_cmple_ps(lo, _mm_mul_ps(hi, _mm_set1_ps(1.000001f))));
            alignas(16) float L[4];
            _mm_store_ps(L, lo);
            int base = sp;
            while (m) {
                int i = __builtin_ctz(m);
                m &= m - 1;
                if (n.n[i] < 0) continue;
                int j = sp++;
                while (j > base && sd[j - 1] < L[i]) st[j] = st[j - 1], sn[j] = sn[j - 1], sd[j] = sd[j - 1], j--;
                st[j] = n.c[i], sn[j] = n.n[i], sd[j] = L[i];
            }
        }
    }
};
