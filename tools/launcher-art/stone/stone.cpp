// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

// The "Stone" theme, geometry, materials and light. See render.py for how to run it.
#include "engine.h"

struct Rect { float x0, y0, x1, y1; };
struct BlockHit { float d; int id; float lx, ly; };

// Distance to the edge of the nearest block (positive inside). Neighbours share the warp, so joints stay fitted.
static BlockHit blocks(const std::vector<Rect>& B, float x, float y, float s, float gap, float corner, uint32_t seed) {
    float wx = x + s * (13 * fbm(x, y, 760 * s, 2, .5f, seed + 1)), wy = y + s * (11 * fbm(x, y, 840 * s, 2, .5f, seed + 2));
    BlockHit b{-1e9f, -1, 0, 0};
    for (int i = 0; i < (int)B.size(); i++) {
        const Rect& r = B[i]; if (wx < r.x0 - 40 || wx > r.x1 + 40 || wy < r.y0 - 40 || wy > r.y1 + 40) continue;
        float cx = (r.x0 + r.x1) * .5f, cy = (r.y0 + r.y1) * .5f, rot = (rnd(i, 1, seed) - .5f) * .011f; float X = wx - cx, Y = wy - cy, xx = X + rot * Y, yy = Y - rot * X;
        float ex = (r.x1 - r.x0) * .5f - gap * (.35f + .5f * rnd(i, xx > 0 ? 2 : 3, seed)) - std::fabs(xx), ey = (r.y1 - r.y0) * .5f - gap * (.35f + .5f * rnd(i, yy > 0 ? 4 : 5, seed)) - std::fabs(yy);
        float c = corner * (.6f + .9f * rnd(i, (xx > 0) * 2 + (yy > 0) + 6, seed));
        float d = ex < c && ey < c ? c - std::hypot(c - ex, c - ey) : std::min(ex, ey);
        if (d > b.d) b = {d, i, xx, yy};
    }
    return b;
}

// Profile of a worn edge with broken flakes: d distance inside the edge, returns height below the face (<= 0)
static float edge(float d, float x, float y, float s, float bevel, float chips, uint32_t seed) {
    x /= s; y /= s; d /= s;
    d += 2.6f * fbm(x, y, 70, 2, .5f, seed + 5) + 1.3f * fbm(x, y, 15, 3, .55f, seed + 6);
    float r = bevel, t = clamp01(1 - d / r), h = d > r ? 0 : d > 0 ? -r * (1 - std::sqrt(std::max(0.f, 1 - t * t))) : -r + d * 3;
    float big = fbm(x, y, 190, 2, .6f, seed + 7), cw = chips * (std::max(0.f, big - .12f) * 74 + std::max(0.f, fbm(x, y, 60, 2, .5f, seed + 8) - .25f) * 30);
    float wx = x + 5 * fbm(x, y, 22, 2, .5f, seed + 9), wy = y + 5 * fbm(x, y, 22, 2, .5f, seed + 10);
    float c = (d - cw) * .8f + (scoop(wx / 34, wy / 27, seed + 11) - .22f) * 19 + (scoop(wx / 11, wy / 10, seed + 12) - .25f) * 4.5f;
    return s * smin(h, c, 2.5f);
}

