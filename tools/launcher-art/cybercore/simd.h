// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

// 16-lane float vectors (GCC/Clang vector extensions) with the few math functions the renderer needs.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>
#ifdef __AVX512F__
#include <immintrin.h>
#endif
constexpr int LANES = 16;
typedef float vf __attribute__((vector_size(64), aligned(64)));
typedef int32_t vi __attribute__((vector_size(64), aligned(64)));
typedef uint32_t vu __attribute__((vector_size(64), aligned(64)));
#define IN static inline __attribute__((always_inline))
#define ME inline __attribute__((always_inline))

IN vf F(float a) { return vf{} + a; }
IN vi I(int a) { return vi{} + a; }
IN vi asI(vf a) { return (vi)a; }
IN vf asF(vi a) { return (vf)a; }
IN vf toF(vi a) { return __builtin_convertvector(a, vf); }
IN vi toI(vf a) { return __builtin_convertvector(a, vi); }
IN vf sel(vi m, vf a, vf b) { return m ? a : b; }
IN vi seli(vi m, vi a, vi b) { return m ? a : b; }
#ifdef __AVX512F__
IN bool any(vi m) { return _mm512_test_epi32_mask((__m512i)m, (__m512i)m) != 0; }
IN vf vsqrt(vf a) { return (vf)_mm512_sqrt_ps(_mm512_max_ps((__m512)a, _mm512_setzero_ps())); }
IN vf mn(vf a, vf b) { return (vf)_mm512_min_ps((__m512)a, (__m512)b); }
IN vf mx(vf a, vf b) { return (vf)_mm512_max_ps((__m512)a, (__m512)b); }
IN vf vfloor(vf a) { return (vf)_mm512_roundscale_ps((__m512)a, _MM_FROUND_TO_NEG_INF | _MM_FROUND_NO_EXC); }
#else
IN bool any(vi m) { int r = 0; for (int i = 0; i < LANES; i++) r |= m[i]; return r != 0; }
IN vf vsqrt(vf a) { vf r; for (int i = 0; i < LANES; i++) r[i] = std::sqrt(a[i] > 0 ? a[i] : 0.f); return r; }
IN vf mn(vf a, vf b) { return a < b ? a : b; }
IN vf mx(vf a, vf b) { return a > b ? a : b; }
IN vf vfloor(vf a) { vf t = toF(toI(a)); return t > a ? t - 1.f : t; }
#endif
IN vf vabs(vf a) { return asF(asI(a) & 0x7fffffff); }
IN vf vround(vf a) { return vfloor(a + .5f); }
IN vf fract(vf a) { return a - vfloor(a); }
IN vf clampv(vf a, float lo, float hi) { return mn(mx(a, F(lo)), F(hi)); }
IN vf sat(vf a) { return clampv(a, 0.f, 1.f); }
IN vf mix(vf a, vf b, vf t) { return a + (b - a) * t; }
IN vf smooth(float a, float b, vf x) { vf t = sat((x - a) * (1.f / (b - a))); return t * t * (3.f - 2.f * t); }
IN vf vsign(vf a) { return asF((asI(a) & (int)0x80000000) | asI(F(1.f))); }
IN vf smin(vf a, vf b, float k) { vf h = mx(F(k) - vabs(a - b), F(0.f)); return mn(a, b) - h * h * (.25f / k); }
IN vf smax(vf a, vf b, float k) { return -smin(-a, -b, k); }

IN vf vsin(vf x) {
  vf k = vround(x * (float)(1 / M_PI));
  vf r = x - k * 3.140625f - k * 9.67653589793e-4f;
  vf r2 = r * r;
  vf s = r * (1.f + r2 * (-0.16666654611f + r2 * (8.3321608736e-3f + r2 * (-1.9515295891e-4f))));
  return asF(asI(s) ^ (toI(k) << 31));
}
IN vf vcos(vf x) { return vsin(x + (float)(M_PI / 2)); }
IN vf vatan2(vf y, vf x) {
  vf ax = vabs(x), ay = vabs(y);
  vf a = mn(ax, ay) / mx(mx(ax, ay), F(1e-20f));
  vf s = a * a;
  vf r = a * (0.99997726f + s * (-0.33262347f + s * (0.19354346f + s * (-0.11643287f + s * (0.05265332f + s * -0.01191212f)))));
  r = ay > ax ? (float)(M_PI / 2) - r : r;
  r = x < 0.f ? (float)M_PI - r : r;
  return y < 0.f ? -r : r;
}
IN vf vexp(vf x) {
  x = clampv(x, -80.f, 80.f) * 1.44269504f;
  vf f = vfloor(x), r = x - f;
  vf p = 1.f + r * (0.69314718f + r * (0.24022651f + r * (0.05550411f + r * (0.00961813f + r * 0.00133336f))));
  return p * asF((toI(f) + 127) << 23);
}
IN vf vlog(vf x) {
  vi b = asI(mx(x, F(1e-30f)));
  vf e = toF((b >> 23) - 127);
  vf m = asF((b & 0x7fffff) | 0x3f800000);
  vi g = m > 1.41421356f;
  m = g ? m * .5f : m; e = g ? e + 1.f : e;
  vf t = (m - 1.f) / (m + 1.f), t2 = t * t;
  return e * 0.69314718f + 2.f * t * (1.f + t2 * (0.33333333f + t2 * (0.2f + t2 * (0.14285714f + t2 * 0.11111111f))));
}
IN vf vpow(vf a, float p) { return vexp(vlog(a) * p); }

struct V3 { vf x, y, z; };
IN V3 v3(float x, float y, float z) { return {F(x), F(y), F(z)}; }
IN V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
IN V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
IN V3 operator*(V3 a, V3 b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }
IN V3 operator*(V3 a, vf b) { return {a.x * b, a.y * b, a.z * b}; }
IN V3 operator*(V3 a, float b) { return {a.x * b, a.y * b, a.z * b}; }
IN V3 operator-(V3 a) { return {-a.x, -a.y, -a.z}; }
IN V3 &operator+=(V3 &a, V3 b) { a = a + b; return a; }
IN vf dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
IN vf length(V3 a) { return vsqrt(dot(a, a)); }
IN V3 norm(V3 a) { return a * (1.f / vsqrt(mx(dot(a, a), F(1e-24f)))); }
IN V3 sel(vi m, V3 a, V3 b) { return {sel(m, a.x, b.x), sel(m, a.y, b.y), sel(m, a.z, b.z)}; }
IN V3 reflect(V3 d, V3 n) { return d - n * (2.f * dot(d, n)); }
IN V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
IN vf len2(vf a, vf b) { return vsqrt(a * a + b * b); }
IN vf maxc(V3 a) { return mx(a.x, mx(a.y, a.z)); }

struct Rng {
  vu s;
  static ME vu mixu(vu x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16; return x; }
  void seed(uint32_t a, uint32_t b) {
    vu l; for (int i = 0; i < LANES; i++) l[i] = i;
    s = mixu(l + mixu(vu{} + a * 0x9e3779b9u) + b * 0x85ebca6bu);
  }
  vf next() { s = s * 747796405u + 2891336453u; vu w = ((s >> ((s >> 28) + 4)) ^ s) * 277803737u; w = (w >> 22) ^ w;
    return asF((vi)((w >> 9) | 0x3f800000u)) - 1.f; }
  V3 sphere() { vf z = next() * 2.f - 1.f, a = next() * (float)(2 * M_PI), r = vsqrt(1.f - z * z); return {r * vcos(a), r * vsin(a), z}; }
};
