// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

// Home wall, details scene and tile
static const float g_tileTone = .50f, g_tileChip = .82f;  // brightness of the tile's granite and of fresh chips in it

static void crop(float& x0, float& y0, float& x1, float& y1) { if (g_crop[2] > 0) { x0 = std::max(x0, g_crop[0] - 260); y0 = std::max(y0, g_crop[1] - 300); x1 = std::min(x1, g_crop[0] + g_crop[2] + 200); y1 = std::min(y1, std::max(y0 + 200, g_crop[1] + g_crop[3] + 120)); } }

static void home(int W, float tx, int spp, int filt, const std::string& out) {
    g_texel = tx; float X0 = -80, Y0 = -80, X1 = 2640, Y1 = 1520; crop(X0, Y0, X1, Y1); Relief R; R.init((int)((X1 - X0) / tx), (int)((Y1 - Y0) / tx), tx, {X0, Y0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1});
    std::vector<Rect> B = {
        {-200, -160, 392, 214}, {392, -160, 1214, 214}, {1214, -160, 1738, 292}, {1738, -160, 2424, 292}, {2424, -160, 2900, 292},
        {-200, 214, 704, 618}, {704, 214, 1214, 618}, {1214, 292, 2006, 700}, {2006, 292, 2900, 700},
        {-200, 618, 318, 1046}, {318, 618, 1214, 1046}, {1214, 700, 1700, 1046}, {1700, 700, 2416, 1128}, {2416, 700, 2900, 1128},
        {-200, 1046, 842, 1640}, {842, 1046, 1700, 1640}, {1700, 1128, 2240, 1640}, {2240, 1128, 2900, 1640}}; g_rough = 1.4f;
    std::vector<Crack> C = {{{{2050, 292, 0}, {2110, 430, 0}, {2190, 520, 0}, {2230, 640, 0}, {2330, 716, 0}}, 3.2f}, {{{-60, 1330, 0}, {90, 1270, 0}, {210, 1290, 0}, {330, 1220, 0}}, 2.6f}, {{{560, -80, 0}, {600, 20, 0}, {690, 90, 0}, {700, 150, 0}}, 2.2f}};
    rows(R.h, [&](int j) { for (int i = 0; i < R.w; i++) {
        float x = X0 + i * tx, y = Y0 + j * tx; BlockHit b = blocks(B, x, y, 1, 10, 26, 11); float h = -46 + 5 * fbm(x, y, 38, 3, .5f, 21), t1 = 1; V3 a = {.15f, .14f, .125f}; int id = b.id;
        if (id >= 0) {
            Mat m = rock(x, y, 1, id + 3, .8f, rnd(id, 31, 5) > .45f ? .9f : .25f); float e = edge(b.d, x, y, 1, 18 + 14 * rnd(id, 30, 5), 1.35f, 100 + id * 13);
            float f = 22 * (rnd(id, 20, 5) - .5f) + b.lx * .036f * (rnd(id, 21, 5) - .5f) + b.ly * .060f * (rnd(id, 22, 5) - .5f); float q = m.h + e + f; t1 = .86f + .30f * rnd(id, 23, 5); V3 tint = mix3({.95f, 1.f, 1.05f}, {1.06f, 1.f, .93f}, rnd(id, 24, 5));
            float br = sstep(-2, -10, e); q += .8f * br * fbm(x, y, 12, 3, .6f, 41); m.a = m.a * (1 + .16f * br);
            for (auto& c : C) { float sd, d = crack(c, x, y, 1, sd, 61); if (d < 6) { q -= 7 * sstep(1.3f, .2f, d) + 1.4f * sstep(5, .8f, d); m.a = m.a * (1 - .35f * sstep(1.6f, .4f, d)); } }
            if (q > h) { h = q; a = m.a * tint * t1; } }
        size_t k = (size_t)j * R.w + i; R.H[k] = h; R.A[k] = a; } });
    Weather w; w.moss = 1; w.mossT = .92f; w.seed = 7; w.mossBias = [](float x, float y) { float e = std::max(sstep(620, 60, x) * sstep(500, 1300, y), sstep(2050, 2520, x) * sstep(700, 200, y)); return -.35f + .85f * e; };
    w.lichen = [](float x, float y) { float cx = std::fabs(x - 1280) / 1280, cy = std::fabs(y - 720) / 720; return -.10f + .25f * sstep(.55f, 1.f, std::max(cx, cy * .92f)); };
    weather(R, w, X0, Y0); R.finish();
    Scene S; S.R.push_back(std::move(R)); S.L = norm({-.70f, -.56f, .46f}); S.sun = V3{1.f, .90f, .76f} * 3.6f; S.sunR = .022f; S.amb = V3{.42f, .47f, .55f};
    S.sky = [](V3 d) { float up = -d.y; V3 c = mix3({.50f, .47f, .42f}, {.60f, .74f, .98f}, sstep(-.5f, .5f, up)); return c * (.9f + .35f * std::max(0.f, dot(d, norm({-.6f, -.6f, .5f})))); };
    V3 pa = norm(cross(S.L, {0, 0, 1})), pb = norm(cross(S.L, pa));
    S.mask = [=](V3 p) { float a = dot(p - V3{1280, 720, 0}, pa), b = dot(p - V3{1280, 720, 0}, pb); float n = fbm(a, b * .6f, 900, 2, .5f, 900); float m = sstep(640, 90, std::fabs(a + 150 * n - 10)); return .05f + .95f * m; };
    S.cam = [](float x, float y, V3& o, V3& d) { V3 e{1280, 720, 6400}; o = e; d = norm(V3{x, y, 0} - e); }; S.minMiss = -1e9;
    render(S, W, W * 9 / 16, 2560.f / W, spp, filt, out);
}