struct Mat { float h; V3 a; };
// Weathered face of a stone: relief and colour of the bare mineral
static float g_rough = 1;  // how weathered the faces are
static Mat rock(float x, float y, float s, uint32_t id, float speck, float vein) {
    x = x / s + (id * 37 % 101) * 57.f; y = y / s + (id * 53 % 97) * 61.f; uint32_t S = 1000;
    float gt = t_texel; t_texel /= s;
    float lo = fbm(x, y, 460, 3, .5f, S), mid = fbm(x, y, 96, 4, .5f, S + 20), fine = fbm(x, y, 11, 4, .62f, S + 40);
    float wr = g_rough * (.55f + .9f * sstep(-.35f, .45f, fbm(x, y, 300, 2, .5f, S + 45))); float h = 8.5f * lo + 2.9f * mid * (.4f + .6f * wr) + .36f * fine * wr;
    if (g_rough > 1) { float sc = scoop((x + 6 * mid) / 58, (y + 6 * fine) / 44, S + 46), sm = scoop(x / 17, y / 14, S + 47); h += (g_rough - 1) * wr * (2.6f * (sc - .25f) + 1.0f * (sm - .25f)); }
    // a thin skin has come off in places
    float sp = fbm(x, y, 420, 2, .5f, S + 60) + .20f * fbm(x, y, 70, 4, .5f, S + 70);
    float skin = sstep(.42f, .475f, sp), skin2 = sstep(.60f, .66f, sp); h -= 3.0f * skin + 2.6f * skin2; h -= skin * 1.1f * fbm(x, y, 38, 3, .6f, S + 75);
    // pits
    Wor p = worley(x / 25, y / 25, S + 80); float pr = (p.id & 255) / 255.f; float pd = sstep(-.25f, .45f, fbm(x, y, 240, 2, .5f, S + 82)); if (pr > .72f - .12f * (g_rough - 1)) { float k = std::max(0.f, pr - .72f), r = (.07f + .42f * k * k * 9) * (.5f + pd); float q = sstep(r, r * .2f, p.f1 + .07f * fine); h -= q * (1.0f + 7.f * k) * pd * (.5f + .5f * g_rough); }
    // old tool marks, almost gone
    h += .30f * fbm(x + y * .5f, (y - x * .5f) * 4.f, 60, 2, .5f, S + 90) * sstep(-.2f, .3f, fbm(x, y, 330, 1, 1, S + 95));
    // colour
    float warm = clamp01(.5f + .75f * fbm(x, y, 520, 3, .55f, S + 100)); V3 a = mix3({.262f, .283f, .300f}, {.330f, .308f, .272f}, warm * .75f);
    float v = 1 + .16f * g_rough * fbm(x, y, 210, 4, .55f, S + 110) + .07f * g_rough * fine; v *= 1 + .10f * skin - .05f * skin2;
    // mineral grains: irregular flecks of dark mica and pale feldspar in two sizes
    float g1 = fbm(x, y, 9.5f, 3, .75f, S + 120), g2 = fbm(x, y, 9.5f, 3, .75f, S + 125), g3 = fbm(x, y, 24, 4, .7f, S + 128), gd = .6f + .4f * sstep(-.3f, .3f, fbm(x, y, 170, 2, .5f, S + 129));
    v *= 1 - speck * gd * (.24f * sstep(.36f, .62f, g1) + .12f * sstep(.52f, .70f, g3)); v *= 1 + speck * gd * (.20f * sstep(.40f, .66f, g2) + .10f * sstep(.50f, .72f, -g3));
    // mineral veins: thin lighter bands, slightly proud because they wear slower
    if (vein > 0) {
        float a0 = (id * 2654435761u >> 24) / 255.f * PI, ca = std::cos(a0), sa = std::sin(a0), X = ca * x + sa * y, Y = -sa * x + ca * y;
        float q = Y / 330 + .34f * fbm(X * .5f, Y, 260, 4, .5f, S + 130), fr = std::fabs(q - std::floor(q + .5f)) * 330; float m = vein * sstep(-.25f, .25f, fbm(x, y, 420, 2, .5f, S + 140));
        float wd = 2.2f + 2.6f * clamp01(.5f + fbm(x, y, 120, 2, .5f, S + 141)); float core = sstep(wd, wd * .3f, fr) * m, halo = sstep(wd * 7, 0, fr) * m;
        a = mix3(a, {.52f, .51f, .48f}, core * .62f); v *= 1 + .10f * halo; h += .7f * core;
    }
    t_texel = gt; return {h * s, a * std::max(.2f, v)};
}

// a broken line: distance to a polyline in noise-warped space, with t running 0..1 along it
struct Crack { std::vector<V3> p; float width; };
static float crack(const Crack& c, float x, float y, float s, float& side, uint32_t seed) {
    float wx = x + s * (15 * fbm(x, y, 90 * s, 4, .55f, seed)), wy = y + s * (15 * fbm(x, y, 90 * s, 4, .55f, seed + 9)); float best = 1e9; side = 0; float len = 0, tot = 0, at = 0;
    for (size_t i = 0; i + 1 < c.p.size(); i++) tot += std::hypot(c.p[i + 1].x - c.p[i].x, c.p[i + 1].y - c.p[i].y);
    for (size_t i = 0; i + 1 < c.p.size(); i++) {
        float ax = c.p[i].x, ay = c.p[i].y, bx = c.p[i + 1].x - ax, by = c.p[i + 1].y - ay, l = std::hypot(bx, by), t = clamp01(((wx - ax) * bx + (wy - ay) * by) / (l * l)); float dx = wx - ax - bx * t, dy = wy - ay - by * t, d = std::hypot(dx, dy);
        if (d < best) { best = d; side = (bx * dy - by * dx) > 0 ? 1.f : -1.f; at = (len + l * t) / tot; } len += l;
    }
    float w = c.width * (1 - .85f * at * at); return best / std::max(.15f, w);
}

