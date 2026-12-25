// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

// Path tracer for the pictures of the Cybercore theme: signed distance fields, resin with real refraction,
// absorption and scattering, chrome, glowing filaments, light in dusty air with shadows, thin lens camera.
// Sixteen paths of one pixel are traced side by side. make.py builds and runs it.
//   render <gate|home|tile> <W> <H> <passes of 16 samples> <y0> <y1> <out.raw> <threads> [<x0> <x1>]
// out.raw: (y1-y0)*(x1-x0) pixels of 8 floats: rgb, air light rgb (without shadow), share of air light that is seen, depth.
#include "simd.h"
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>

// Look development: P0..P19 in the environment replace a number of the scene.
static float prm(int i, float def) { char n[8]; snprintf(n, 8, "P%d", i); const char *e = getenv(n); return e ? (float)atof(e) : def; }

struct Cam { V3 pos, fwd, right, up; float tanh_, focus, aperture, sx, sy; bool ortho = false; };
static Cam look(float px, float py, float pz, float tx, float ty, float tz, float roll, float fovDeg, float focus, float ap, float sx = 0, float sy = 0) {
  float f[3] = {tx - px, ty - py, tz - pz}, l = std::sqrt(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
  for (float &v : f) v /= l;
  float u0[3] = {std::sin(roll), std::cos(roll), 0};
  float r[3] = {f[1] * u0[2] - f[2] * u0[1], f[2] * u0[0] - f[0] * u0[2], f[0] * u0[1] - f[1] * u0[0]};
  l = std::sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]); for (float &v : r) v /= l;
  float u[3] = {r[1] * f[2] - r[2] * f[1], r[2] * f[0] - r[0] * f[2], r[0] * f[1] - r[1] * f[0]};
  return {v3(px, py, pz), v3(f[0], f[1], f[2]), v3(r[0], r[1], r[2]), v3(u[0], u[1], u[2]), std::tan(fovDeg * (float)M_PI / 360), focus, ap, sx, sy};
}

constexpr int NONE = 0, RESIN = 1, CHROME = 2, DARK = 3, GLOW = 4, LED = 5, WHITE = 6, GUN = 7, LINE = 8;

struct M3 { float m[9]; };
static M3 rotXYZ(float a, float b, float c) {  // rows: axes of the turned body
  float ca = cosf(a), sa = sinf(a), cb = cosf(b), sb = sinf(b), cc = cosf(c), sc = sinf(c);
  float X[9] = {1, 0, 0, 0, ca, -sa, 0, sa, ca}, Y[9] = {cb, 0, sb, 0, 1, 0, -sb, 0, cb}, Z[9] = {cc, -sc, 0, sc, cc, 0, 0, 0, 1};
  auto mul = [](const float *p, const float *q) { M3 r; for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) { r.m[i * 3 + j] = 0; for (int k = 0; k < 3; k++) r.m[i * 3 + j] += p[i * 3 + k] * q[k * 3 + j]; } return r; };
  M3 t = mul(X, Y); return mul(t.m, Z);
}
IN V3 mulT(const M3 &m, V3 p) { return {p.x * m.m[0] + p.y * m.m[3] + p.z * m.m[6], p.x * m.m[1] + p.y * m.m[4] + p.z * m.m[7], p.x * m.m[2] + p.y * m.m[5] + p.z * m.m[8]}; }

// A rectangular studio light far away: brightness 1 inside, soft border.
IN vf softbox(V3 d, const float *c, const float *u, float w, float h, float soft) {
  float r[3] = {u[1] * c[2] - u[2] * c[1], u[2] * c[0] - u[0] * c[2], u[0] * c[1] - u[1] * c[0]};
  vf t = d.x * c[0] + d.y * c[1] + d.z * c[2];
  vf it = 1.f / mx(t, F(1e-3f));
  vf x = vabs((d.x * r[0] + d.y * r[1] + d.z * r[2]) * it), y = vabs((d.x * u[0] + d.y * u[1] + d.z * u[2]) * it);
  return sel(t > 0.f, smooth(w + soft, w - soft, x) * smooth(h + soft, h - soft, y) * (.30f + .70f * smooth(-w, w, (d.x * r[0] + d.y * r[1] + d.z * r[2]) * it)), F(0.f));
}
struct Box { float c[3], u[3]; };
static Box mkbox(float cx, float cy, float cz, float ux, float uy, float uz) {
  Box b; float l = std::sqrt(cx * cx + cy * cy + cz * cz); b.c[0] = cx / l; b.c[1] = cy / l; b.c[2] = cz / l;
  float d = ux * b.c[0] + uy * b.c[1] + uz * b.c[2]; ux -= d * b.c[0]; uy -= d * b.c[1]; uz -= d * b.c[2];
  l = std::sqrt(ux * ux + uy * uy + uz * uz); b.u[0] = ux / l; b.u[1] = uy / l; b.u[2] = uz / l; return b;
}
IN vf hash1(vf n) { return fract(vsin(n * 12.9898f + 4.1f) * 43758.547f); }