// ------------------------------------------------------------------ the chamber
static float torus(float r, float c, float w) { float t = (r - c) / w; return t * t >= 1 ? 0 : w * std::sqrt(1 - t * t); }
static float dome(float d, float r) { return d >= r ? 0 : std::sqrt(r * r - d * d); }

// Carved disc, r in units of a radius of 600: rings of lozenges, a two-strand braid, petals and cups. Height in px.
static float ornament(float r, float th) {
    const float FL = -34; float h = FL; auto wrap = [](float a) { return a - std::floor(a + .5f); };
    if (r > 510) {  // ring of wedge stones
        float n = 26, u = std::fabs(wrap(th * n / (2 * PI) + .25f)) * 2 * PI * r / n; float dj = PI * r / n - u; float e = std::min(std::min(r - 511, 600 - r), dj - 2.2f); h = e < 0 ? FL : std::min(8.f, -14 + e * 2.0f) + 0; h = smin(8, -16 + std::max(0.f, e) * 1.7f, 9); if (e < 0) h = FL + 4;
        float in = std::min(std::min(r - 534, 577 - r), dj - 26); if (in > 0) h -= std::min(8.f, in * 1.2f);
    } else if (r > 496) h = FL;
    else if (r > 402) {  // lozenges cut as low pyramids between two fillets
        h = FL + 6; h = std::max(h, FL + 6 + 1.5f * torus(r, 489, 7)); h = std::max(h, FL + 6 + 1.5f * torus(r, 409, 7));
        float n = 32, rc = 449, u = wrap(th * n / (2 * PI)) * 2, v = (r - rc) / 32; float d = 1 - std::fabs(u) - std::fabs(v); if (d > 0) h = std::max(h, FL + 6 + std::min(34 * d + 2, 27.f));
        float u2 = wrap(th * n / (2 * PI) + .5f) * 2, q = 1 - std::fabs(u2) / .42f - std::max(0.f, (32 - std::fabs(r - rc)) / 17.f); if (q > 0) h = std::max(h, FL + 6 + 16 * q);
    } else if (r > 396) h = FL - 6;
    else if (r > 268) {  // braid
        const float n = 12, rc = 332, A = 31; h = FL - 2; float s = std::sin(n * th), c = std::cos(n * th), k = 1 / std::sqrt(1 + (A * n * c / rc) * (A * n * c / rc));
        auto strand = [&](float sg) { float d = std::fabs(r - rc - sg * A * s) * k; if (d > 15.5f) return -99.f; float p = 21 * std::sqrt(std::max(0.f, 1 - std::pow(d / 15.5f, 3.f))); p -= 5.5f * sstep(4.6f, 1.6f, d); return FL + 4 + p + sg * 8.5f * c; };
        h = std::max(h, std::max(strand(1), strand(-1))); float t = wrap(th * n / PI - .5f) * PI / n; float dx = r * std::cos(t) - rc, dy = r * std::sin(t); h = std::max(h, FL + 1.25f * dome(std::hypot(dx, dy), 12));
        for (int e = -1; e <= 1; e += 2) { float t2 = wrap(th * n / PI) * PI / n, r2 = rc + e * 45; float x = r * std::cos(t2) - r2, y = r * std::sin(t2); h = std::max(h, FL + 1.1f * dome(std::hypot(x, y), 8)); }
        h = std::max(h, FL + 1.4f * torus(r, 390, 6)); h = std::max(h, FL + 1.4f * torus(r, 274, 6));
    } else if (r > 262) h = FL - 6;
    else if (r > 158) {  // two layers of petals
        h = FL - 2; for (int L = 0; L < 2; L++) { float n = 18, u = wrap(th * n / (2 * PI) + (L ? 0 : .5f)) * 2 * PI * r / n, tip = L ? 250 : 258, v = clamp01((tip - r) / 74); float wd = PI * r / n * .95f * std::sqrt(clamp01(1 - (1 - v) * (1 - v))) * (v > 0); if (std::fabs(u) < wd) { float t = u / wd; float p = (L ? 27.f : 15.f) * std::pow(std::max(0.f, 1 - t * t), .55f) * (.55f + .45f * v); p -= (L ? 7.f : 4.f) * sstep(3.4f, .8f, std::fabs(u)) * v; h = std::max(h, FL - 2 + p); } }
    } else if (r > 136) h = std::max(FL - 4, FL + 1.9f * torus(r, 147, 11));
    else {  // shallow bowl with nine cups around a boss
        h = FL + 6 + 12 * (r / 136) * (r / 136); float t = wrap(th * 9 / (2 * PI)) * 2 * PI / 9, x = r * std::cos(t) - 92, y = r * std::sin(t), d = std::hypot(x, y); h += 5 * sstep(30, 25, d) ; h -= 1.05f * dome(d, 21);
        h = std::max(h, FL + 2 + .62f * dome(r, 52)); if (r < 30) h -= 5 * sstep(12, 8, std::fabs(r - 18) * 2.4f);
    }
    return h;
}
static std::vector<Rect> courses(float x0, float x1, float y0, float y1, float hmin, float hmax, float wmin, float wmax, uint32_t seed) {
    std::vector<Rect> B; int j = 0; for (float y = y0; y < y1; j++) { float h = mixf(hmin, hmax, rnd(j, 0, seed)); if (y1 - y - h < hmin) h = y1 - y; float x = x0 - wmax * rnd(j, 1, seed); for (int i = 0; x < x1; i++) { float w = mixf(wmin, wmax, rnd(i, j + 7, seed + 1)); B.push_back({x, y, x + w, y + h}); x += w; } y += h; } return B;
}
struct Boulder { float x, z, r, sx, rot; uint32_t s; };
static float boulder(const Boulder& b, float x, float z) {  // top of a convex polyhedron
    float dx = x - b.x, dz = z - b.z; if (dx * dx + dz * dz > b.r * b.r * 2.6f) return -1e9f; float c = std::cos(b.rot), s = std::sin(b.rot), X = (c * dx + s * dz) / b.sx, Z = -s * dx + c * dz; float h = b.r * (.55f + .3f * rnd(9, 9, b.s));
    for (int i = 0; i < 13; i++) { float a = (i + rnd(i, 1, b.s) * .8f) * 2 * PI / 13 * 2.0f, ny = i < 7 ? .25f + .45f * rnd(i, 2, b.s) : .75f + .5f * rnd(i, 3, b.s), off = b.r * (i < 7 ? .85f : .98f) * (.82f + .3f * rnd(i, 4, b.s)); h = smin(h, (off - (X * std::cos(a) + Z * std::sin(a))) / ny, b.r * .07f); } return h;
}