// ------------------------------------------------------------------ weathering that needs the finished shape
struct Weather { float s = 1; float moss = 0; float mossT = 0; float edgeLight = 1; float dirt = 1; std::function<float(float, float)> mossBias, lichen; uint32_t seed = 0; };
static void weather(Relief& R, const Weather& W, float ox, float oy) {
    float s = W.s, tx = R.texel; std::vector<float> b1 = R.H, b2 = R.H; blur(b1, R.w, R.h, 5 * s / tx); blur(b2, R.w, R.h, 24 * s / tx); std::vector<float> H0 = R.H;
    rows(R.h, [&](int j) { for (int i = 0; i < R.w; i++) {
        size_t k = (size_t)j * R.w + i; float x = (ox + i * tx) / s, y = (oy + j * tx) / s;
        float c1 = (H0[k] - b1[k]) / s, c2 = (H0[k] - b2[k]) / s; V3 a = R.A[k];
        float e = 1 + W.edgeLight * (.055f * std::min(4.f, std::max(0.f, c1)) + .012f * std::min(8.f, std::max(0.f, c2))); float dirt = clamp01(W.dirt * (.075f * std::max(0.f, -c1) + .028f * std::max(0.f, -c2)));
        a = a * e; a = mix3(a, a * V3{.40f, .36f, .31f}, dirt * .9f);
        // lichen: clusters of small colonies that merge, granular, a little proud of the stone
        if (W.lichen) for (int L = 0; L < 3; L++) {
            float cl = fbm(x, y, 250, 3, .55f, W.seed + 300 + L * 7) + W.lichen(x * s, y * s) - (L ? .62f : .56f); if (cl <= -.12f) continue;
            float cell = L == 1 ? 34.f : 23.f, wx = x + 9 * fbm(x, y, 21, 3, .65f, W.seed + 305 + L), wy = y + 9 * fbm(x, y, 21, 3, .65f, W.seed + 312 + L); Wor w1 = worley(wx / cell, wy / cell, W.seed + 320 + L); float q = (w1.id & 1023) / 1023.f, grain = fbm(x, y, 5.5f, 3, .75f, W.seed + 330 + L);
            float r = .62f * sstep(-.12f, .28f, cl + .22f * (q - .5f)) * (.45f + .75f * q); if (r < .06f) continue; float t = w1.f1 / r, m = sstep(1.08f, .86f, t + .16f * grain); m *= .55f + .45f * sstep(-.5f, .3f, grain + .8f * sstep(.35f, .8f, t)); m *= sstep(-3.f, -1.f, c1) * sstep(-14.f, -5.f, c2);
            if (m > .01f) { V3 lc = L == 0 ? V3{.43f, .300f, .125f} : L == 1 ? V3{.43f, .435f, .36f} : V3{.36f, .33f, .20f}; lc = lc * (1 + .40f * grain + .20f * sstep(.5f, 1.f, t) + .25f * (q - .5f)); a = mix3(a, lc, m * (L == 1 ? .60f : .74f)); R.H[k] += s * m * (.6f + .9f * grain); }
        }
        // moss
        float mo = 0;
        if (W.moss > 0) {
            float n = 1.0f * fbm(x, y, 330, 2, .5f, W.seed + 400) + .45f * fbm(x, y, 44, 3, .6f, W.seed + 410); float f = clamp01(-c2 / 9) * 1.15f + clamp01(-c1 / 5) * .35f + n + (W.mossBias ? W.mossBias(x * s, y * s) : 0) - W.mossT; f += .10f * fbm(x, y, 9, 3, .7f, W.seed + 412); mo = W.moss * sstep(0, .42f, f);
            if (mo > .001f) {
                float wx = x + 3 * fbm(x, y, 12, 2, .6f, W.seed + 415), wy = y + 3 * fbm(x, y, 12, 2, .6f, W.seed + 416);
                Wor c = worley(wx / 17, wy / 17, W.seed + 420), d = worley(wx / 6.1f, wy / 6.1f, W.seed + 430); float cu = clamp01(1.05f - c.f1), cd = clamp01(1 - d.f1 * 1.1f), fz = fbm(x, y, 5, 3, .75f, W.seed + 435); float body = std::sqrt(mo);
                R.H[k] = mixf(R.H[k], std::max(R.H[k], b1[k] - 3 * s), mo * .55f) + s * body * (1.0f + 7.5f * cu * cu + 2.6f * cd + 1.3f * fz);
                float g = clamp01(.10f + .55f * cu * cd + .16f * fz + .45f * fbm(x, y, 70, 3, .5f, W.seed + 440)); V3 mc = mix3({.030f, .046f, .013f}, {.170f, .205f, .050f}, g); mc = mix3(mc, {.17f, .13f, .06f}, .45f * sstep(.25f, .6f, fbm(x, y, 95, 2, .6f, W.seed + 445))); a = mix3(a, mc, sstep(.05f, .55f, mo + .25f * fz * mo));
            }
        }
        R.A[k] = a; R.M[k] = (uint8_t)(255 * clamp01(mo));
    } });
}

