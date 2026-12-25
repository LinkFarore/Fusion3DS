// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

// The two scenes, their light and clouds, and the tile. Included by vapor.cpp.
static void setScene(const std::string& n) {
    bool home = n == "home"; C = {};
    if (!home) {
        C.cam = {0, 2.35f, 0}; C.fovx = 62; C.horizon = .60f; C.cloudSet = 0;
        C.front = {{0, rgb(0xff9d98)}, {1.8f, rgb(0xf67ba6)}, {5.5f, rgb(0xdc66bb)}, {10.5f, rgb(0xaa58c6)}, {15.5f, rgb(0x7150c4)}, {21, rgb(0x4a56b8)}, {30, rgb(0x2f7cb0)}, {48, rgb(0x2b9aae)}, {90, rgb(0x34a8b0)}};
        C.back = {{0, rgb(0xd98fc4)}, {6, rgb(0xb888d6)}, {16, rgb(0x8a8fdc)}, {32, rgb(0x5fb0d2)}, {60, rgb(0x49b9c0)}, {90, rgb(0x3aa7b4)}};
        C.sunU = -.072f; C.sunV = .098f; C.sunR = .232f; C.sunGain = 1.7f; C.sunTop = rgb(0xffe2b0); C.sunMid = rgb(0xffb47c); C.sunLow = rgb(0xff8a78);
        C.glowCol = rgb(0xff9a98) * .50f; C.glow = .62f;
        C.lights = {{norm({-.085f, .25f, 1}), rgb(0xffb58c) * 2.6f, .05f}, {norm({.93f, .52f, .02f}), rgb(0xffbfd0) * 1.25f, .12f}};
        C.floorA = rgb(0xffd9e6); C.floorB = rgb(0x1f7692); C.seaBody = rgb(0x5a44ac) * .42f; C.seaNear = rgb(0x2b8ca4) * .55f; C.seaF0 = .14f;
        C.gridCol = rgb(0xffc0ee); C.gridGain = .75f; C.gridStep = 2.2f; C.ripple = .70f; C.fogK = .0011f; C.fogH = 6; C.stars = .9f; C.streak = .55f;
        C.cloudSun = rgb(0xffb08e) * 1.15f; C.cloudKey = rgb(0xffbfcb) * .78f; C.cloudTop = rgb(0x9d8ae6) * .50f; C.cloudLow = rgb(0xb263c4) * .42f; C.keyDir = norm({.80f, .62f, .05f});
    } else {
        C.cam = {0, 1.75f, 0}; C.fovx = 58; C.horizon = .615f; C.cloudSet = 1;
        C.front = {{0, rgb(0xffbfae)}, {2.6f, rgb(0xffa9b8)}, {7, rgb(0xee93cb)}, {12, rgb(0xbd8be0)}, {17, rgb(0x9290e4)}, {23, rgb(0x76a8e0)}, {40, rgb(0x66c8d4)}, {90, rgb(0x60c8cc)}};
        C.back = C.front;
        C.sunU = .19f; C.sunV = .085f; C.sunR = .125f; C.sunGain = 1.22f; C.sunTop = rgb(0xffeccb); C.sunMid = rgb(0xffc3a6); C.sunLow = rgb(0xff94bd);
        C.glowCol = rgb(0xffb8b4) * .50f; C.glow = .55f;
        C.lights = {{norm({.19f, .24f, 1}), rgb(0xffc4a4) * 1.7f, .06f}, {norm({.75f, .62f, -.45f}), rgb(0xffd0e4) * .9f, .16f}};
        C.floorA = rgb(0xffd9e6); C.floorB = rgb(0x2f7f93); C.seaBody = rgb(0x8a6cc8) * .7f; C.seaNear = rgb(0x4aa7bd) * .7f; C.seaF0 = .22f;
        C.gridCol = rgb(0xffe0f6); C.gridGain = .42f; C.gridStep = 1.6f; C.ripple = .8f; C.fogK = .012f; C.fogH = 6; C.stars = .35f; C.streak = .5f;
        C.cloudSun = rgb(0xffcdb8) * 1.0f; C.cloudKey = rgb(0xffd3e2) * .60f; C.cloudTop = rgb(0xc9b4f0) * .70f; C.cloudLow = rgb(0xdf9ccf) * .62f; C.keyDir = norm({.55f, .80f, -.35f});
    }
}
static void cloudSetup() {
    shapes.push_back(bakeCloud(11, 1.05f)); shapes.push_back(bakeCloud(23, .75f)); shapes.push_back(bakeCloud(37, .45f)); shapes.push_back(bakeCloud(58, 1.3f));
    auto add = [&](float azDeg, float base, float dist, float size, int sh, float yaw, float flip, float dens = 1) { float a = azDeg * PI / 180; clouds.push_back({{std::sin(a) * dist, base, std::cos(a) * dist}, size, yaw, flip, sh, dens}); };
    if (C.cloudSet == 0) {
        add(24, 4, 215, 44, 3, .2f, -1); add(33, 3, 170, 42, 0, -.3f, -1); add(14, 3, 300, 44, 1, .1f, 1); add(5, 3, 420, 42, 2, 0, -1); add(-9, 3, 440, 46, 2, .3f, 1); add(-22, 3, 260, 46, 0, .1f, 1); add(-34, 3, 220, 46, 3, .5f, -1);
        add(7.5f, 34, 330, 34, 2, .15f, 1, .55f); add(-13, 52, 330, 24, 2, .1f, -1, .5f); add(15, 88, 280, 20, 2, .1f, -1, .5f);
    } else {
        add(-26, 3, 230, 48, 0, .2f, 1); add(-14, 3, 380, 48, 2, 0, 1); add(28, 3, 250, 44, 1, .1f, -1); add(17, 3, 420, 40, 2, .1f, 1); add(2, 3, 460, 44, 2, .3f, -1); add(-35, 3, 190, 40, 3, .2f, -1); add(37, 3, 200, 44, 0, -.2f, 1);
    }
    for (int i = 0; i < 9; i++) add(50 + i * 32.5f, 3 + (i % 3) * 14, 200 + (i * 53) % 130, 52, i % 4, i * .7f, i & 1 ? 1.f : -1.f); // around and behind, seen in the chrome
    std::sort(clouds.begin(), clouds.end(), [](const Cloud& a, const Cloud& b) { return len(a.pos) < len(b.pos); });
}
static void buildDetails() {
    const float fl = .7f; // terrace over the sea
    slab({-9, -.6f, -9}, {7, fl, 13}, .035f, M_FLOOR);
    for (int i = 0; i < 4; i++) slab({-9.f, -.7f, 12.5f}, {7.f + .4f * (i + 1), fl - .175f * (i + 1), 13.4f + .42f * i}, .03f, M_STEP);
    const float cx = -5.25f, R = .33f, H = 5.0f; float top = 0;
    for (int i = -2; i < 9; i++) { float z = 9.6f + 3.3f * i; if (z > 12.6f) { slab({cx - .56f, -.5f, z - .56f}, {cx + .56f, fl, z + .56f}, .03f, M_STEP); } top = column({cx, fl, z}, R, H, i < 2 ? 2 : 1); }
    entablature(cx, top, R * .86f, 1.2f, 9.6f + 3.3f * 8 + .8f, 160);
    // broken column with a ball on it
    { V o{4.72f, fl, 8.9f}; atticBase(o, .36f, 96); put(shaft(.36f, 5, 24, 60, 1.05f), at(o + V{0, .378f, 0}), M_MARBLE, 34); SP.push_back({o + V{0, .378f + 1.10f + .30f, 0}, .30f, M_BALL}); }
    islet({10.5f, -.1f, 19}, {5.2f, .75f, 5}, 3); islet({7.2f, -.1f, 15.8f}, {1.6f, .5f, 1.4f}, 9);
    palm({7.6f, .25f, 15.4f}, 6.1f, {-.9f, 0, -1.5f}, 1.25f, 5); palm({9.4f, .4f, 19}, 7.2f, {-2.0f, 0, .3f}, 1.25f, 8); palm({11.4f, .4f, 20}, 5.6f, {.8f, 0, .3f}, 1.2f, 21);
    palm({6.35f, .28f, 15.4f}, .16f, {0, 0, 0}, .50f, 31, 24, .15f, .8f); palm({8.7f, .32f, 16.4f}, .16f, {0, 0, 0}, .62f, 32, 24, .15f, .8f); palm({7.5f, .32f, 17.8f}, .16f, {0, 0, 0}, .55f, 33, 24, .15f, .8f);
    archway({3.4f, -.3f, 34}, 1.9f, 3.6f, .42f, .35f);
    SP.push_back({{-1.71f, 1.84f, 10.2f}, .535f, M_CHROME});
    cone({-2.62f, 6.0f, 12.0f}, .44f, 1.12f, {.42f, 1, -.42f}, .3f);
    urn({-3.42f, fl, 9.1f}, .43f, .80f, 17);
    torus({2.55f, 6.2f, 12.5f}, .62f, .225f, {.50f, .55f, -.85f}, M_PEARL);
}
static void buildHome() {
    const float R = .33f, H = 4.7f;
    float z[4] = {8.6f, 12.4f, 17.5f, 24}, x[4] = {-4.35f, -5.6f, -7.3f, -9.4f};
    for (int i = 0; i < 4; i++) { slab({x[i] - .56f, -.5f, z[i] - .56f}, {x[i] + .56f, .28f, z[i] + .56f}, .03f, M_STEP); column({x[i], .28f, z[i]}, R, H, i < 2 ? 2 : 1); }
    islet({9.1f, -.1f, 17.3f}, {3.4f, .80f, 2.6f}, 6, 0);
    palm({8.15f, .3f, 16.8f}, 5.9f, {-.3f, 0, -.6f}, 1.15f, 5); palm({9.1f, .3f, 18.4f}, 4.1f, {-1.5f, 0, .2f}, .95f, 8);
    palm({7.35f, .34f, 16.8f}, .16f, {0, 0, 0}, .48f, 31, 24, .15f, .8f); palm({8.9f, .48f, 16.4f}, .16f, {0, 0, 0}, .55f, 32, 24, .15f, .8f);
    archway({-5.6f, -.5f, 62}, 2.3f, 4.4f, .5f, .30f);
    SP.push_back({{3.48f, .82f, 8.9f}, .44f, M_CHROME}); torus({-2.9f, .62f, 7.2f}, .42f, .16f, {.35f, .85f, -.5f}, M_PEARL);
}
static void buildScene(const std::string& n) { if (n == "home") buildHome(); else buildDetails(); }
// The tile: a moulded frame, seen straight on, in a small photo studio. 1 unit = 288 px of the 576 px picture.
static V studio(V d) { // y up, the camera looks along +z, so light comes from z<0
    V c = mix(rgb(0x5a4aa8) * .55f, rgb(0xd9b8f2) * .75f, sstep(-.6f, .8f, d.y - .35f * d.x)); float f = sstep(.45f, -.5f, d.z);
    c = c * (.45f + .55f * f); float th = std::acos(clampf(-d.z, -1, 1)) * 180 / PI, ph = std::atan2(d.y, d.x) * 180 / PI; // long lamps bent around the frame, so that whole edges shine
    auto lamp = [&](float a, float wide, float soft, float t0, float t1, float ts) { float q = std::fabs(std::remainder(ph - a, 360.f)); return (1 - sstep(wide - soft, wide + soft, q)) * sstep(t0 - ts, t0 + ts, th) * (1 - sstep(t1 - ts, t1 + ts, th)); };
    c += rgb(0xfff2fa) * (4.2f * lamp(128, 62, 26, 38, 74, 5)); c += rgb(0xffe2f4) * (1.5f * lamp(128, 80, 40, 9, 26, 5)); c += rgb(0xc4fbff) * (1.9f * lamp(-52, 44, 26, 48, 76, 5)); c += rgb(0xff9fd6) * (.7f * lamp(205, 40, 30, 80, 120, 12));
    return c;
}
static void tileSurface(V p, float o, Surf& s) {
    float bev = sstep(30.5f, 27, o), in = sstep(57, 61, o) * sstep(80, 77, o), pl = sstep(77, 80, o);
    float t = sat(.5f + .40f * (p.x - p.y) + bev * .34f * (o / 28 - .55f)), k = p.x * 1.3f + p.y * .7f; V pk = rgb(0xff6fbe), vi = rgb(0xae84ff), cy = rgb(0x4fdcf0), pe = rgb(0xffbfa8), mi = rgb(0x9dffe6);
    V ir = t < .5f ? mix(pk, vi, sstep(.10f, .5f, t)) : mix(vi, cy, sstep(.5f, .82f, t)); ir = mix(ir, pe, .55f * sstep(.22f, .02f, t)); ir = mix(ir, mi, .55f * sstep(.88f, 1.0f, t)); ir = mix(ir, pk, .28f * sstep(.55f, 1.f, std::sin(k * 2.6f + 2.3f)) * t);
    float n = 1 + .012f * fbm(p * 7.f, 3); V pearl = mix(rgb(0xfff8fd), ir, .20f + .20f * sstep(-.2f, .95f, std::sin(k * 2.7f + o * .05f))) * n;
    s.base = mix(pearl, ir, bev * .95f); s.base = mix(s.base, mix(ir, vi, .35f) * .74f, in); s.base = mix(s.base, rgb(0xa88be0), pl);
    s.f0 = mix(.075f, .30f, std::max(bev, in)); s.rough = mix(.17f, .055f, std::max(bev, in));
}
static int renderTile(int size, int spp, const char* out) {
    C = {}; C.sea = false; C.fogK = 0; C.studio = true; C.lights = {{norm({-.50f, .74f, -.62f}), rgb(0xfff4f6) * .66f, .22f}, {norm({.62f, -.55f, -.7f}), rgb(0x9fe9ff) * .20f, .25f}};
    vector<std::array<float, 2>> pr; auto pt = [&](float o, float h) { pr.push_back({o, h}); };
    // cross section in px: offset from the outer edge, height
    pt(0, -14); pt(0, 0); for (int i = 1; i <= 26; i++) { float a = i / 26.f * PI / 2; pt(28 * (1 - std::cos(a)), 25 * std::sin(a)); } // round glassy lip
    pt(29.3f, 24.6f); pt(31, 22.4f); pt(32.4f, 21.3f); pt(34, 21.0f); // groove, then the pearl face, slightly domed
    for (int i = 0; i <= 14; i++) { float x = i / 14.f; pt(mix(35, 56, x), 21.f + 3.2f * std::sin(PI * mix(.12f, .88f, x))); }
    for (int i = 0; i <= 12; i++) { float x = i / 12.f, a = x * PI / 2; pt(57 + 19 * std::sin(a) * .5f + 9.5f * x, 21.6f - 15.6f * (1 - std::cos(a)) * .75f - 4.f * x); }
    pt(78, 4); pt(82, 4); pt(89, 4);
    Mesh m; const int CS = 40, SS = 6; const float A = 264, Rr = 90, U = 1 / 288.f; int per = 4 * (CS + SS);
    for (auto& e : pr) for (int q = 0; q < 4; q++) { float o = e[0], a = A - o, r = Rr - o; float c0 = q * PI / 2; V cc{(q == 0 || q == 3 ? 1.f : -1.f) * (a - r), (q < 2 ? 1.f : -1.f) * (a - r), 0};
        for (int i = 0; i <= CS; i++) { float g = c0 + PI / 2 * i / CS; m.v(V{cc.x + r * std::cos(g), cc.y + r * std::sin(g), -e[1]} * U, 0, o); }
        V last = m.p.back(); V nx = q == 0 ? V{-(a - r) * U, a * U, 0} : q == 1 ? V{-a * U, -(a - r) * U, 0} : q == 2 ? V{(a - r) * U, -a * U, 0} : V{a * U, (a - r) * U, 0}; nx.z = last.z; for (int i = 1; i < SS; i++) m.v(mix(last, nx, i / (float)SS), 0, o); }
    for (int j = 0; j + 1 < (int)pr.size(); j++) for (int i = 0; i < per; i++) { int k = (i + 1) % per; m.quad(j * per + i, j * per + k, (j + 1) * per + k, (j + 1) * per + i); }
    int ce = m.v({0, 0, -4 * U}, 0, 200), b = ((int)pr.size() - 1) * per; for (int i = 0; i < per; i++) m.f.push_back({b + i, b + (i + 1) % per, ce});
    put(m, [](V v) { return v; }, M_TILE, 32); buildBvh(); vector<float> img((size_t)size * size * 4);
    par(size, [&](int j) { for (int i = 0; i < size; i++) { V s{}; float al = 0; uint32_t pid = hash32((uint32_t)(j * size + i) * 2654435761u);
        for (int k = 0; k < spp; k++) { Rng R{pid, (uint32_t)k}; float a, c; R.two(a, c); float r = .45f * std::sqrt(-2 * std::log(1 - a * .9999f)), t = 2 * PI * c, x = ((i + .5f + r * std::cos(t)) / size - .5f) * 2, y = (.5f - (j + .5f + r * std::sin(t)) / size) * 2; V o{x, y, -5}, d{0, 0, 1};
            Hit h; if (!traverse(o, d, 1e30f, h, true)) continue; V L = trace(o, d, R, nullptr); float mx = maxc(L); if (!(mx < 1e9f)) continue; if (mx > 8) L = L * (8 / mx); s += L; al += 1; }
        float* q = &img[4 * ((size_t)j * size + i)]; q[0] = s.x / spp; q[1] = s.y / spp; q[2] = s.z / spp; q[3] = al / spp; } });
    FILE* f = fopen(out, "wb"); fwrite(img.data(), 4, img.size(), f); fclose(f); return 0;
}
