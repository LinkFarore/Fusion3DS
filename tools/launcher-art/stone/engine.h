// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

// Small height field path tracer for the "Stone" theme: noise, relief planes with a max-mipmap for
// exact ray / bilinear-patch hits, box blur, and an edge-aware filter for the indirect light.
#pragma once
#include <algorithm>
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

struct V3 { float x = 0, y = 0, z = 0; };
static inline V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
static inline V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
static inline V3 operator*(V3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
static inline V3 operator*(V3 a, V3 b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }
static inline float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static inline V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
static inline V3 norm(V3 a) { return a * (1.f / std::sqrt(std::max(1e-20f, dot(a, a)))); }
static inline float clamp01(float x) { return x < 0 ? 0 : x > 1 ? 1 : x; }
static inline float mixf(float a, float b, float t) { return a + (b - a) * t; }
static inline V3 mix3(V3 a, V3 b, float t) { return a + (b - a) * t; }
static inline float sstep(float a, float b, float x) { x = clamp01((x - a) / (b - a)); return x * x * (3 - 2 * x); }
static inline float smin(float a, float b, float k) { float h = std::max(k - std::fabs(a - b), 0.f) / k; return std::min(a, b) - h * h * k * .25f; }
static inline float smax(float a, float b, float k) { return -smin(-a, -b, k); }
static const float PI = 3.14159265f;

// ------------------------------------------------------------------ noise
static float g_texel = 1;                 // world size of a texel: octaves finer than this are left out
static thread_local float t_texel = 1;    // the same as each worker sees it, rock() scales it
static inline uint32_t hsh(int x, int y, uint32_t s) {
    uint32_t h = s * 0x9E3779B1u ^ (uint32_t)x * 0x85EBCA6Bu ^ (uint32_t)y * 0xC2B2AE35u;
    h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; h ^= h >> 15; return h;
}
static inline float rnd(int x, int y, uint32_t s) { return (hsh(x, y, s) >> 8) * (1.f / 16777216.f); }
static float GX[64], GY[64];
static struct GInit { GInit() { for (int i = 0; i < 64; i++) { GX[i] = std::cos(i * PI / 32); GY[i] = std::sin(i * PI / 32); } } } ginit;
static inline float grd(int x, int y, uint32_t s, float fx, float fy) { uint32_t h = hsh(x, y, s) & 63; return GX[h] * fx + GY[h] * fy; }
static inline float perlin(float x, float y, uint32_t s) {
    float X = std::floor(x), Y = std::floor(y); int ix = (int)X, iy = (int)Y; float fx = x - X, fy = y - Y;
    float u = fx * fx * fx * (fx * (fx * 6 - 15) + 10), v = fy * fy * fy * (fy * (fy * 6 - 15) + 10);
    float a = grd(ix, iy, s, fx, fy), b = grd(ix + 1, iy, s, fx - 1, fy), c = grd(ix, iy + 1, s, fx, fy - 1), d = grd(ix + 1, iy + 1, s, fx - 1, fy - 1);
    return 1.5f * mixf(mixf(a, b, u), mixf(c, d, u), v);
}
// wl: wavelength of the first octave in world units
static inline float fbm(float x, float y, float wl, int oct, float gain, uint32_t s) {
    float a = 1, sum = 0; const float c = .8f, sn = .6f;
    for (int i = 0; i < oct; i++) {
        float lim = wl / t_texel; if (lim < 2.f) break;
        float w = lim < 4.f ? (lim - 2.f) * .5f : 1.f;
        sum += a * w * perlin(x / wl, y / wl, s + i * 131);
        float nx = c * x - sn * y, ny = sn * x + c * y; x = nx + 17.3f; y = ny - 9.1f; wl *= .49f; a *= gain;
    }
    return sum;
}
static inline float ridged(float x, float y, float wl, int oct, float gain, uint32_t s) {
    float a = 1, sum = 0;
    for (int i = 0; i < oct; i++) { if (wl < 2.5f * t_texel) break; sum += a * (1 - 2 * std::fabs(perlin(x / wl, y / wl, s + i * 77))); float nx = .8f * x - .6f * y; y = .6f * x + .8f * y; x = nx; wl *= .49f; a *= gain; }
    return sum;
}
struct Wor { float f1, f2; uint32_t id; float dx, dy; };
static inline Wor worley(float x, float y, uint32_t s) {
    int ix = (int)std::floor(x), iy = (int)std::floor(y); Wor w{9, 9, 0, 0, 0};
    for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++) {
        uint32_t h = hsh(ix + i, iy + j, s); float cx = ix + i + (h & 0xffff) / 65536.f, cy = iy + j + (h >> 16) / 65536.f;
        float dx = x - cx, dy = y - cy, d = dx * dx + dy * dy;
        if (d < w.f1) { w.f2 = w.f1; w.f1 = d; w.id = h * 2654435761u ^ (h >> 13); w.dx = dx; w.dy = dy; } else if (d < w.f2) w.f2 = d;
    }
    w.f1 = std::sqrt(w.f1); w.f2 = std::sqrt(w.f2); return w;
}
// Lower envelope of bowls: scooped flakes with crisp ridges between them, like broken stone. 0 .. ~0.8
static inline float scoop(float x, float y, uint32_t s) {
    int ix = (int)std::floor(x), iy = (int)std::floor(y); float m = 9;
    for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++) {
        uint32_t h = hsh(ix + i, iy + j, s); float cx = ix + i + (h & 0xffff) / 65536.f, cy = iy + j + (h >> 16) / 65536.f;
        float dx = x - cx, dy = y - cy; uint32_t q = h * 2654435761u;
        float tx = ((q & 255) / 255.f - .5f) * .7f, ty = ((q >> 8 & 255) / 255.f - .5f) * .7f;
        m = std::min(m, .85f * (dx * dx + dy * dy) + dx * tx + dy * ty + .35f * (q >> 24) / 255.f);
    }
    return m;
}