// ------------------------------------------------------------------ light and paths
struct Scene {
    std::vector<Relief> R; V3 L, sun; float sunR = .010f; std::function<V3(V3)> sky; std::function<float(V3)> mask; V3 amb; int bounces = 2; float specular = 1;
    std::function<void(float, float, V3&, V3&)> cam;  // picture px -> ray
    float minMiss = 0;
};
struct Hit { int r; V3 p, n; float u, v; };
static bool hit(const Scene& S, V3 o, V3 d, Hit& h, float tmax = 1e7f) { float t = tmax; h.r = -1; for (int i = 0; i < (int)S.R.size(); i++) if (S.R[i].trace(o, d, t, h.u, h.v)) h.r = i; if (h.r < 0) return false; h.p = o + d * t; h.n = S.R[h.r].normal(h.u, h.v); if (dot(h.n, d) > 0) h.n = norm(h.n - d * (dot(h.n, d) * 1.02f)); return true; }
static void basis(V3 n, V3& a, V3& b) { a = std::fabs(n.x) > .5f ? norm(cross(n, {0, 1, 0})) : norm(cross(n, {1, 0, 0})); b = cross(n, a); }
struct Rng { uint32_t s; float o[24]; int i, d; Rng(uint32_t seed) : s(seed), i(0), d(0) { for (float& f : o) f = next(); } float next() { s = s * 747796405u + 2891336453u; uint32_t w = ((s >> ((s >> 28) + 4)) ^ s) * 277803737u; w = (w >> 22) ^ w; return (w >> 8) * (1.f / 16777216.f); }
    // low discrepancy pairs for the first dimensions
    void pair(float& a, float& b) { if (d + 1 < 24) { a = o[d] + i * .75487766f; b = o[d + 1] + i * .56984029f; a -= std::floor(a); b -= std::floor(b); d += 2; } else { a = next(); b = next(); } } };
static float sunVis(const Scene& S, const Hit& h, Rng& r, V3& l) {
    float a, b; r.pair(a, b); V3 t, u; basis(S.L, t, u); float R = S.sunR * std::sqrt(a), f = 2 * PI * b; l = norm(S.L + t * (R * std::cos(f)) + u * (R * std::sin(f)));
    if (dot(h.n, l) <= 0 && S.R[h.r].moss(h.u, h.v) < .1f) return 0; float m = S.mask ? S.mask(h.p) : 1; if (m <= .001f) return 0;
    V3 o = h.p + h.n * .08f + S.R[h.r].N * .04f; float tm = 1e7f, x, y; for (auto& q : S.R) if (q.trace(o, l, tm, x, y)) return 0; return m;
}
static float lambert(float nl, float moss) { return std::max(0.f, (nl + .45f * moss) / (1 + .45f * moss)); }
static V3 incoming(const Scene& S, const Hit& h, Rng& r, int depth) {
    float a, b; r.pair(a, b); V3 t, u; basis(h.n, t, u); float q = std::sqrt(a), f = 2 * PI * b; V3 d = norm(t * (q * std::cos(f)) + u * (q * std::sin(f)) + h.n * std::sqrt(std::max(0.f, 1 - a)));
    const Relief& R = S.R[h.r]; if (dot(d, R.N) < 0 && dot(h.n, R.N) > .999f) return {}; Hit k; if (!hit(S, h.p + h.n * .08f + R.N * .04f, d, k)) return S.sky(d);
    V3 l; float v = sunVis(S, k, r, l); V3 e = S.sun * (v * lambert(dot(k.n, l), S.R[k.r].moss(k.u, k.v))); e = e + (depth > 1 ? incoming(S, k, r, depth - 1) : S.amb); return S.R[k.r].albedo(k.u, k.v) * e;
}
static float ggx(V3 n, V3 l, V3 v, float a) { V3 h = norm(l + v); float nh = std::max(0.f, dot(n, h)), nl = std::max(0.f, dot(n, l)), nv = std::max(.02f, dot(n, v)), a2 = a * a, d = nh * nh * (a2 - 1) + 1; float D = a2 / (PI * d * d), k = a * .5f, G = 1 / ((nl * (1 - k) + k) * (nv * (1 - k) + k)), F = .04f + .96f * std::pow(1 - std::max(0.f, dot(h, v)), 5.f); return D * G * F * .25f * nl; }

