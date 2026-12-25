// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

// Small path tracer for rounded-square plates (signed distance fields inside a BVH) on a curved ground.
// Grey only: one channel of light. Used by scenes.cpp.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <thread>
#include <atomic>
#include <vector>
#include <string>

struct V { float x, y, z; };
static inline V v3(float x, float y, float z) { return {x, y, z}; }
static inline V operator+(V a, V b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
static inline V operator-(V a, V b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
static inline V operator-(V a) { return {-a.x, -a.y, -a.z}; }
static inline V operator*(V a, float s) { return {a.x * s, a.y * s, a.z * s}; }
static inline float dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static inline V cross(V a, V b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
static inline float len(V a) { return std::sqrt(dot(a, a)); }
static inline V norm(V a) { return a * (1.f / len(a)); }
static inline float clampf(float x, float a, float b) { return x < a ? a : x > b ? b : x; }
static inline float smooth(float a, float b, float x) { x = clampf((x - a) / (b - a), 0, 1); return x * x * (3 - 2 * x); }
static inline float mixf(float a, float b, float t) { return a + (b - a) * t; }
static const float PI = 3.14159265358979f;

struct M { V x, y, z; };  // columns: the axes of the plate in the world
static inline V toLocal(const M& m, V p) { return {dot(m.x, p), dot(m.y, p), dot(m.z, p)}; }
static inline V toWorld(const M& m, V p) { return m.x * p.x + m.y * p.y + m.z * p.z; }
static inline V rotv(V p, V k, float a) {
  float c = std::cos(a), s = std::sin(a);
  return p * c + cross(k, p) * s + k * (dot(k, p) * (1 - c));
}
static inline M rotm(M m, V k, float a) { return {rotv(m.x, k, a), rotv(m.y, k, a), rotv(m.z, k, a)}; }

// One plate: up to two rounded squares in one plane, fused by a smooth union, with a rounded edge.
struct Sq { float x, y, a, r; };
struct Plate {
  V c; M m; Sq s[2]; int n; float k;      // k: how soft the fusion is
  float t, e;                             // half thickness, edge radius
  float alb, rough, trans;                // reflectance, roughness of the coat, share of light that goes through
  float dish = 0;                         // depth of the shallow dish in its face
  bool bent = false;                      // true: lies on the ground and follows its curve, "lift" above it, with a tilt
  float lift = 0, tx = 0, ty = 0;
  V lo, hi;                               // box in the plate's own axes
};
static inline float sq2(const Sq& s, float x, float y) {
  float qx = std::fabs(x - s.x) - (s.a - s.r), qy = std::fabs(y - s.y) - (s.a - s.r);
  float mx = qx > 0 ? qx : 0, my = qy > 0 ? qy : 0;
  return std::sqrt(mx * mx + my * my) + std::min(std::max(qx, qy), 0.f) - s.r;
}
static inline float plan(const Plate& p, float x, float y) {
  float d = sq2(p.s[0], x, y);
  if (p.n > 1) {
    float b = sq2(p.s[1], x, y), h = std::max(p.k - std::fabs(d - b), 0.f) / p.k;
    d = std::min(d, b) - h * h * h * p.k * (1.f / 6);
  }
  return d;
}
static inline float sdf(const Plate& p, V q) {
  float d = plan(p, q.x, q.y);
  float t = p.t;
  if (p.dish > 0) t -= p.dish * smooth(-p.s[0].r * .16f, -p.s[0].r * .62f, d);
  float wx = d + p.e, wy = std::fabs(q.z) - t + p.e;
  float mx = wx > 0 ? wx : 0, my = wy > 0 ? wy : 0;
  return std::min(std::max(wx, wy), 0.f) + std::sqrt(mx * mx + my * my) - p.e;
}
static inline V grad(const Plate& p, V q) {
  const float h = 6e-4f;
  float a = sdf(p, q + v3(h, -h, -h)), b = sdf(p, q + v3(-h, -h, h)), c = sdf(p, q + v3(-h, h, -h)), d = sdf(p, q + v3(h, h, h));
  return norm(v3(a - b - c + d, -a - b + c + d, -a + b - c + d));
}

struct Hit { float t = 1e30f; V n; int id = -1; };  // id -2: the ground
struct Node { V lo, hi; int a, b; };                // leaf: b < 0, a = first, -b = count

struct Scene {
  std::vector<Plate> P;
  std::vector<int> order;
  std::vector<Node> nodes;
  std::vector<V> BL, BH;                            // boxes of the plates in the world
  float (*ground)(float, float) = nullptr;          // height of the ground, null = none
  float (*fine)(float, float) = nullptr;            // the same, exact, for normals
  float gAlb = .8f, gRough = .3f, gLip = .75f, gTop = 10;
  std::function<float(V)> env, lamp, strip;         // light from a direction: the room, the main lamp, one that only gloss shows
  std::function<float(float, float)> back;          // what the camera sees where nothing is (0..1 across, 0..1 down)
  V eye, X, Y, Z; float fov = .5f, focus = 5, lens = 0, shiftx = 0, shifty = 0;
  int bounces = 5;
  V kd, kx, ky; float kw = 0, kh = 0;               // window (direction, axes, half size at distance 1) of the main light, sampled by shadow rays

  void add(Plate p) {
    p.lo = v3(1e9f, 1e9f, -p.t); p.hi = v3(-1e9f, -1e9f, p.t);
    for (int i = 0; i < p.n; i++) {
      float g = p.n > 1 ? p.k * .17f : 0;
      p.lo.x = std::min(p.lo.x, p.s[i].x - p.s[i].a - g); p.lo.y = std::min(p.lo.y, p.s[i].y - p.s[i].a - g);
      p.hi.x = std::max(p.hi.x, p.s[i].x + p.s[i].a + g); p.hi.y = std::max(p.hi.y, p.s[i].y + p.s[i].a + g);
    }
    P.push_back(p);
  }
  void look(V from, V at, V up) { eye = from; Z = norm(at - from); X = norm(cross(Z, up)); Y = cross(X, Z); }

  V local(const Plate& p, V w, bool exact = false) const {
    V d = w - p.c; if (!p.bent) return toLocal(p.m, d);
    float x = dot(p.m.x, d), y = dot(p.m.y, d); return v3(x, y, w.z - (exact ? fine : ground)(w.x, w.y) - p.lift - p.tx * x - p.ty * y);
  }
  V normal(const Plate& p, V w) const {
    if (!p.bent) return toWorld(p.m, grad(p, toLocal(p.m, w - p.c)));
    const float h = 1e-3f; auto f = [&](V q) { return sdf(p, local(p, q, true)); };
    float a = f(w + v3(h, -h, -h)), b = f(w + v3(-h, -h, h)), c = f(w + v3(-h, h, -h)), d = f(w + v3(h, h, h));
    return norm(v3(a - b - c + d, -a - b + c + d, -a + b - c + d));
  }
  void box(int i, V& lo, V& hi) const {
    const Plate& p = P[i];
    if (p.bent) {
      lo = v3(1e9f, 1e9f, 1e9f); hi = -lo; const int K = 12;
      for (int a = 0; a <= K; a++) for (int b = 0; b <= K; b++) {
        float x = mixf(p.lo.x, p.hi.x, a / float(K)), y = mixf(p.lo.y, p.hi.y, b / float(K)); V w = p.c + p.m.x * x + p.m.y * y;
        float z = ground(w.x, w.y) + p.lift + p.tx * x + p.ty * y;
        lo = v3(std::min(lo.x, w.x), std::min(lo.y, w.y), std::min(lo.z, z - p.t - .02f)); hi = v3(std::max(hi.x, w.x), std::max(hi.y, w.y), std::max(hi.z, z + p.t + .02f));
      }
      return;
    }
    V c = (p.lo + p.hi) * .5f, h = (p.hi - p.lo) * .5f;
    V w = p.c + toWorld(p.m, c);
    V e = {std::fabs(p.m.x.x) * h.x + std::fabs(p.m.y.x) * h.y + std::fabs(p.m.z.x) * h.z,
           std::fabs(p.m.x.y) * h.x + std::fabs(p.m.y.y) * h.y + std::fabs(p.m.z.y) * h.z,
           std::fabs(p.m.x.z) * h.x + std::fabs(p.m.y.z) * h.y + std::fabs(p.m.z.z) * h.z};
    lo = w - e; hi = w + e;
  }
  int build(int f, int n) {
    Node nd; nd.lo = v3(1e9f, 1e9f, 1e9f); nd.hi = -nd.lo;
    for (int i = f; i < f + n; i++) {
      V l = BL[order[i]], h = BH[order[i]];
      nd.lo = v3(std::min(nd.lo.x, l.x), std::min(nd.lo.y, l.y), std::min(nd.lo.z, l.z));
      nd.hi = v3(std::max(nd.hi.x, h.x), std::max(nd.hi.y, h.y), std::max(nd.hi.z, h.z));
    }
    int me = (int)nodes.size(); nodes.push_back(nd);
    if (n <= 2) { nodes[me].a = f; nodes[me].b = -n; return me; }
    V d = nd.hi - nd.lo; int ax = d.x > d.y ? (d.x > d.z ? 0 : 2) : (d.y > d.z ? 1 : 2);
    std::nth_element(order.begin() + f, order.begin() + f + n / 2, order.begin() + f + n, [&](int a, int b) {
      return ax == 0 ? P[a].c.x < P[b].c.x : ax == 1 ? P[a].c.y < P[b].c.y : P[a].c.z < P[b].c.z; });
    int l = build(f, n / 2), r = build(f + n / 2, n - n / 2);
    nodes[me].a = l; nodes[me].b = r; return me;
  }
  void done() { order.resize(P.size()); for (size_t i = 0; i < P.size(); i++) order[i] = (int)i; nodes.clear(); BL.resize(P.size()); BH.resize(P.size()); for (size_t i = 0; i < P.size(); i++) box((int)i, BL[i], BH[i]); if (!P.empty()) build(0, (int)P.size()); }

  static inline bool slab(V lo, V hi, V o, V i, float& a, float& b) {
    float x0 = (lo.x - o.x) * i.x, x1 = (hi.x - o.x) * i.x, y0 = (lo.y - o.y) * i.y, y1 = (hi.y - o.y) * i.y, z0 = (lo.z - o.z) * i.z, z1 = (hi.z - o.z) * i.z;
    float n = std::max(std::max(std::min(x0, x1), std::min(y0, y1)), std::min(z0, z1)), f = std::min(std::min(std::max(x0, x1), std::max(y0, y1)), std::max(z0, z1));
    if (f < std::max(n, a) || n > b) return false;
    a = std::max(n, a); b = std::min(b, f); return true;
  }
  static inline V inv(V d) { auto f = [](float v) { return 1.f / (std::fabs(v) < 1e-9f ? 1e-9f : v); }; return v3(f(d.x), f(d.y), f(d.z)); }

  Hit cast(V o, V d, bool any = false) const {     // any: only asks if something is in the way
    Hit h; V id = inv(d);
    int st[64], sp = 0; if (!nodes.empty()) st[sp++] = 0;
    while (sp) {
      if (any && h.id >= 0) return h;
      const Node& n = nodes[st[--sp]]; float a = 0, b = h.t;
      if (!slab(n.lo, n.hi, o, id, a, b)) continue;
      if (n.b >= 0) { st[sp++] = n.a; st[sp++] = n.b; continue; }
      for (int i = n.a; i < n.a - n.b; i++) {
        const Plate& p = P[order[i]];
        if (p.bent) {
          V l, u; l = BL[order[i]]; u = BH[order[i]]; float t0 = 0, t1 = h.t; if (!slab(l, u, o, id, t0, t1)) continue;
          float t = t0; for (int s = 0; s < 96; s++) { float e = sdf(p, local(p, o + d * t)); if (e < 2e-4f) { if (t < h.t) { h.t = t; h.id = order[i]; } break; } t += e * gLip; if (t > t1) break; }
          continue;
        }
        V lo = toLocal(p.m, o - p.c), ld = toLocal(p.m, d);
        float t0 = 0, t1 = h.t; if (!slab(p.lo - v3(1e-4f, 1e-4f, 1e-4f), p.hi + v3(1e-4f, 1e-4f, 1e-4f), lo, inv(ld), t0, t1)) continue;
        float t = t0; bool ok = false;
        for (int s = 0; s < 96; s++) { float e = sdf(p, lo + ld * t); if (e < 1.2e-4f) { ok = true; break; } t += e * (p.dish > 0 ? .85f : .97f); if (t > t1) break; }
        if (ok && t < h.t) { h.t = t; h.id = order[i]; }
      }
    }
    if (ground) {
      // The ground is lower than gTop: skip the empty space above it.
      float t = o.z > gTop ? (d.z < 0 ? (gTop - o.z) / d.z : 1e30f) : 0;
      for (int s = 0; s < 200 && t < h.t && t < 200; s++) {
        V p = o + d * t; float e = p.z - ground(p.x, p.y);
        if (e < 2e-4f) { h.t = t; h.id = -2; break; }
        if (d.z > 0 && p.z > gTop) break;
        t += e * gLip;
      }
    }
    if (any) return h;
    if (h.id >= 0) h.n = normal(P[h.id], o + d * h.t);
    else if (h.id == -2) { V p = o + d * h.t; const float e = 2e-3f; h.n = norm(v3(fine(p.x - e, p.y) - fine(p.x + e, p.y), fine(p.x, p.y - e) - fine(p.x, p.y + e), 2 * e)); }
    return h;
  }
};

// Sobol points with Owen scrambling (Burley 2020), two dimensions at a time.
static inline uint32_t rev(uint32_t x) { return __builtin_bitreverse32(x); }
static inline uint32_t hashu(uint32_t x) { x ^= x >> 16; x *= 0x7feb352d; x ^= x >> 15; x *= 0x846ca68b; x ^= x >> 16; return x; }
static inline uint32_t lk(uint32_t x, uint32_t s) { x += s; x ^= x * 0x6c50b47cu; x ^= x * 0xb82f1e52u; x ^= x * 0xc7afe638u; x ^= x * 0x8d22f6e6u; return x; }
static inline uint32_t owen(uint32_t x, uint32_t s) { return rev(lk(rev(x), s)); }
struct Rng {
  uint32_t i, seed, dim = 0;
  void two(float& a, float& b) {
    uint32_t s = hashu(seed + 0x9e3779b9u * ++dim), n = owen(i, s), x = rev(n), y = 0;
    for (uint32_t v = 1u << 31, k = n; k; k >>= 1, v ^= v >> 1) if (k & 1) y ^= v;
    a = std::min(owen(x, hashu(s ^ 0xa511e9b3u)) * 2.3283064e-10f, .9999999f);
    b = std::min(owen(y, hashu(s ^ 0x63d83595u)) * 2.3283064e-10f, .9999999f);
  }
};
static inline void basis(V n, V& a, V& b) { float s = std::copysign(1.f, n.z), k = -1.f / (s + n.z), m = n.x * n.y * k; a = v3(1 + s * n.x * n.x * k, s * m, -s * n.x); b = v3(m, s + n.y * n.y * k, -n.y); }
static inline V cosdir(V n, float u, float w) { V a, b; basis(n, a, b); float r = std::sqrt(u), f = 2 * PI * w; return norm(a * (r * std::cos(f)) + b * (r * std::sin(f)) + n * std::sqrt(1 - u)); }

// Light of the main lamp on a point (one shadow ray).
static inline float direct(const Scene& S, V p, V n, Rng& R) {
  float u, v; R.two(u, v); V d = norm(S.kd + S.kx * ((2 * u - 1) * S.kw) + S.ky * ((2 * v - 1) * S.kh)); float c = dot(d, n); if (c <= 0) return 0;
  float z = dot(d, S.kd), e = S.lamp(d); if (e <= 0 || S.cast(p, d, true).id != -1) return 0;
  return e * c / PI * 4 * S.kw * S.kh * z * z * z;
}

static float radiance(const Scene& S, V o, V d, Hit h, Rng& R) {
  float T = 1, L = 0; bool gloss = true;             // gloss: the last bounce saw the lamp itself
  for (int b = 0;; b++) {
    if (h.id == -1) { L += T * (S.env(d) + (gloss ? S.lamp(d) + (S.strip ? S.strip(d) : 0) : 0)); break; }
    if (b >= S.bounces) { L += T * .30f; break; }
    V p = o + d * h.t, n = h.n; if (dot(n, d) > 0) n = n - d * (1.02f * dot(n, d)), n = norm(n);
    float alb = S.gAlb, ro = S.gRough, tr = 0; if (h.id >= 0) { const Plate& q = S.P[h.id]; alb = q.alb; ro = q.rough; tr = q.trans; }
    float c = clampf(-dot(n, d), 0, 1), F = .042f + .958f * std::pow(1 - c, 5.f) * (1 - ro * .6f);
    float ps = b == 0 ? clampf(F * 2.2f, .18f, .8f) : clampf(F, .06f, .9f), u, w, u2, w2; R.two(u, w); R.two(u2, w2);
    V nd;
    if (w2 < ps) {                                   // glossy coat
      float a = ro * ro, ct = std::sqrt((1 - u) / (1 + (a * a - 1) * u)), sn = std::sqrt(std::max(0.f, 1 - ct * ct)), f = 2 * PI * w;
      V x, y; basis(n, x, y); V m = norm(x * (sn * std::cos(f)) + y * (sn * std::sin(f)) + n * ct);
      nd = norm(d - m * (2 * dot(d, m))); if (dot(nd, n) <= 0) nd = norm(nd - n * (1.05f * dot(nd, n)));
      T *= F / ps; o = p + n * 1.2e-3f; gloss = true;
    } else {
      T *= (1 - F) / (1 - ps);
      if (u2 < tr) {                                 // light that comes through the plate from its other side
        const Plate& q = S.P[h.id]; V i = cosdir(-n, u, w), lo = toLocal(q.m, p - n * 2e-3f - q.c), ld = toLocal(q.m, i); float t = 1e-3f;
        for (int s = 0; s < 40; s++) { float e = -sdf(q, lo + ld * t); if (e < 3e-4f) break; t += e; }
        T *= std::exp(-t * 1.1f) * .97f; V e = p - n * 2e-3f + i * t, en = toWorld(q.m, grad(q, toLocal(q.m, e - q.c))); float a, g; R.two(a, g);
        o = e + en * 1.5e-3f; L += T * direct(S, o, en, R); nd = cosdir(en, a, g);
      } else { T *= alb; o = p + n * 1.2e-3f; L += T * direct(S, o, n, R); nd = cosdir(n, u, w); }
      gloss = false;
    }
    if (T < .002f) break;
    d = nd; h = S.cast(o, d);
  }
  return L;
}

// Renders rows y0..y1 and appends nothing: a raw float file of w*(y1-y0) values.
static void render(const Scene& S, int w, int h, int y0, int y1, int spp, int threads, uint32_t seed, std::vector<float>& out) {
  out.assign((size_t)w * (y1 - y0), 0); std::atomic<int> next{y0};
  auto work = [&] {
    for (int y; (y = next++) < y1;) for (int x = 0; x < w; x++) {
      double sum = 0;
      for (int s = 0; s < spp; s++) {
        Rng R{(uint32_t)s, hashu(hashu(x + 71993u * y) + seed)}; float a, b, l, m; R.two(a, b); R.two(l, m);
        auto tent = [](float u) { return u < .5f ? std::sqrt(2 * u) - 1 : 1 - std::sqrt(2 - 2 * u); };
        float px = (x + .5f + tent(a) * .95f) / w, py = (y + .5f + tent(b) * .95f) / h;
        float sx = (2 * px - 1) * S.fov * w / h + S.shiftx, sy = (1 - 2 * py) * S.fov + S.shifty;
        V d = norm(S.Z + S.X * sx + S.Y * sy), o = S.eye;
        if (S.lens > 0) { float r = S.lens * std::sqrt(l), f = 2 * PI * m; V F = o + d * (S.focus / dot(d, S.Z)); o = o + S.X * (r * std::cos(f)) + S.Y * (r * std::sin(f)); d = norm(F - o); }
        Hit hit = S.cast(o, d);
        float v = hit.id == -1 && S.back ? S.back(px, py) : radiance(S, o, d, hit, R);
        sum += std::min(v, 6.f);
      }
      out[(size_t)w * (y - y0) + x] = (float)(sum / spp);
    }
  };
  std::vector<std::thread> t; for (int i = 0; i < threads; i++) t.emplace_back(work); for (auto& x : t) x.join();
}