static void details(int W, float tx, int spp, int filt, const std::string& out) {
    g_texel = tx; const float CX = 496, CY = 605, RD = 600, YF = 1300, NX0 = 1500, NX1 = 2300, NY0 = 214, PY = 1214; float X0 = -330, Y0 = -330, X1 = 2890, Y1 = 1304; crop(X0, Y0, X1, Y1);
    Scene S; S.R.resize(5); Relief& R = S.R[0]; R.init((int)((X1 - X0) / tx), (int)((Y1 - Y0) / tx), tx, {X0, Y0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1});
    auto B = courses(-400, 2950, -372, PY, 150, 205, 190, 430, 77); auto P = courses(-400, 2950, PY, YF + 20, 200, 200, 330, 620, 78); auto E = courses(1280, 2950, -400, NY0, 200, 260, 300, 560, 79);
    std::vector<Crack> C = {{{{250, 1210, 0}, {330, 1040, 0}, {300, 900, 0}, {410, 760, 0}, {430, 640, 0}}, 5.0f}, {{{1110, 330, 0}, {960, 360, 0}, {880, 300, 0}, {770, 330, 0}}, 4.2f}, {{{330, 1040, 0}, {200, 980, 0}, {120, 1000, 0}}, 3.0f}};
    const float s = .74f; g_rough = 1.9f;
    rows(R.h, [&](int j) { for (int i = 0; i < R.w; i++) {
        float x = X0 + i * tx, y = Y0 + j * tx, h = -60 + 6 * fbm(x, y, 38, 3, .5f, 21); V3 a = {.13f, .12f, .105f}; float cut = 0;
        float wx = x + 3.0f * fbm(x, y, 120, 3, .5f, 31), wy = y + 3.0f * fbm(x, y, 120, 3, .5f, 32), dx = wx - CX, dy = wy - CY, r = std::hypot(dx, dy), th = std::atan2(dy, dx);
        if (r < RD + 2) {
            int id = 200; float o = ornament(r * 600 / RD, th); if (r > 508) id = 210 + (int)std::floor(th * 26 / (2 * PI) + .25f + .5f + 26) % 26; Mat m = rock(x, y, s, r > 508 ? id : 200, .7f, r > 508 ? .3f : .8f);
            float wear = clamp01(.5f + 1.1f * fbm(x, y, 300, 3, .55f, 35)); m.h *= .62f; float loz = r > 400 && r < 497 ? .35f : 1.f; o -= loz * wear * 7 * std::max(0.f, scoop(x / 30, y / 27, 34) - .24f) + loz * 4 * std::max(0.f, .5f * fbm(x, y, 40, 3, .55f, 33)); float bite = fbm(x, y, 150, 2, .5f, 36) - .37f; float q = o + m.h; if (bite > 0) q = std::min(q, smin(o, -20 - 40 * bite + 13 * scoop(x / 26, y / 24, 37) + m.h, 2));
            q += -1.6f * wear * std::fabs(fbm(x, y, 18, 3, .6f, 38));
            // a corner has broken out at the bottom
            float bx = x - 700, by = y - 1165; float br = std::hypot(bx * .8f, by) - 118 + 34 * fbm(x, y, 110, 3, .55f, 39); float cl = br * .9f - 44 + 30 * scoop(x / 58, y / 50, 40) + 7 * scoop(x / 17, y / 15, 42); if (cl < 12) { float q0 = q; q = smin(q, std::max(cl, -52 + 16 * scoop(x / 44, y / 44, 43)) + 1.5f * m.h, 2); cut = sstep(1, 7, q0 - q); }
            m.a = m.a * V3{1.05f, 1.0f, .93f} * (1.04f + .22f * cut); if (r > 508) m.a = m.a * (.88f + .24f * rnd(id, 1, 9)); h = q + 14; a = m.a;
        } else {
            const float PW = PY + 4.f * fbm(x, 7, 150, 4, .55f, 57); bool ent = x > 1290 && y < NY0, pl = y > PW; const auto& L = ent ? E : pl ? P : B; BlockHit b = blocks(L, x, y, s, 6, 12, ent ? 13 : pl ? 14 : 12); int id = b.id + (ent ? 300 : pl ? 400 : 0); float d = b.d, off = 0;
            bool niche = !ent && !pl && x > NX0 && x < NX1; if (niche) { off = -190; d = std::min(d, std::min(x - NX0, NX1 - x) - 1); } else if (!ent && !pl) d = std::min(d, x < NX0 ? NX0 - x : x - NX1);
            d = std::min(d, r - RD - 13); if (pl) { off = 62; d = std::min(d, (y - PW) * .8f + 2); } if (ent) { off = 74; d = std::min(d, std::min(x - 1290, NY0 - y)); } else if (y < NY0 && x > 1240) d = std::min(d, 1290 - x + 200.f);
            Mat m = rock(x, y, s, id + 3, .75f, rnd(id, 31, 5) > .6f ? .8f : .1f); float e = edge(d, x, y, s, 20 + 14 * rnd(id, 30, 5), 1.5f, 100 + id * 13);
            float f = 15 * (rnd(id, 20, 5) - .5f) + b.lx * .05f * (rnd(id, 21, 5) - .5f) + b.ly * .07f * (rnd(id, 22, 5) - .5f); float q = m.h + e;
            if (ent) { f *= .15f; // cornice and carved frieze
                float yy = wy; if (yy < 26) q += 46 * sstep(27, 23, yy); q += 1.3f * torus(yy, 40, 10); if (yy > 58 && yy < 158) { float n = (wx - 1290) / 92, u = (n - std::floor(n) - .5f) * 92, v = yy - 108; float fr = -20; float g = 1 - std::fabs(u) / 40 - std::fabs(v) / 44; if (g > 0) fr = std::max(fr, -20 + std::min(40 * g, 22.f)); float g2 = std::fabs(1 - std::fabs(u) / 40 - std::fabs(v) / 44 + .21f) * 29; fr = std::max(fr, -20 + 13 * sstep(6, 3, g2) ); float uu = 46 - std::fabs(u); fr = std::max(fr, -20 + 1.3f * dome(std::hypot(uu, v), 13)); q += fr * sstep(58, 61, yy) * sstep(158, 155, yy); } q += 1.2f * torus(yy, 172, 9); }
            q += f + off; float br = sstep(-2 * s, -10 * s, e); m.a = m.a * (1 + .16f * br) * (.82f + .36f * rnd(id, 23, 5)) * mix3({.95f, 1.f, 1.05f}, {1.07f, 1.f, .91f}, rnd(id, 24, 5));
            float base = off + h; if (q > base) { h = q; a = m.a; } else h = base;
        }
        for (float xc : {1392.f, 2408.f}) if (y > NY0 && y < PY && std::fabs(x - xc) < 130) {  // engaged columns
            float dx1 = std::fabs(wx - xc), yy = wy; float rad = 82 + 26 * sstep(PY - 60, PY - 34, yy) + 24 * sstep(NY0 + 74, NY0 + 30, yy) + 9 * (std::fabs(yy - (NY0 + 92)) < 10); if (yy > PY - 34) rad = 112; if (yy < NY0 + 30) rad = 110;
            if (dx1 < rad) { float k = std::floor((yy - NY0) / 236 + .1f), jy = std::fabs((yy - NY0) / 236 + .1f - k - .5f) * 236; float dj = 118 - jy; int id = 500 + (int)k + (xc > 2000) * 20; Mat m = rock(x, y, s, id, .75f, .2f); float q = std::sqrt(rad * rad - dx1 * dx1) * 1.05f + m.h; if (yy > PY - 34 || yy < NY0 + 30) q = std::min(110.f, (rad - dx1) * 2.2f) + 14 + m.h; else { float ph = std::asin(std::min(1.f, (wx - xc) / rad < -1 ? -1.f : (wx - xc) / rad)) / (PI / 14); float fl = std::cos(ph * 2 * PI) ; if (yy < PY - 62 && yy > NY0 + 106) q -= 3.2f * (1 - fl) * .8f; }
                q += edge(dj, x, y, s, 15, .9f, 900 + id * 7) * .8f; q = q + 0; if (q > h) { h = q; a = m.a * V3{1.03f, 1.f, .95f} * (.9f + .2f * rnd(id, 3, 3)); } } }
        for (auto& c : C) { float sd, d = crack(c, x, y, 1, sd, 61); if (d < 6) { h -= 13 * sstep(1.3f, .2f, d) + 2.0f * sstep(5, .8f, d); a = a * (1 - .35f * sstep(1.6f, .4f, d)); } }
        // rain has run down the wall
        float st = fbm(x, y * .09f, 46, 3, .6f, 51) + .5f * fbm(x, y * .2f, 210, 2, .5f, 52); a = a * (1 - .46f * sstep(.0f, .75f, st)); float gr = fbm(x, y, 340, 4, .6f, 53); a = mix3(a, a * V3{.52f, .53f, .55f}, .75f * sstep(.12f, .62f, gr));
        size_t k = (size_t)j * R.w + i; R.H[k] = h; R.A[k] = a; } });
    Weather w; w.s = s; w.moss = 1; w.mossT = .92f; w.seed = 17; w.mossBias = [=](float x, float y) { float low = sstep(760, 1250, y); float led = sstep(PY - 2, PY + 12, y) * sstep(PY + 46, PY + 10, y); return -.30f + .55f * low + .55f * led + .35f * sstep(500, -200, y) * sstep(1000, 200, x) + .35f * (x > 1290 && y < 30); };
    w.lichen = [](float, float y) { return .05f + .12f * sstep(1000, 200, y); }; weather(R, w, X0, Y0); R.finish();

    Relief& F = S.R[1]; float ft = tx * 1.25f; g_texel = ft; const float ZF = 1100; F.init((int)((X1 - X0) / ft), (int)((ZF + 80) / ft), ft, {X0, YF, -40}, {1, 0, 0}, {0, 0, 1}, {0, -1, 0});
    auto FB = courses(-400, 2950, -60, ZF + 100, 190, 280, 300, 560, 80); std::vector<Boulder> bo; for (int i = 0; i < 44; i++) { float t = rnd(i, 1, 90); float x = t < .55f ? 690 + 330 * (rnd(i, 2, 90) + rnd(i, 3, 90) - 1) : -100 + 2700 * rnd(i, 2, 90); float r = 9 + 46 * std::pow(rnd(i, 4, 90), 3.f); if (i == 0) { x = 640; r = 74; } if (i == 1) { x = 812; r = 52; } if (i == 2) { x = 2500; r = 66; } if (i == 3) { x = 60; r = 48; } bo.push_back({x, 95 + r + 190 * std::pow(rnd(i, 5, 90), 1.6f), r, .8f + .7f * rnd(i, 6, 90), 6.28f * rnd(i, 7, 90), 1000u + i}); }
    rows(F.h, [&](int j) { for (int i = 0; i < F.w; i++) {
        float x = X0 + i * ft, z = -40 + j * ft; BlockHit b = blocks(FB, x, z, s, 8, 12, 15); int id = 600 + b.id; Mat m = rock(x, z, s, id, .7f, .3f); float e = edge(b.d, x, z, s, 18, 1.f, 3000 + id * 7); float h = -26 + 5 * fbm(x, z, 30, 3, .5f, 22), q = m.h + e + 9 * (rnd(id, 20, 5) - .5f) + b.lx * .03f * (rnd(id, 21, 5) - .5f); V3 a = {.12f, .11f, .09f}; if (q > h) { h = q; a = m.a * V3{.98f, 1.f, .97f} * (.60f + .24f * rnd(id, 23, 5)); }
        for (auto& o : bo) { float t = boulder(o, x, z); if (t > h - 6) { Mat n = rock(x, z, s, o.s, .7f, .3f); t += n.h * 1.6f - 6 * scoop(x / 21, z / 19, o.s) - 3 * scoop(x / 8, z / 7, o.s + 1); if (t > h) { h = t; a = n.a * (.50f + .28f * rnd(1, 1, o.s)); } } }
        size_t k = (size_t)j * F.w + i; F.H[k] = h; F.A[k] = a; } });
    w.mossT = .75f; w.mossBias = [](float x, float z) { return -.25f + .45f * sstep(260, 60, z); }; w.lichen = nullptr; w.seed = 19; weather(F, w, X0, -40); F.finish(); g_texel = tx;
    // the ledge of the plinth, the soffit and the right jamb of the niche: deep faces that the wall relief would only stretch
    auto deep = [&](Relief& Q, float u0, float u1, float v0, float v1, V3 o, V3 u, V3 v, V3 n, uint32_t seed, float wmin, float wmax, float mossT) {
        Q.init((int)((u1 - u0) / tx), (int)((v1 - v0) / tx), tx, o + u * u0 + v * v0, u, v, n); auto QB = courses(u0 - 100, u1 + 100, v0 - 200, v1 + 200, 1000, 1000, wmin, wmax, seed);
        rows(Q.h, [&](int j) { for (int i = 0; i < Q.w; i++) { float x = u0 + i * tx, y = v0 + j * tx; BlockHit b = blocks(QB, x, y, s, 5, 10, seed); Mat m = rock(x + 777, y + 333, s, b.id + seed, .75f, 0); size_t k = (size_t)j * Q.w + i; float e = edge(b.d, x, y, s, 14, 1.2f, seed + b.id * 7); Q.H[k] = mixf(std::max(-9.f, m.h * .8f + e), -12.5f, sstep(v1 - 15, v1 - 1, y)); Q.A[k] = m.a * (.85f + .25f * rnd(b.id, 1, seed)); } });
        Weather w2; w2.s = s; w2.moss = mossT < 5; w2.mossT = mossT; w2.seed = seed; weather(Q, w2, u0, v0); Q.finish(); };
    g_rough = 1.5f; deep(S.R[2], X0, X1, -196, 50, {0, PY - 12, 0}, {1, 0, 0}, {0, 0, 1}, {0, -1, 0}, 1200, 330, 620, .02f);
    if (X1 > 1300) { deep(S.R[3], std::max(X0, 1292.f), X1, -196, 58, {0, NY0 + 12, 0}, {1, 0, 0}, {0, 0, 1}, {0, 1, 0}, 1300, 300, 560, 9);
        deep(S.R[4], NY0, PY, -196, -8, {NX1 - 12, 0, 0}, {0, 1, 0}, {0, 0, 1}, {-1, 0, 0}, 1400, 150, 205, 9); } else S.R.resize(3);

    S.L = norm({-.52f, -.70f, .52f}); S.sun = V3{1.f, .91f, .77f} * 9.f; S.sunR = .012f; S.amb = V3{.05f, .06f, .075f};
    S.sky = [](V3 d) { float up = -d.y; return mix3({.10f, .10f, .11f}, {.42f, .60f, .86f}, sstep(-.1f, .9f, up)) + V3{.10f, .13f, .17f} * std::max(0.f, d.z); };
    V3 L = S.L; float ln = std::hypot(L.x, L.y), ax = -L.y / ln, ay = L.x / ln;  // a across the shafts, b along them, both on the wall
    // the pattern of light is flat across the shafts, so it is painted once and looked up
    auto pattern = [=](float qx, float qy) { float a0 = (qx - 1280) * ax + (qy - 720) * ay, b = -(qx - 1280) * ay + (qy - 720) * ax; a0 += 24 * fbm(a0, b, 330, 4, .5f, 71); struct Bm { float a, w, e, k; }; float m = 0;
        static const Bm bm[] = {{-490, 200, 24, 1.f}, {-236, 20, 13, .8f}, {-985, 26, 16, .75f}, {330, 118, 24, 1.f}, {500, 24, 14, .7f}, {1075, 74, 24, .9f}};
        for (auto& q : bm) m = std::max(m, q.k * sstep(q.w + q.e, q.w - q.e, std::fabs(a0 - q.a))); return m; };
    const int MW = 3000, MH = 2200; const float MS = 2, MX = -1200, MY = -1000; static std::vector<float> mt; mt.resize((size_t)MW * MH); g_texel = 2; rows(MH, [&](int j) { for (int i = 0; i < MW; i++) mt[(size_t)j * MW + i] = pattern(MX + i * MS, MY + j * MS); }); g_texel = tx;
    S.mask = [=](V3 p) { float u = std::min(std::max((p.x - L.x / L.z * p.z - MX) / MS, 0.f), MW - 1.01f), v = std::min(std::max((p.y - L.y / L.z * p.z - MY) / MS, 0.f), MH - 1.01f); int i = (int)u, j = (int)v; const float* t = &mt[(size_t)j * MW + i]; return mixf(mixf(t[0], t[1], u - i), mixf(t[MW], t[MW + 1], u - i), v - j); };
    S.cam = [](float x, float y, V3& o, V3& d) { V3 e{1280, 640, 2600}; o = e; d = norm(V3{x, y, 0} - e); }; S.minMiss = -1e9;
    render(S, W, W * 9 / 16, 2560.f / W, spp, filt, out);
    // light in the dusty air
    int HH = W * 9 / 16; float px = 2560.f / W; if (g_crop[2] > 0) { W = (int)(g_crop[2] / px); HH = (int)(g_crop[3] / px); } Img vol(W, HH); rows(HH, [&](int y) { for (int x = 0; x < W; x++) { V3 o, d; S.cam(g_crop[0] + (x + .5f) * px, g_crop[1] + (y + .5f) * px, o, d); Hit h; float t1 = hit(S, o, d, h) ? dot(h.p - o, d) : 2700; float t0 = 1500; const int N = 24; Rng r(hsh(x, y, 99)); float sum = 0; for (int i = 0; i < N; i++) { float t = t0 + (t1 - t0) * (i + r.next()) / N; V3 p = o + d * t; float m = S.mask(p); if (m > .003f) sum += m * (.75f + .5f * fbm(p.x + p.z * .3f, p.y - p.z * .4f, 420, 2, .5f, 81)); } vol.at(x, y) = V3{1, 1, 1} * (sum * (t1 - t0) / N / 1000); } });
    save(vol, out + ".vol");
}