// ------------------------------------------------------------------ threads
static int g_threads = 2;
static void rows(int n, const std::function<void(int)>& f) {
    std::atomic<int> next{0}; std::vector<std::thread> t;
    for (int i = 0; i < g_threads; i++) t.emplace_back([&] { t_texel = g_texel; int y; while ((y = next++) < n) f(y); });
    for (auto& x : t) x.join();
}

// ------------------------------------------------------------------ relief plane
struct Relief {
    int w = 0, h = 0; float texel = 1; V3 O, U, V, N;  // world = O + U*u + V*v + N*height (u, v in world units)
    std::vector<float> H; std::vector<V3> A; std::vector<uint8_t> M;  // height, albedo, moss (0..255)
    std::vector<uint8_t> G;                                          // gloss 0..255
    struct Lv { int w, h; std::vector<float> m; }; std::vector<Lv> mip; float lo = 0, hi = 0;
    void init(int W, int HH, float tx, V3 o, V3 u, V3 v, V3 n) { w = W; h = HH; texel = tx; O = o; U = u; V = v; N = n; H.assign((size_t)w * h, 0); A.assign((size_t)w * h, {}); M.assign((size_t)w * h, 0); G.assign((size_t)w * h, 0); }
    void finish() {
        lo = 1e9; hi = -1e9; for (float f : H) { lo = std::min(lo, f); hi = std::max(hi, f); }
        mip.clear(); Lv a{w - 1, h - 1, {}}; a.m.resize((size_t)a.w * a.h);
        for (int y = 0; y < a.h; y++) for (int x = 0; x < a.w; x++) { const float* p = &H[(size_t)y * w + x]; a.m[(size_t)y * a.w + x] = std::max(std::max(p[0], p[1]), std::max(p[w], p[w + 1])); }
        mip.push_back(std::move(a));
        while (mip.back().w > 1 || mip.back().h > 1) {
            const Lv& p = mip.back(); Lv b{(p.w + 1) / 2, (p.h + 1) / 2, {}}; b.m.resize((size_t)b.w * b.h);
            for (int y = 0; y < b.h; y++) for (int x = 0; x < b.w; x++) { float m = -1e9; for (int j = 0; j < 2; j++) for (int i = 0; i < 2; i++) { int X = 2 * x + i, Y = 2 * y + j; if (X < p.w && Y < p.h) m = std::max(m, p.m[(size_t)Y * p.w + X]); } b.m[(size_t)y * b.w + x] = m; }
            mip.push_back(std::move(b));
        }
    }
    bool trace(V3 o, V3 d, float& tmax, float& hu, float& hv) const {
        V3 q = o - O; float inv = 1.f / texel;
        float u = dot(q, U) * inv, v = dot(q, V) * inv, z = dot(q, N), du = dot(d, U) * inv, dv = dot(d, V) * inv, dz = dot(d, N);
        float t0 = 0, t1 = tmax;
        auto slab = [&](float p, float dp, float a, float b) { if (std::fabs(dp) < 1e-12f) { if (p < a || p > b) t1 = -1; return; } float A1 = (a - p) / dp, B1 = (b - p) / dp; if (A1 > B1) std::swap(A1, B1); t0 = std::max(t0, A1); t1 = std::min(t1, B1); };
        slab(u, du, 0, w - 1.001f); slab(v, dv, 0, h - 1.001f); slab(z, dz, lo - 1, hi + .01f);
        if (t0 >= t1) return false;
        const float tb = t0; u += du * tb; v += dv * tb; z += dz * tb; t1 -= tb; t0 = 0;  // start at the box: keeps float precision for far rays
        int L = (int)mip.size() - 1; if (L > 5) L = 5; const int top = L; float eps = 2e-4f / (std::fabs(du) + std::fabs(dv) + 1e-6f); float t = t0;
        float iu = std::fabs(du) < 1e-12f ? 1e18f : 1.f / du, iv = std::fabs(dv) < 1e-12f ? 1e18f : 1.f / dv;
        for (int it = 0; it < 20000 && t < t1; it++) {
            eps = std::max(eps, t * 2.5e-7f);
            float pu = u + du * (t + eps), pv = v + dv * (t + eps); int cx = (int)pu >> L, cy = (int)pv >> L; const Lv& l = mip[L];
            if (pu < 0 || pv < 0 || cx >= l.w || cy >= l.h) { return false; }
            float bx = (float)((cx + (du > 0)) << L), by = (float)((cy + (dv > 0)) << L);
            float te = std::min(iu > 1e17f ? 1e18f : (bx - u) * iu, iv > 1e17f ? 1e18f : (by - v) * iv); te = std::min(std::max(te, t + eps), t1);
            float zm = std::min(z + dz * t, z + dz * te);
            if (zm > l.m[(size_t)cy * l.w + cx]) { t = te; if (L < top && it & 1) L++; continue; }
            if (L > 0) { L--; continue; }
            const float* p = &H[(size_t)cy * w + cx]; float a = p[0], b = p[1] - a, c = p[w] - a, e = p[w + 1] - p[1] - p[w] + a;
            float fu = u + du * t - cx, fv = v + dv * t - cy, zz = z + dz * t;
            float C = zz - (a + b * fu + c * fv + e * fu * fv), B = dz - (b * du + c * dv + e * (fu * dv + fv * du)), AA = -e * du * dv, len = te - t, r = -1;
            if (C <= 0) r = 0; else if (std::fabs(AA) * len < 1e-7f * std::fabs(B) + 1e-20f) { if (B < 0) r = -C / B; } else { float D = B * B - 4 * AA * C; if (D >= 0) { float s = std::sqrt(D), qv = -.5f * (B + (B < 0 ? -s : s)); float r1 = qv / AA, r2 = qv != 0 ? C / qv : -1; if (r1 > r2) std::swap(r1, r2); r = r1 >= 0 ? r1 : r2; } }
            if (r >= 0 && r <= len * 1.0001f) { tmax = t + r; hu = u + du * tmax; hv = v + dv * tmax; tmax += tb; return true; }
            t = te;
        }
        return false;
    }
    V3 normal(float u, float v) const {
        int x = std::min(std::max((int)u, 1), w - 3), y = std::min(std::max((int)v, 1), h - 3); float fu = clamp01(u - x), fv = clamp01(v - y);
        auto gx = [&](int X, int Y) { const float* p = &H[(size_t)Y * w + X]; return p[1] - p[-1]; }; auto gy = [&](int X, int Y) { const float* p = &H[(size_t)Y * w + X]; return p[w] - p[-w]; };
        float a = mixf(mixf(gx(x, y), gx(x + 1, y), fu), mixf(gx(x, y + 1), gx(x + 1, y + 1), fu), fv) / (2 * texel);
        float b = mixf(mixf(gy(x, y), gy(x + 1, y), fu), mixf(gy(x, y + 1), gy(x + 1, y + 1), fu), fv) / (2 * texel);
        return norm(N - U * a - V * b);
    }
    V3 albedo(float u, float v) const { int x = std::min(std::max((int)(u), 0), w - 2), y = std::min(std::max((int)(v), 0), h - 2); float fu = clamp01(u - x), fv = clamp01(v - y); const V3* p = &A[(size_t)y * w + x]; return mix3(mix3(p[0], p[1], fu), mix3(p[w], p[w + 1], fu), fv); }
    float moss(float u, float v) const { return M[(size_t)std::min((int)(v + .5f), h - 1) * w + std::min((int)(u + .5f), w - 1)] / 255.f; }
    float gloss(float u, float v) const { return G[(size_t)std::min((int)(v + .5f), h - 1) * w + std::min((int)(u + .5f), w - 1)] / 255.f; }
};

