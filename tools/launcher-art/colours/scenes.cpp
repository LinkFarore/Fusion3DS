// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

// The two pictures of the plain colour themes: soft plates in the shape of a tile that melt together.
//   home:    a satin sheet with a slow wave; groups of rounded squares rise from it, strong at the edges, faint in the middle.
//   details: terraces that start where the page draws the game, twist away and melt into a second, smaller source.
// The pictures are maps of light in grey; the app colours them with the ramps of each theme (themes.py).
//
// To make everything again: ./make.sh <launcher_themes folder> [work folder]     (clang++, python3 with numpy and Pillow)
#include "trace.h"
// Light of a photo studio: a dim room and rounded soft boxes.
static float softbox(V d, V dir, V up, float w, float h, float edge) {
  V x = norm(cross(up, dir)), y = cross(dir, x); float z = dot(d, dir); if (z <= .02f) return 0;
  float u = std::fabs(dot(d, x) / z) - w, v = std::fabs(dot(d, y) / z) - h, mu = std::max(u, 0.f), mv = std::max(v, 0.f);
  return smooth(edge, -edge * .2f, std::sqrt(mu * mu + mv * mv) + std::min(std::max(u, v), 0.f));
}
static const V UP = {0, 1, 0};
struct Key { V dir, up; float w, h, edge, power; };
static const Key kDetails = {norm(v3(-.95f, .95f, .62f)), UP, .42f, .42f, .26f, 9.0f}, kHome = {norm(v3(-.95f, 1.05f, .60f)), {0, 0, 1}, .42f, .42f, .30f, 7.0f};
static void useKey(Scene& S, const Key& k) {
  S.kd = k.dir; S.kx = norm(cross(k.up, k.dir)); S.ky = cross(k.dir, S.kx); S.kw = k.w + k.edge; S.kh = k.h + k.edge;
  S.lamp = [k](V d) { return k.power * softbox(d, k.dir, k.up, k.w, k.h, k.edge); };
}
static float studioDetails(V d) {
  float L = mixf(.10f, .40f, smooth(.1f, .95f, d.y * .5f + .5f)) + .10f * std::max(d.z, 0.f);
  L += 1.3f * softbox(d, norm(v3(1.0f, .35f, .30f)), UP, .22f, .8f, .25f);
  return L;
}
static float studioHome(V d) {
  float L = mixf(.10f, .34f, smooth(.0f, .9f, d.y * .5f + .5f));
  L += .8f * softbox(d, norm(v3(.95f, -.35f, .45f)), v3(0, 0, 1), .3f, .5f, .4f);
  return L;
}
static const M ID = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
static Plate plate(V c, M m, float a, float r, float t, float e) {
  Plate p; p.c = c; p.m = m; p.n = 1; p.s[0] = {0, 0, a, r}; p.k = .1f; p.t = t; p.e = e; p.alb = .84f; p.rough = .22f; p.trans = .25f; return p;
}
static float waveExact(float x, float y) {
  float s = x * .80f + y * .60f, t = -x * .60f + y * .80f;
  return .74f * std::sin(t * .40f + .60f * std::sin(s * .24f + .4f) - .3f) + .22f * std::sin(s * .27f + 1.f);
}
// The same from a table: fast, good enough for finding a hit; normals use the exact one.
static std::vector<float> table; static const int TN = 2048; static const float TR = 24;
static void makeTable() { table.resize(TN * TN); for (int j = 0; j < TN; j++) for (int i = 0; i < TN; i++) table[j * TN + i] = waveExact((i * 2.f / TN - 1) * TR, (j * 2.f / TN - 1) * TR); }
static float wave(float x, float y) {
  float u = (x / TR + 1) * (TN * .5f), v = (y / TR + 1) * (TN * .5f); int i = (int)u, j = (int)v; if (u < 0 || v < 0 || i >= TN - 1 || j >= TN - 1) return waveExact(x, y);
  u -= i; v -= j; const float* p = &table[j * TN + i]; return mixf(mixf(p[0], p[1], u), mixf(p[TN], p[TN + 1], u), v);
}
// One group on the grid of the home picture: a square of n cells with its corner at x, y; a second one of m cells
// that melts into it (0 = none); further terraces on top, moved to one side; how far the group floats; its tilt.
struct Group { int x, y, n, mx, my, m, tiers; float dx, dy, lift, tx, ty; };
static const Group kGroups[] = {
  {-9, -1, 4, -5, -1, 2, 1, .35f, -.30f, .09f, .008f, -.010f},     // upper left, over the bright slope
  {-1, 3, 3, 2, 3, 2, 1, -.4f, .5f, .10f, -.012f, .010f},        // top
  {5, -2, 4, 3, -2, 2, 2, .4f, -.3f, .10f, -.008f, .012f},       // right
  {-6, -6, 3, 0, 0, 0, 1, .4f, -.5f, .08f, .012f, .010f},        // lower left
  {1, -6, 3, 0, 0, 0, 1, .5f, -.5f, .07f, -.010f, .0f},          // bottom
  {5, 4, 2, 7, 3, 3, 0, 0, 0, .10f, .0f, .015f},                 // upper right
  {-9, -4, 2, 0, 0, 0, 0, 0, 0, .05f, .010f, .0f},
  {-3, -3, 3, 0, 0, 0, 0, 0, 0, -.026f, .0f, .0f}, {1, 0, 2, 0, 0, 0, 0, 0, 0, -.018f, .0f, .0f},   // ghosts in the middle
  {-5, 2, 1, 0, 0, 0, 0, 0, 0, .05f, .0f, .0f}, {-7, -5, 1, 0, 0, 0, 0, 0, 0, .03f, .0f, .0f}, {-3, -4, 1, 0, 0, 0, 0, 0, 0, .015f, .0f, .0f},
  {4, -4, 1, 0, 0, 0, 0, 0, 0, .03f, .0f, .0f}, {5, -3, 1, 0, 0, 0, 0, 0, 0, .02f, .0f, .0f}, {4, 1, 1, 0, 0, 0, 0, 0, 0, -.008f, .0f, .0f},
  {5, 2, 1, 0, 0, 0, 0, 0, 0, .02f, .0f, .0f}, {-3, 4, 1, 0, 0, 0, 0, 0, 0, .06f, .0f, .0f},
};
static void sceneHome(Scene& S) {
  S.env = studioHome; useKey(S, kHome); makeTable(); S.ground = wave; S.fine = waveExact; S.gTop = .97f; S.gLip = .92f; S.gAlb = .84f; S.gRough = .42f;
  S.look(v3(.8f, -3.2f, 12.5f), v3(0, .1f, 0), UP); S.fov = .37f; S.focus = len(S.eye); S.lens = .09f;
  const float cs = 1.02f, ang = -.30f, gap = .15f; const M m = {{std::cos(ang), std::sin(ang), 0}, {-std::sin(ang), std::cos(ang), 0}, {0, 0, 1}};
  auto half = [&](int n) { return (n * cs - gap) * .5f; };
  auto square = [&](float x, float y, float a) { return Sq{x, y, a, std::min(a * .60f, .72f)}; };
  for (const Group& g : kGroups) {
    float a = half(g.n), t = .045f + .012f * g.n; V c = m.x * ((g.x + g.n * .5f) * cs) + m.y * ((g.y + g.n * .5f) * cs);
    Plate p = plate(c, m, a, a, t, t * .92f); p.s[0] = square(0, 0, a); p.trans = 0; p.rough = .34f; p.bent = true;
    if (g.m) { p.n = 2; p.k = .95f; p.s[1] = square((g.mx + g.m * .5f - g.x - g.n * .5f) * cs, (g.my + g.m * .5f - g.y - g.n * .5f) * cs, half(g.m)); }
    p.lift = -t + .045f + .010f * g.n + g.lift; p.tx = g.tx; p.ty = g.ty; S.add(p);
    float x = 0, y = 0, lift = p.lift;
    for (int k = 1; k <= g.tiers; k++) {
      float b = a - .46f - .02f * k; if (b < .2f) break;
      x += g.dx * (a - b) * .75f; y += g.dy * (a - b) * .75f; a = b;
      Plate o = p; o.n = 1; o.c = c + m.x * x + m.y * y; o.s[0] = square(0, 0, b); o.t = t * .85f; o.e = o.t * .92f;
      lift += t * 1.7f + .035f + .25f * g.lift; o.lift = lift + g.tx * x + g.ty * y; S.add(o);
    }
  }
}
static void sceneDetails(Scene& S) {
  S.env = studioDetails; useKey(S, kDetails);
  S.strip = [](V d) { return 5.5f * softbox(d, norm(v3(.16f, .10f, 1.f)), v3(.45f, 1, 0), .05f, 1.2f, .22f); };   // the gloss on the faces
  S.look(v3(0, -.9f, 11.f), v3(0, 0, 0), UP); S.fov = .40f; S.focus = 10.6f; S.lens = .11f;
  S.back = [](float, float) { return .05f; };
  // Terraces of the shape of a tile. They start where the page draws the game and twist away from it; a second,
  // smaller source sits at the upper right, and the outer terraces of the two melt together.
  float a = 2.44f, x = -4.44f, y = .50f, z = .75f, th = 0, dz = .36f; const int N = 13, FROM = 4; const float X2 = 6.1f, Y2 = 3.35f;
  for (int i = 0; i < N; i++) {
    M m = rotm(ID, v3(0, 0, 1), th); m = rotm(m, v3(1, 0, 0), .006f * i); m = rotm(m, v3(0, 1, 0), .008f * i);
    float t = .10f + .008f * i, alb = mixf(.88f, .56f, smooth(1, N - 1.f, i)); Plate p = plate(v3(x, y, z), m, a, a * .40f, t, t * .9f); p.trans = .12f; p.alb = alb;
    if (i >= FROM) {
      float b = .95f + (i - FROM) * .62f + .05f * (i - FROM) * (i - FROM); V d = toLocal(m, v3(X2 - x, Y2 - y, 0));
      p.n = 2; p.k = 2.2f; p.s[1] = {d.x, d.y, b, b * .42f};
    }
    S.add(p);
    float na = a * 1.18f + .05f; x += (na - a) * .16f; y -= (na - a) * .10f; a = na; th -= .085f; z -= dz; dz *= 1.05f;
  }
}
// scenes <home|details> <width> <samples> <raw file> [first row, last row, pass]
int main(int c, char** v) {
  std::string what = v[1]; int w = atoi(v[2]), h = w * 9 / 16, spp = atoi(v[3]), y0 = c > 5 ? atoi(v[5]) : 0, y1 = c > 6 ? atoi(v[6]) : h, pass = c > 7 ? atoi(v[7]) : 0;
  Scene S; if (what == "home") sceneHome(S); else sceneDetails(S);
  S.done(); std::vector<float> o; render(S, w, h, y0, std::min(y1, h), spp, 2, 7 + 7919 * pass, o);
  FILE* f = fopen(v[4], "wb"); fwrite(o.data(), 4, o.size(), f); fclose(f);
}