// ------------------------------------------------------------------ tile frame, 576 px
static float rbox(float x, float y, float h, float r) { float a = std::fabs(x) - h + r, b = std::fabs(y) - h + r; return std::min(std::max(a, b), 0.f) + std::hypot(std::max(a, 0.f), std::max(b, 0.f)) - r; }
static void tile(int W, float tx, int spp, int filt, const std::string& out) {
    g_texel = tx; Relief R; R.init((int)(616 / tx), (int)(616 / tx), tx, {-20, -20, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1});
    rows(R.h, [&](int j) { for (int i = 0; i < R.w; i++) {
        float x = -20 + i * tx - 288, y = -20 + j * tx - 288, h = -60; V3 a = {.08f, .08f, .08f}; float gl = 0;
        float d = -rbox(x, y, 264, 90), q = rbox(x, y, 187, 30);  // d: inside from the rim, q: outside of the window
        float wob = 1.5f * fbm(x, y, 90, 2, .5f, 5) + .8f * fbm(x, y, 17, 3, .55f, 6); float dw = d + .7f * wob * sstep(0, 8, d);
        if (d > -14) {
            Mat m = rock(x + 900, y + 400, 1.15f, 7, 1.0f, 0); float face = 34, big = fbm(x, y, 150, 2, .6f, 77);
            float o = 1 + dw * 1.30f, in = 9 + std::max(0.f, q + .6f * wob) * 1.5f; float top = face + 1.5f * sstep(24, 44, d) * sstep(0, 20, q);
            float prof = smin(smin(o, top, 5), in, 4);
            // flakes knocked off the two arrises
            float cw = std::max(0.f, big - .10f) * 34 + .5f; float wx = x + 5 * fbm(x, y, 24, 2, .5f, 8), wy = y + 5 * fbm(x, y, 24, 2, .5f, 9); float sc = scoop(wx / 40, wy / 36, 21), sc2 = scoop(wx / 13, wy / 13, 22);
            float c1 = 34 - std::max(0.f, 26 + cw * .9f - dw) * .62f + (sc - .15f) * 19 + (sc2 - .2f) * 4; float bw = std::max(0.f, fbm(x + 300, y, 130, 2, .6f, 78) - .05f) * 18 + 1; float c2 = 34 - std::max(0.f, 16 + bw - q) * 1.0f + (scoop(wx / 30, wy / 30, 23) - .12f) * 16 + (sc2 - .2f) * 3;
            float cut = smin(prof, std::min(c1, c2), 1.5f), ch = sstep(.5f, 2.6f, prof - cut); h = cut + m.h * mixf(.22f, .7f, ch); if (q < 40) h = std::max(h, 9 + .3f * m.h); if (q < 2) { h = 9 + .3f * m.h; ch = 0; }
            // granite: packed crystals of grey and rose feldspar, white quartz and black mica
            float cx = x + 2.5f * fbm(x, y, 9, 2, .6f, 14), cy = y + 2.5f * fbm(x, y, 9, 2, .6f, 15); Wor w1 = worley(cx / 15.f, cy / 15.f, 16), w2 = worley(cx / 8.2f, cy / 8.2f, 17); float t = (w1.id & 255) / 255.f, t2 = (w2.id & 255) / 255.f;
            V3 gc = t < .30f ? V3{.40f, .385f, .37f} : t < .52f ? V3{.31f, .32f, .335f} : t < .72f ? V3{.45f, .455f, .455f} : t < .86f ? V3{.37f, .325f, .30f} : V3{.25f, .265f, .285f}; gc = mix3(gc, {.375f, .372f, .368f}, .35f) * (.95f + .10f * t2); if (t2 > .86f) gc = mix3(gc, {.12f, .125f, .135f}, .62f * sstep(.62f, .30f, w2.f1)); else if (t2 < .10f) gc = mix3(gc, {.56f, .56f, .54f}, .55f * sstep(.62f, .30f, w2.f1));
            gc = gc * (1 + .10f * fbm(x, y, 120, 3, .55f, 18)); a = gc * g_tileTone; a = mix3(a, (gc * .35f + V3{.30f, .30f, .295f}) * g_tileChip, ch); gl = .5f * (1 - ch) * sstep(18, 27, d) * sstep(9, 14, q);
        }
        size_t k = (size_t)j * R.w + i; R.H[k] = h; R.A[k] = a; R.G[k] = (uint8_t)(255 * gl); } });
    Weather w; w.edgeLight = 1.2f; w.dirt = .9f; w.seed = 3; weather(R, w, -20, -20); R.finish();
    Scene S; S.R.push_back(std::move(R)); S.L = norm({-.60f, -.78f, .50f}); S.sun = V3{1.f, .95f, .86f} * 4.6f; S.sunR = .05f; S.amb = V3{.35f, .38f, .42f}; S.bounces = 2;
    S.sky = [](V3 d) { float up = -d.y; V3 c = mix3({.26f, .255f, .25f}, {.66f, .75f, .88f}, sstep(-.7f, .7f, up - .4f * d.x)); float k = dot(d, norm({-.35f, -.75f, .55f})); return c + V3{1.f, .98f, .94f} * (3.2f * sstep(.90f, .97f, k)); };
    S.cam = [](float x, float y, V3& o, V3& d) { V3 e{288, 288, 4000}; o = e; d = norm(V3{x, y, 30} - e); }; S.minMiss = .6f;
    render(S, W, W, 576.f / W, spp, filt, out);
}