static float g_crop[4] = {0, 0, 0, 0};  // px of the full picture, only for looking at details while working
static void render(const Scene& S, int W, int H, float px, int spp, int filt, const std::string& out) {
    if (g_crop[2] > 0) { W = (int)(g_crop[2] / px); H = (int)(g_crop[3] / px); }
    Img dir(W, H), ind(W, H), alb(W, H), aux(W, H), nrm(W, H); std::atomic<int> done{0};
    rows(H, [&](int y) { for (int x = 0; x < W; x++) {
        Rng r(hsh(x, y, 4242)); V3 D{}, I{}, A{}, N{}, X{}; int n = 0; int g = std::max(1, (int)std::lround(std::sqrt((float)spp)));
        for (int s = 0; s < g * g; s++) { r.i = s; r.d = 0; float jx = (s % g + r.next()) / g, jy = (s / g + r.next()) / g; V3 o, d; S.cam(g_crop[0] + (x + jx) * px, g_crop[1] + (y + jy) * px, o, d); Hit h; if (!hit(S, o, d, h)) { continue; } if (h.p.z < S.minMiss) continue; n++;
            const Relief& R = S.R[h.r]; V3 a = R.albedo(h.u, h.v), l; float mo = R.moss(h.u, h.v), gl = R.gloss(h.u, h.v), v = sunVis(S, h, r, l); V3 V = d * -1.f; float rough = mixf(.62f, .22f, gl);
            V3 c = a * (S.sun * (v * lambert(dot(h.n, l), mo))); float sp = v > 0 ? v * ggx(h.n, l, V, rough * rough) * PI * S.specular * (1 - .8f * mo) : 0; c = c + S.sun * sp;
            if (gl > .01f) { float p, q; r.pair(p, q); V3 t, u; V3 m = norm(d - h.n * (2 * dot(d, h.n))); basis(m, t, u); float al = rough * rough * 1.1f, rr = al * std::sqrt(p / (1.02f - p)); V3 e = norm(m + t * (rr * std::cos(2 * PI * q)) + u * (rr * std::sin(2 * PI * q))); Hit k; if (dot(e, h.n) > 0) { V3 L = hit(S, h.p + h.n * .1f, e, k) ? S.amb * .3f : S.sky(e); float F = .04f + .96f * std::pow(1 - std::max(0.f, dot(h.n, e)), 5.f) * .6f; c = c + L * (F * gl * S.specular); } }
            D = D + c; I = I + incoming(S, h, r, S.bounces); A = A + a; N = N + h.n; X = X + V3{dot(h.p - R.O, R.N), mo, 0}; }
        float k = n ? 1.f / n : 0; dir.at(x, y) = D * k; ind.at(x, y) = I * k; alb.at(x, y) = A * k; nrm.at(x, y) = n ? norm(N) : V3{0, 0, 1}; X = X * k; X.z = n / (float)(g * g); aux.at(x, y) = X; }
        int q = ++done; if (q % (H / 10 + 1) == 0) { fprintf(stderr, " %d%%", 100 * q / H); } });
    if (filt) atrous(ind, nrm, aux, filt, 24, 2.5f * px);
    save(dir, out + ".dir"); save(ind, out + ".ind"); save(alb, out + ".alb"); save(aux, out + ".aux"); save(nrm, out + ".nrm"); fprintf(stderr, " ok\n");
}

#include "scenes.h"

int main(int c, char** v) {
    if (c < 7) { fprintf(stderr, "stone home|details|tile width texel spp filter out [threads]\n"); return 1; }
    std::string k = v[1]; int W = atoi(v[2]); float tx = (float)atof(v[3]); int spp = atoi(v[4]), f = atoi(v[5]); if (c > 7) g_threads = atoi(v[7]);
    if (const char* e = getenv("CROP")) sscanf(e, "%f,%f,%f,%f", g_crop, g_crop + 1, g_crop + 2, g_crop + 3);
    if (k == "home") home(W, tx, spp, f, v[6]); else if (k == "details") details(W, tx, spp, f, v[6]); else tile(W, tx, spp, f, v[6]); return 0;
}