// three box passes, radius in texels
static void blur(std::vector<float>& a, int w, int h, float sigma) {
    int r = std::max(1, (int)std::lround(sigma * std::sqrt(12.f / 3.f) * .5f)); std::vector<float> b(a.size());
    for (int pass = 0; pass < 3; pass++) {
        rows(h, [&](int y) { const float* s = &a[(size_t)y * w]; float* d = &b[(size_t)y * w]; double sum = 0; for (int i = -r; i <= r; i++) sum += s[std::min(std::max(i, 0), w - 1)]; for (int x = 0; x < w; x++) { d[x] = (float)(sum / (2 * r + 1)); sum += s[std::min(x + r + 1, w - 1)] - s[std::max(x - r, 0)]; } });
        rows((w + 63) / 64, [&](int bx) { int x0 = bx * 64, x1 = std::min(w, x0 + 64); double sum[64] = {}; for (int i = -r; i <= r; i++) for (int x = x0; x < x1; x++) sum[x - x0] += b[(size_t)std::min(std::max(i, 0), h - 1) * w + x]; for (int y = 0; y < h; y++) { const float *p = &b[(size_t)std::min(y + r + 1, h - 1) * w], *q = &b[(size_t)std::max(y - r, 0) * w]; float* d = &a[(size_t)y * w]; for (int x = x0; x < x1; x++) { d[x] = (float)(sum[x - x0] / (2 * r + 1)); sum[x - x0] += p[x] - q[x]; } } });
    }
}