template <class S> IN vi march(const S &s, V3 o, V3 d, vf tlim, vi act, vi inside, vf &t, int steps, float eps) {
  vi hit = I(0); t = F(0.f);
  for (int i = 0; i < steps; i++) {
    vf h = s.sd(o + d * t, inside, act);
    vi hh = act & (h < eps * (1.f + t * .12f));
    hit |= hh; act &= ~hh;
    t = sel(act, t + h * S::STEP, t);
    act &= t < tlim;
    if (!any(act)) break;
  }
  return hit;
}

#include "scene_gate.h"
#include "scene_home.h"
#include "scene_tile.h"

// ---------------------------------------------------------------- tracing
template <class S> IN V3 grad(const S &s, V3 p, vi inside, float e) {
  vi all = I(-1);
  vf a = s.sd(p + v3(e, -e, -e), inside, all), b = s.sd(p + v3(-e, -e, e), inside, all);
  vf c = s.sd(p + v3(-e, e, -e), inside, all), d = s.sd(p + v3(e, e, e), inside, all);
  return norm({a - b - c + d, -a - b + c + d, -a + b - c + d});
}
template <class S> static void pixel(const S &s, const Cam &cam, int W, int H, int x, int y, int passes, float *out) {
  double acc[8] = {0}, m2 = 0, mean = 0; int done = 0;
  Rng rng; rng.seed(x + y * 8192 + 17, 77);
  vf lx, ly; for (int i = 0; i < LANES; i++) { lx[i] = (i & 3) * .25f; ly[i] = (i >> 2) * .25f; }
  for (int pass = 0; pass < passes; pass++) {
    vf jx = lx + rng.next() * .25f, jy = ly + rng.next() * .25f;
    // tent filter, one pixel wide each side
    auto tent = [](vf u) { vf a = u * 2.f; return a < 1.f ? vsqrt(a) - 1.f : 1.f - vsqrt(2.f - a); };
    vf px = (toF(I(x)) + .5f + tent(jx) * .62f), py = (toF(I(y)) + .5f + tent(jy) * .62f);
    vf u = (px / (float)W * 2.f - 1.f) * ((float)W / H) + cam.sx, v = 1.f - py / (float)H * 2.f + cam.sy;
    V3 d = norm(cam.fwd + cam.right * (u * cam.tanh_) + cam.up * (v * cam.tanh_));
    V3 o = cam.pos;
    if (cam.ortho) { d = cam.fwd; o = o + cam.right * (u * cam.tanh_) + cam.up * (v * cam.tanh_); }
    if (cam.aperture > 0) {  // six-sided iris
      vf a = rng.next() * (float)(2 * M_PI), r = vsqrt(rng.next()) * cam.aperture;
      vf k = fract(a * (float)(6 / (2 * M_PI))) - .5f; r = r * .8660254f / vcos(k * (float)(M_PI / 3));
      V3 f = o + d * (cam.focus / dot(d, cam.fwd));
      o = o + cam.right * (r * vcos(a)) + cam.up * (r * vsin(a));
      d = norm(f - o);
    }
    V3 T = v3(1, 1, 1), L = v3(0, 0, 0);
    vi act = I(-1), inside = I(0);
    vf depth = F(S::FAR_), vis = F(1.f); V3 air0 = v3(0, 0, 0);
    vi sharp = I(-1);  // only passed clear resin or nothing so far: sees the backdrop, not the studio lights
    for (int b = 0; b < S::BOUNCES; b++) {
      vf tk = any(inside) ? s.thick(o) : F(0.f);
      vf ts = sel(inside, -vlog(1.f - rng.next()) / mix(F(S::SCATTER), F(S::SCATTER2), tk), F(S::FAR_));
      vf t; vi hit = march(s, o, d, ts, act, inside, t, b ? 70 : 170, b ? S::EPS * 1.7f : S::EPS);
      vf tt = sel(hit, t, ts);
      V3 ab = s.absorb(tt, tk);
      V3 Tn = sel(inside, T * ab, T);
      vi out_ = act & ~inside;
      V3 air = s.air(o, d, tt), ho = b < 3 && any(out_) ? s.holo(o, d, tt, b) : v3(0, 0, 0);
      if (b == 0) {
        depth = tt; air0 = air;
        L += sel(out_, ho, v3(0, 0, 0));
        if (pass < 6) { vf q; V3 pq = s.airSample(o, d, tt, rng.next(), q); vis = s.shadow(pq, rng); }
      } else L += sel(out_, T * (air + ho), v3(0, 0, 0));
      T = sel(act, Tn, T);
      vi miss = act & ~hit & ~inside;
      if (any(miss)) L += sel(miss, T * s.env(o, d, sharp), v3(0, 0, 0));
      vi scat = act & ~hit & inside;
      act &= ~miss;
      if (!any(act)) break;
      V3 p = o + d * tt;
      vi mat = I(0); V3 n = v3(0, 0, 0), le = v3(0, 0, 0), alb = v3(1, 1, 1); vf rough = F(0.f);
      vi h = act & hit;
      V3 nd = d, no = p; vi nin = inside;
      if (any(h)) {
        mat = s.mat(p, inside); mat = seli(h, mat, I(0));
        n = grad(s, p, inside, S::EPS * 1.5f); n = sel(dot(n, d) > 0.f, -n, n);
        s.surface(p, mat, le, alb, rough);
        L += sel(h, T * s.lamp(le, mat, sat(-dot(d, n))), v3(0, 0, 0));
        vi em = (mat == GLOW) | (mat == LED) | (mat == LINE);
        act &= ~(h & em); h &= ~em;
        vf c = sat(-dot(d, n));
        // resin
        vi rs = h & (mat == RESIN);
        vf u1 = rng.next();
        V3 rr = rng.sphere();
        if (any(rs)) {
          vf eta = sel(inside, F(1.46f), F(1.f / 1.46f));
          vf k = 1.f - eta * eta * (1.f - c * c);
          vf ct = vsqrt(k);
          vf rp = (eta * c - ct) / (eta * c + ct), rq = (eta * ct - c) / (eta * ct + c);
          vf fr = sel(k < 0.f, F(1.f), .5f * (rp * rp + rq * rq));
          vf q = b < 2 ? sel(k < 0.f, F(1.f), mx(fr, F(.30f))) : fr; vi rf = u1 < q;
          T = sel(rs, T * sel(rf, fr / q, (1.f - fr) / mx(1.f - q, F(1e-4f))), T);
          V3 dr = reflect(d, n), dt = norm(d * eta + n * (eta * c - ct));
          V3 x2 = sel(rf, dr, dt); x2 = norm(x2 + rr * (rough * .5f));
          nd = sel(rs, x2, nd);
          no = sel(rs, p + n * sel(rf, F(S::EPS * 5), F(-S::EPS * 5)), no);
          nin = seli(rs & ~rf, ~inside, nin);
          sharp &= ~(rs & rf);
        }
        vi cr = h & (mat == CHROME);
        if (any(cr)) {
          vf f5 = 1.f - c; f5 = f5 * f5 * f5 * f5 * f5;
          V3 fr = alb + (v3(1, 1, 1) - alb) * f5;
          V3 dr = reflect(d, n); V3 g = norm(dr + rr * rough); g = sel(dot(g, n) < 0.f, dr, g);
          nd = sel(cr, g, nd); no = sel(cr, p + n * (S::EPS * 5), no); T = sel(cr, T * fr, T); sharp &= ~cr;
        }
        vi df = h & ((mat == DARK) | (mat == WHITE) | (mat == GUN));
        if (any(df)) {
          vf f5 = 1.f - c; f5 = f5 * f5 * f5 * f5 * f5; vf fr = .045f + .955f * f5;
          vf q = b < 2 ? mx(fr, F(.5f)) : fr; vi rf = u1 < q;
          T = sel(df, T * sel(rf, fr / q, (1.f - fr) / mx(1.f - q, F(1e-4f))), T);
          V3 dr = reflect(d, n); V3 g = norm(dr + rr * rough); g = sel(dot(g, n) < 0.f, dr, g);
          V3 x2 = sel(rf, g, norm(n + rr * .999f));
          nd = sel(df, x2, nd); no = sel(df, p + n * (S::EPS * 5), no); T = sel(df & ~rf, T * alb, T); sharp &= ~df;
        }
      }
      if (any(scat)) {  // forward-leaning phase function
        float g = .35f; vf u1 = rng.next(); vf sq = (1.f - g * g) / (1.f - g + 2.f * g * u1);
        vf ct = clampv((1.f + g * g - sq * sq) / (2.f * g), -1.f, 1.f), st = vsqrt(1.f - ct * ct), ph = rng.next() * (float)(2 * M_PI);
        V3 a = norm(cross(d, sel(vabs(d.x) > .8f, v3(0, 1, 0), v3(1, 0, 0)))), bb = cross(d, a);
        nd = sel(scat, norm(a * (st * vcos(ph)) + bb * (st * vsin(ph)) + d * ct), nd); sharp &= ~scat;
      }
      o = no; d = nd; inside = nin;
      if (b > 1) { vf q = sat(maxc(T) * 1.5f); vf r = rng.next(); vi kill = r > q; act &= ~kill; T = T * (1.f / mx(q, F(1e-3f))); }
      if (!any(act)) break;
    }
    vf m = mx(maxc(L), F(1e-6f)); L = L * (mn(m, F(S::CLAMP)) / m);
    for (int i = 0; i < LANES; i++) {
      acc[0] += L.x[i]; acc[1] += L.y[i]; acc[2] += L.z[i]; acc[3] += air0.x[i]; acc[4] += air0.y[i]; acc[5] += air0.z[i];
      if (pass < 6) acc[6] += vis[i]; acc[7] += depth[i];
    }
    done++;
    { // stop early where the pixel is calm
      double g = 0; for (int i = 0; i < LANES; i++) g += std::pow(L.x[i] * .3 + L.y[i] * .5 + L.z[i] * .2, .45); g /= LANES; m2 += g * g; mean += g;
      if (done >= 4 && done >= passes / 5) { double m = mean / done, var = std::max(m2 / done - m * m, 0.) / (done - 1); if (var < S::NOISE * S::NOISE) break; }
    }
  }
  for (int i = 0; i < 8; i++) out[i] = (float)(acc[i] / ((i == 6 ? std::min(done, 6) : done) * LANES));
}