// ------------------------------------------------------------------ picture buffers
struct Img { int w, h; std::vector<V3> p; Img(int W, int H) : w(W), h(H), p((size_t)W * H) {} V3& at(int x, int y) { return p[(size_t)y * w + x]; } };
static void save(const Img& i, const std::string& f) { FILE* o = fopen(f.c_str(), "wb"); fwrite(i.p.data(), sizeof(V3), i.p.size(), o); fclose(o); }
// a-trous filter of the indirect light, stopped by normals and depth
static void atrous(Img& c, const Img& n, const Img& z, int passes, float sn, float sz) {
    static const float K[3] = {.375f, .25f, .0625f}; Img t(c.w, c.h);
    for (int s = 0; s < passes; s++) { int st = 1 << s;
        rows(c.h, [&](int y) { for (int x = 0; x < c.w; x++) { size_t i = (size_t)y * c.w + x; V3 N = n.p[i]; float Z = z.p[i].x; V3 sum{}; float ws = 0;
            for (int j = -2; j <= 2; j++) for (int k = -2; k <= 2; k++) { int X = x + k * st, Y = y + j * st; if (X < 0 || Y < 0 || X >= c.w || Y >= c.h) continue; size_t q = (size_t)Y * c.w + X; float dn = std::max(0.f, 1 - dot(N, n.p[q])), dz = std::fabs(Z - z.p[q].x) / (sz * st * (std::abs(j) + std::abs(k) + .5f)); float w = K[std::abs(j)] * K[std::abs(k)] * std::exp(-dn * sn - dz); sum = sum + c.p[q] * w; ws += w; }
            t.p[i] = sum * (1 / std::max(ws, 1e-6f)); } });
        std::swap(c.p, t.p); }
}