template <class S> static int run(int W, int H, int passes, int y0, int y1, const char *file, int threads, int x0, int x1) {
  S s; Cam cam = s.camera();
  std::vector<float> img((size_t)(x1 - x0) * (y1 - y0) * 8);
  std::atomic<int> next(y0);
  std::vector<std::thread> th;
  for (int k = 0; k < threads; k++) th.emplace_back([&] { for (int y; (y = next++) < y1;) for (int x = x0; x < x1; x++) pixel(s, cam, W, H, x, y, passes, &img[((size_t)(y - y0) * (x1 - x0) + x - x0) * 8]); });
  for (auto &t : th) t.join();
  FILE *f = fopen(file, "wb"); if (!f) return 1;
  fwrite(img.data(), 4, img.size(), f); fclose(f); return 0;
}

int main(int c, char **v) {
  if (c < 9) { fprintf(stderr, "render <scene> W H passes y0 y1 out.raw threads\n"); return 2; }
  std::string n = v[1]; int a[5]; for (int i = 0; i < 5; i++) a[i] = atoi(v[2 + i]);
  int th = atoi(v[8]), x0 = c > 10 ? atoi(v[9]) : 0, x1 = c > 10 ? atoi(v[10]) : a[0];
  if (n == "gate") return run<Gate>(a[0], a[1], a[2], a[3], a[4], v[7], th, x0, x1);
  if (n == "home") return run<Home>(a[0], a[1], a[2], a[3], a[4], v[7], th, x0, x1);
  if (n == "tile") return run<Tile>(a[0], a[1], a[2], a[3], a[4], v[7], th, x0, x1);
  return 2;
}
