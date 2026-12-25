// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

// The three scenes of the theme: shapes, light cards, materials, cameras.
enum { CHROME = 1, GUNMETAL, STEEL, WIRE, EMBER, PLATE, LIP };
struct Surf { V3 n, t, f0, kd, emit; float ax = .05f, ay = .05f, f90 = 1, diff = 0; };
struct Card { V3 c, u, v, col; float grad = .5f, edge = .02f; int bars = 0; };
struct Scene {
    int kind = 0; V3 eye, at; float roll = 0, fov = 50, focus = 5, aperture = 0, ortho = 0, clamp = 14; vector<Card> cards; V3 skyA, skyB, floorA, back;
    float hazeStart = 1e9f, hazeLen = 1;
    float haze(V3, float z) const { return z < hazeStart ? 1.f : std::exp(-(z - hazeStart) / hazeLen); }
    V3 env(V3 o, V3 d) const {
        // a dim studio: dark floor, a crisp horizon, a soft sky, and the glow of the backdrop behind the subject
        float h = d.y + .05f * std::sin(d.x * 3.1f + 1); V3 e = h < 0 ? mix(floorA, floorA * .35f, clampf(-h * 1.6f, 0, 1)) : mix(skyA, skyB, std::pow(clampf(h, 0, 1), .6f));
        if (h < 0) e = mix(skyA * .8f, e, sstep(0, .035f, -h));
        float b = clampf(-d.z, 0, 1); e += back * (b * b * b); e = e * (1 + .55f * fbm(d * 2.3f + V3(3.1f, 1.7f, .4f), 3));
        for (const Card& c : cards) { V3 n = cross(c.u, c.v); float nd = dot(n, d); if (std::fabs(nd) < 1e-6f) continue; float t = dot(n, c.c - o) / nd; if (t <= 0) continue; V3 q = o + d * t - c.c; float a = dot(q, c.u) / dot(c.u, c.u), b2 = dot(q, c.v) / dot(c.v, c.v); float A = std::fabs(a), B2 = std::fabs(b2); if (A > 1 || B2 > 1) continue;
            float g = sstep(1, 1 - c.edge, A) * sstep(1, 1 - c.edge, B2) * mixf(1, .5f + .5f * a, c.grad); if (c.bars) g *= sstep(.10f, .16f, std::fabs(std::fmod((b2 * .5f + .5f) * c.bars, 1.f) - .5f) * -1 + .5f); e += c.col * g; }
        return e;
    }
    Surf surf(int m, V3 p, V3 n, V3 t) const;
};
static V3 rgb(float r, float g, float b) { return V3(r, g, b); }
Surf Scene::surf(int m, V3 p, V3 n, V3 t) const {
    Surf s; s.n = n; s.t = len(t) > .01f ? t : V3(1, .01f, 0); s.kd = V3(.16f, .155f, .15f);
    float wear = fbm(p * 3.1f + V3(9.2f, 1.3f, 4.4f), 4), fine = fbm(p * 21.f, 3);
    switch (m) {
    case CHROME: { if (kind == 2) { s.f0 = rgb(.86f, .875f, .90f); s.ax = s.ay = .035f + .03f * sstep(.1f, .5f, wear); s.n = norm(n + V3(vnoise(p * 3.5f), vnoise(p * 3.5f + V3(9.f)), 0) * .17f); break; } s.f0 = rgb(.80f, .815f, .84f); float r = .03f + .15f * sstep(.13f, .5f, wear + fine * .35f); s.ax = r * .7f; s.ay = r; s.diff = .10f * sstep(.2f, .5f, wear + fine * .5f);
        V3 b = norm(cross(n, s.t)); float q = dot(p, b), a = dot(p, s.t), l1 = vnoise(V3(q * 95 + a * 4, a * 3.5f, 2.5f)), l2 = vnoise(V3(q * 60 - a * 17, a * 2.5f, 6.5f)); l1 = 1 - std::fabs(l1) * 9; l2 = 1 - std::fabs(l2) * 11; float sc = std::max(0.f, l1) * sstep(.0f, .5f, vnoise(p * 5.f)) + std::max(0.f, l2) * sstep(.1f, .5f, vnoise(p * 4.f + V3(5.f)));
        s.n = norm(n + b * (sc * .05f)); s.ay += .10f * std::min(1.f, sc); s.ax += .03f * std::min(1.f, sc); break; }
    case GUNMETAL: { if (kind == 2) { s.f0 = rgb(.115f, .122f, .14f); s.ax = .14f; s.ay = .30f; float l = vnoise(V3(p.x * 90, p.y * 5, 1)) + vnoise(V3(p.x * 40, p.y * 3, 7)); s.f0 = s.f0 * (1 + .12f * l); break; } s.f0 = rgb(.27f, .285f, .315f); float r = .09f + .14f * sstep(-.1f, .4f, wear + fine * .4f); s.ax = r; s.ay = r; s.diff = .12f * sstep(.0f, .4f, wear + fine * .5f); break; }
    case STEEL: { s.f0 = rgb(.56f, .57f, .59f); s.ax = .10f; s.ay = .30f; if (kind == 1) { s.ax = .05f; s.ay = .11f; s.f0 = s.f0 * (.75f + .5f * fine); break; } V3 b = norm(cross(n, s.t)); float q = dot(p, b); float l = vnoise(V3(q * 420, dot(p, s.t) * 6, 1.5f)) + vnoise(V3(q * 170, dot(p, s.t) * 3, 8.5f)); s.n = norm(n + b * (l * .06f)); s.diff = .10f; break; }
    case WIRE: s.f0 = rgb(.45f, .46f, .48f); s.ax = s.ay = .16f; break;
    case EMBER: { float q = fbm(p * 9.f, 4); s.emit = rgb(1.f, .30f, .045f) * (9.f * (.35f + sstep(-.25f, .3f, q))); if (kind == 1) {  // the seam of the plates: glowing metal, hottest at the corners and in the middle of the gap
            float ac = (p.y * .8637f - p.x * .5040f) / .015f, e = sstep(1.0f, 2.2f, std::fabs(p.x)), w = fbm(p * 1.9f + V3(3.f), 3), f = fbm(p * 34.f, 3); float ht = (.10f + .85f * e + .45f * sstep(-.05f, .35f, w)) * std::exp(-1.1f * ac * ac) * (.75f + .9f * f); ht = clampf(ht, 0, 1.3f);
            s.emit = rgb(2.6f * ht, 1.5f * ht * ht, .55f * ht * ht * ht) * (.15f + ht * 1.3f) + V3(1e-4f); } break; }
    case PLATE: {  // dark brushed steel: fine lines along t, long scrapes, blotches where it has dulled
        s.f0 = rgb(.235f, .245f, .265f) * (1 + .35f * wear); s.ax = .085f + .05f * std::fabs(wear); s.ay = .34f; V3 b = norm(cross(n, s.t)); float q = dot(p, b), a = dot(p, s.t);
        float l = vnoise(V3(q * 330, a * 2.2f, 1.5f)) + .8f * vnoise(V3(q * 140, a * 1.1f, 8.5f)) + .6f * vnoise(V3(q * 48, a * .7f, 4.5f)); s.n = norm(n + b * (l * .055f) + s.t * (.02f * vnoise(p * 60.f))); s.f0 = s.f0 * (1 + .22f * l); s.diff = .16f; s.kd = V3(.05f, .052f, .056f); break; }
    case LIP: s.f0 = rgb(.05f, .05f, .055f); s.ax = s.ay = .22f; break;
    }
    return s;
}

// ---------------------------------------------------------------- shape helpers
static V3 rotAbout(V3 v, V3 a, float ang) { float c = std::cos(ang), s = std::sin(ang); return v * c + cross(a, v) * s + a * (dot(a, v) * (1 - c)); }
static CP cp(V3 p, float rx, float ry, float ang = 0) { CP c; c.p = p; c.rx = std::max(rx, .0012f); c.ry = std::max(ry, .0012f); c.ang = ang; return c; }
// a claw: leaves `p` along `d`, bends towards `to`, ends in a needle
static Curve thorn(V3 p, V3 d, V3 to, float length, float r, float bend, float flat, int shape = ELLIPSE, float twist = 0, int n = 13) {
    Curve C; C.shape = shape; d = norm(d); V3 q = p - d * (length * 1.6f / n); float st = length / (n - 3);
    for (int i = 0; i < n; i++) { float s = clampf(float(i - 1) / (n - 3), 0, 1), w = r * (std::pow(1 - s, .95f) * (1 + .55f * std::exp(-s * 9))) * (i == 0 ? .1f : i == 1 ? .55f : 1.f); C.c.push_back(cp(q, w, w * flat, twist * s)); V3 a = cross(d, to); if (len(a) > 1e-3f) d = rotAbout(d, norm(a), bend / n * (.4f + 1.2f * s)); q += d * st; }
    return C;
}
struct Flow {  // strands that follow a spine, wound around it
    Curve sp;
    explicit Flow(const vector<V3>& pts) { for (V3 p : pts) sp.c.push_back(cp(p, 1, 1)); sp.finish(); }
    V3 at(float s, float rho, float phi, V3* tan = nullptr) const { CP q; V3 d; sp.eval(clampf(s, 0, 1) * sp.spans(), q, d); V3 T = norm(d), N = norm(q.n - T * dot(q.n, T)), Bn = cross(T, N); if (tan) *tan = T; float over = s < 0 ? s : s > 1 ? s - 1 : 0; return q.p + d * (over * sp.spans()) + (N * std::cos(phi) + Bn * std::sin(phi)) * rho; }
};

static Curve hornCurve(const vector<V3>& pts, float r, float flat, int shape, float tw, float swell = .5f, float pw = .8f) {  // drawn by hand: a big claw through the given points
    Curve C, G0; C.shape = shape; for (V3 p : pts) G0.c.push_back(cp(p, 1, 1)); G0.c.insert(G0.c.begin(), cp(pts[0] * 2.f - pts[1], 1, 1)); G0.c.push_back(cp(pts.back() * 2.f - pts[pts.size() - 2], 1, 1)); G0.finish(); const int n = 18;
    for (int i = 0; i < n; i++) { float s = clampf(float(i - 1) / (n - 3), 0, 1); CP q; V3 d; G0.eval(s * G0.spans(), q, d); float w = r * std::pow(1 - s, pw) * (1 + swell * std::exp(-s * 7) + .25f * std::sin(PI * s)); C.c.push_back(cp(q.p + d * (i == 0 ? -.3f : 0.f), w, w * flat, tw * s)); }
    return C;
}
static size_t horn(Field& Fd, const vector<V3>& pts, float r, float flat, int shape, float tw, float swell = .5f) { Curve C = hornCurve(pts, r, flat, shape, tw, swell); Fd.add(C); return Fd.cs.size() - 1; }

static void hero(Scene& S, float cell) {
    Flow F({V3(-4.9f, -4.0f, 3.2f), V3(-3.4f, -2.5f, 2.0f), V3(-2.0f, -1.35f, .95f), V3(-.75f, -.50f, .2f), V3(.35f, .02f, -.15f), V3(1.25f, .72f, -.6f), V3(2.2f, 1.75f, -1.2f), V3(3.5f, 2.9f, -2.1f), V3(5.2f, 4.1f, -3.2f)});
    Rng R(20); Field A, G, ST, WI; A.k = .024f; G.k = .014f; ST.k = .006f; WI.k = .004f;
    const float s0 = .47f;  // the knot, where everything is drawn together
    auto pinch = [&](float s) { float q = (s - s0) / .28f; return .30f + .75f * (std::sqrt(1 + q * q) - 1); };
    auto strand = [&](Field& Fd, float a, float b, float rho, float phi, float tw, float r, float flat, int shape, float fl, float fn, float ft, float wob, int n) {
        Curve C; C.shape = shape; C.fAmp = fl; C.fN = fn; C.fTw = ft; float o1 = R.r(0, 50), an = R.r(0, 6);
        for (int i = 0; i < n; i++) { float u = float(i - 1) / (n - 3), s = mixf(a, b, u); float uu = clampf(u, 0, 1), bell = std::pow(std::max(0.f, std::sin(PI * std::pow(uu, .85f))), .8f);
            float rr = rho * pinch(s) * 1.6f + (std::pow(1 - uu, 6.f) + std::pow(uu, 6.f)) * .35f; float ph = phi + tw * (s - s0) * 2 * PI + wob * vnoise(V3(s * 5, o1, 0)); V3 p = F.at(s, rr, ph); p += V3(vnoise(V3(s * 7, o1, 1)), vnoise(V3(s * 7, o1, 2)), vnoise(V3(s * 7, o1, 3))) * (wob * .12f);
            float w = r * bell * (1 + .3f * vnoise(V3(s * 9, o1, 4))); C.c.push_back(cp(p, w, w * flat, an + ph * .8f + 1.5f * tw * (s - s0) * PI)); }
        Fd.add(C); return Fd.cs.size() - 1; };
    auto grow = [&](size_t host, float u, float ph, float side, float lean, float L, float r, float bend, float flat, int shape, float tw) {  // a thorn on a strand
        const Curve& C = A.cs[host]; float t = C.spans() * u; CP q; V3 d; C.eval(t, q, d); V3 T = norm(d), N = norm(q.n - T * dot(q.n, T)), out = N * std::cos(ph) + cross(T, N) * std::sin(ph); V3 away = q.p - F.at(u, 0, 0); out = norm(out + norm(away) * side); T = lean < 0 ? -T : T;
        Curve c = thorn(q.p, out + T * std::fabs(lean), T, L, std::min(r, std::min(q.rx * .75f, q.ry * 1.5f)), bend, flat, shape, tw); A.add(c); };
    // large forms first
    vector<size_t> hosts;
    const float tr[5] = {.185f, .125f, .165f, .11f, .15f}, ta[5] = {-.02f, .12f, .06f, -.03f, .16f}, tb[5] = {.99f, .90f, 1.04f, .82f, 1.02f};
    for (int i = 0; i < 5; i++) hosts.push_back(strand(A, ta[i], tb[i], .40f + .05f * (i & 1), .3f + i * 1.2566f, 1.05f, tr[i], i & 1 ? .8f : .62f, ELLIPSE, i == 0 || i == 3 ? .07f : 0, 3, .9f, .35f, 26));
    size_t trunk = hosts.size();
    // the claws thrown out from the knot, each placed for the picture
    hosts.push_back(horn(A, {V3(.15f, -.05f, .0f), V3(-.25f, .30f, .42f), V3(-.72f, .74f, .62f), V3(-1.30f, 1.02f, .66f), V3(-1.95f, 1.08f, .52f), V3(-2.45f, .86f, .3f)}, .150f, .55f, LENS, 1.3f));
    hosts.push_back(horn(A, {V3(.35f, .05f, .0f), V3(.28f, .50f, .34f), V3(.36f, .92f, .46f), V3(.66f, 1.22f, .42f), V3(1.10f, 1.30f, .3f)}, .115f, .7f, ELLIPSE, .8f));
    hosts.push_back(horn(A, {V3(.30f, .0f, .0f), V3(.80f, -.30f, .50f), V3(1.32f, -.76f, .72f), V3(1.95f, -1.06f, .74f), V3(2.62f, -1.02f, .6f)}, .145f, .5f, LENS, -1.4f));
    hosts.push_back(horn(A, {V3(.05f, -.10f, .1f), V3(.02f, -.55f, .42f), V3(-.22f, -.96f, .56f), V3(-.68f, -1.24f, .5f)}, .10f, .7f, ELLIPSE, .7f));
    hosts.push_back(horn(A, {V3(.75f, .35f, -.3f), V3(1.25f, .25f, .05f), V3(1.80f, .32f, .25f), V3(2.22f, .62f, .2f), V3(2.36f, 1.0f, .0f)}, .10f, .6f, ELLIPSE, 1.f));
    hosts.push_back(horn(A, {V3(-.5f, -.35f, .2f), V3(-.95f, -.05f, .35f), V3(-1.45f, .22f, .3f), V3(-2.05f, .28f, .1f)}, .095f, .6f, LENS, 1.f));
    size_t claws = hosts.size();
    // blades: broad and thin with an edge
    for (int i = 0; i < 5; i++) hosts.push_back(strand(A, R.r(.12f, .32f), R.r(.72f, 1.03f), R.r(.45f, .8f), i * 1.25f + R.r(0, .5f), R.r(.4f, .75f), R.r(.16f, .30f), .15f, LENS, 0, 0, 0, .6f, 22));
    for (int i = 0; i < 3; i++) hosts.push_back(strand(A, .26f + .05f * i, .66f + .05f * i, .72f, i * 2.1f + .4f, 1.9f, .13f, .16f, LENS, 0, 0, 0, .3f, 22));  // ribbons wound around the knot
    for (int i = 0; i < 5; i++) hosts.push_back(strand(A, .27f + .03f * (i & 3), .62f + .04f * i, .60f + .04f * (i & 1), i * 1.2566f + .9f, 1.7f, .045f + .012f * (i & 1), .75f, ELLIPSE, 0, 0, 0, .3f, 24));  // and cords between them
    // sinews
    for (int i = 0; i < 6; i++) hosts.push_back(strand(A, R.r(.12f, .38f), R.r(.65f, 1.f), R.r(.3f, .8f), i * 2.4f, R.r(.6f, 1.1f), R.r(.035f, .085f), R.r(.5f, .9f), ELLIPSE, i % 3 ? 0 : .12f, 3, R.r(1, 3), .8f, 24));
    // combs of thorns that swell and fade in a rhythm
    for (int c = 0; c < 2; c++) for (int i = 0; i < 12; i++) { float u = i / 11.f, e = std::sin(PI * (u * .9f + .08f)); grow(hosts[c], mixf(c ? .16f : .54f, c ? .42f : .82f, u), c ? 2.2f : 1.2f + u * .5f, .6f, .75f, .16f + .55f * e, .022f + .038f * e, 1.1f, .6f, ELLIPSE, 0); }
    for (size_t c = trunk; c < claws; c++) for (int i = 0; i < 4; i++) { const Curve& C = A.cs[hosts[c]]; float u = .22f + .15f * i; CP q; V3 d; C.eval(C.spans() * u, q, d); V3 T = norm(d); float L = (.62f - .11f * i) * R.r(.7f, 1.2f); V3 o = rotAbout(norm(cross(T, V3(.2f, .3f, 1))), T, (c & 1 ? 3.1f : 0) + R.r(-.5f, .5f)); Curve t = thorn(q.p, o * 1.15f + T * .8f, T, L, std::min(std::min(q.rx * .6f, q.ry), .012f + L * .06f), R.r(.3f, .8f), .65f, ELLIPSE, 0); A.add(t); }
    // strays
    for (int i = 0; i < 22; i++) { float L = .25f + 1.0f * std::pow(R.f(), 2.6f); size_t h = R.f() < .5f ? size_t(R.f() * trunk) : claws + size_t(R.f() * (hosts.size() - claws)); grow(hosts[h], R.r(.14f, .84f), R.r(0, 2 * PI), .9f, R.f() < .3f ? -.7f : R.r(.3f, 1.f), L, .02f + L * .06f, R.r(.5f, 1.8f), R.r(.5f, .9f), i % 4 ? ELLIPSE : LENS, R.r(-1, 1)); }
    // drops that came loose
    for (int i = 0; i < 15; i++) { V3 p = F.at(R.r(.25f, .8f), R.r(.55f, 1.15f), R.r(0, 7)); float r = .012f + .05f * std::pow(R.f(), 3.f); V3 d = norm(V3(R.g(), R.g(), R.g()) + V3(1.2f, .9f, -.4f)); Curve C; for (int j = 0; j < 6; j++) C.c.push_back(cp(p + d * ((j - 2.5f) * r * .22f), r, r)); A.add(C); }
    // slimmer claws between the big ones, so that it does not read as an animal with four limbs
    for (const Curve& c : {hornCurve({V3(.10f, .0f, .1f), V3(-.03f, .45f, .45f), V3(-.24f, .95f, .62f), V3(-.60f, 1.45f, .55f)}, .058f, .7f, ELLIPSE, 1.f), hornCurve({V3(.45f, -.05f, .1f), V3(.78f, -.55f, .38f), V3(.98f, -1.08f, .46f), V3(.90f, -1.62f, .36f)}, .078f, .55f, LENS, 1.4f),
         hornCurve({V3(.50f, .10f, .1f), V3(1.10f, .10f, .60f), V3(1.72f, -.12f, .85f), V3(2.45f, -.10f, .85f)}, .090f, .24f, LENS, 5.f), hornCurve({V3(-.20f, -.20f, .2f), V3(-.75f, -.40f, .62f), V3(-1.32f, -.40f, .72f), V3(-1.95f, -.12f, .62f)}, .088f, .36f, LENS, -3.2f),
         hornCurve({V3(-.45f, -.25f, .2f), V3(-.75f, .22f, .40f), V3(-.92f, .62f, .30f), V3(-1.30f, .98f, .05f)}, .050f, .7f, ELLIPSE, 1.f)}) { Curve q = c; A.add(q); q = A.cs.back(); for (int i = 0; i < 3; i++) { CP e; V3 d; q.eval(q.spans() * (.30f + .17f * i), e, d); V3 T = norm(d), o = norm(cross(T, V3(.3f, .4f, 1))) * (i & 1 ? 1.f : -1.f); float L = .34f - .07f * i; Curve t = thorn(e.p, o * 1.2f + T * .75f, T, L, std::min(std::min(e.rx * .5f, e.ry * .9f), .024f), .6f, .6f, ELLIPSE, 0); A.add(t); } }
    A.finish(); Mesher(A, cell, CHROME);
    { Field E; E.k = .01f; Curve C; for (int i = 0; i < 9; i++) { float u = (i - 4) / 3.f; C.c.push_back(cp(F.at(s0 + .045f * u, 0, 0), .085f * std::sqrt(std::max(0.f, 1 - u * u)), .085f * std::sqrt(std::max(0.f, 1 - u * u)))); } E.add(C); E.finish(); Mesher(E, cell, EMBER); }
    for (int i = 0; i < 6; i++) strand(G, R.r(.08f, .3f), R.r(.6f, 1.04f), R.r(.1f, .55f), i * 2.1f + 1, R.r(.7f, 1.3f), R.r(.05f, .11f), .8f, ELLIPSE, i % 2 ? .16f : 0, 5, R.r(1.5f, 4), .6f, 24);
    G.finish(); Mesher(G, cell, GUNMETAL); G = Field(); G.k = .014f;
    // far behind, lost in the smoke, and close to the lens
    horn(G, {V3(-7.5f, 3.6f, -6.5f), V3(-4.8f, 3.3f, -6.f), V3(-2.4f, 2.2f, -5.6f), V3(-.6f, 2.0f, -5.4f), V3(1.2f, 3.0f, -5.4f)}, .34f, .6f, LENS, 2.f, 0);
    horn(G, {V3(8.2f, -1.2f, -6.5f), V3(5.4f, -1.9f, -6.2f), V3(3.0f, -2.3f, -6.f), V3(1.0f, -3.4f, -5.8f)}, .30f, .55f, LENS, -2.f, 0);
    horn(G, {V3(6.5f, 1.2f, -7.f), V3(4.3f, .2f, -6.6f), V3(2.4f, .3f, -6.4f), V3(.8f, 1.2f, -6.2f)}, .26f, .6f, LENS, 2.f, 0);
    G.finish(); Mesher(G, cell > 0 ? std::max(cell * 2, .02f) : 0, GUNMETAL);
    // twisted struts of brushed steel, straight against all the curves
    auto strut = [&](V3 a, V3 b, float r, float flat, float tw) { Curve C; C.shape = BOX; const int n = 60; for (int i = 0; i < n; i++) { float u = float(i - 1) / (n - 3); V3 p = mix(a, b, u); C.c.push_back(cp(p, r, r * flat, tw * u * 2 * PI)); } ST.add(C); };
    strut(V3(-4.6f, 1.55f, -1.6f), V3(4.2f, -1.75f, -.9f), .085f, .5f, 6.f); strut(V3(-1.9f, -3.4f, -2.4f), V3(1.7f, 3.6f, -3.0f), .075f, 1.f, 5.f);
    ST.finish(); Mesher(ST, cell * .8f, STEEL);
    for (int i = 0; i < 7; i++) { strand(WI, R.r(-.05f, .3f), R.r(.7f, 1.05f), R.r(.5f, 1.2f), R.r(0, 7), R.r(.3f, 1.f), R.r(.006f, .012f), 1, ELLIPSE, 0, 0, 0, 1.0f, 24); }
    sweepTubes(WI, WIRE, cell);
    S.eye = V3(-.35f, -.25f, 5.0f); S.at = V3(.0f, .02f, 0); S.fov = 54; S.focus = 4.9f; S.aperture = .05f; S.hazeStart = 5.3f; S.hazeLen = 4.2f;
    S.skyA = rgb(.26f, .30f, .36f); S.skyB = rgb(.03f, .04f, .055f); S.floorA = rgb(.022f, .022f, .026f); S.back = rgb(.10f, .125f, .16f);
    S.cards = {{V3(-3.6f, 5.2f, 3.2f), V3(2.4f, .6f, .9f), V3(-.5f, .5f, -1.5f), rgb(6.6f, 7.3f, 8.2f), .7f, .02f, 3},
               {V3(6.5f, 1.5f, 2.f), V3(.25f, 0, .4f), V3(-.3f, 3.2f, .0f), rgb(6.f, 7.6f, 10.f), .2f, .05f, 0},
               {V3(4.6f, -3.2f, -2.6f), V3(2.6f, .7f, 1.2f), V3(-.5f, 1.5f, -.4f), rgb(13.f, 4.1f, .75f), .6f, .03f, 0},
               {V3(-6.2f, -1.2f, 1.f), V3(.1f, .3f, 1.6f), V3(-.2f, 1.7f, -.3f), rgb(1.3f, 1.8f, 2.6f), .8f, .03f, 2},
               {V3(0, 1.5f, 8.5f), V3(5.f, 0, 0), V3(0, .35f, .1f), rgb(2.4f, 2.5f, 2.7f), .6f, .1f, 0},
               {V3(-2.6f, -.6f, 7.6f), V3(1.1f, .25f, 0), V3(-.2f, .8f, 0), rgb(1.7f, 2.0f, 2.4f), .7f, .03f, 2},
               {V3(1.4f, 3.0f, 6.4f), V3(1.0f, .1f, 0), V3(-.05f, .42f, -.3f), rgb(6.0f, 6.6f, 7.4f), .5f, .03f, 0}};
}

// ---------------------------------------------------------------- the grid's background: metal that grows out of a seam between two brushed plates
static void plate(const vector<V3>& c, float zt, float bev, float depth, V3 brush, int mat) {  // convex outline, counter-clockwise, round edge
    const int K = 8; size_t n = c.size(); vector<vector<uint32_t>> ring; vector<V3> in, en(n);
    for (size_t i = 0; i < n; i++) { V3 a = c[(i + n - 1) % n], b = c[i], d = c[(i + 1) % n]; V3 e1 = norm(b - a), e2 = norm(d - b), n1(e1.y, -e1.x, 0), n2(e2.y, -e2.x, 0); V3 m = (n1 + n2) / (1 + dot(n1, n2)); in.push_back(b - m * bev); en[i] = m; }
    for (size_t i = 0; i < n; i++) { size_t j = (i + 1) % n; V3 e = norm(c[j] - c[i]), o(e.y, -e.x, 0);
        for (int k = 0; k <= K; k++) { float a0 = PI / 2 * std::min(k, K - 1) / (K - 1), z0 = k < K ? zt - bev + bev * std::cos(a0) : zt - depth; float a1 = PI / 2 * std::min(k + 1, K - 1) / (K - 1); if (k == K) break; float z1 = k + 1 < K ? zt - bev + bev * std::cos(a1) : zt - depth;
            V3 p0 = in[i] + en[i] * (bev * std::sin(a0)), p1 = in[j] + en[j] * (bev * std::sin(a0)), q0 = in[i] + en[i] * (bev * std::sin(a1)), q1 = in[j] + en[j] * (bev * std::sin(a1)); p0.z = p1.z = z0; q0.z = q1.z = z1; V3 N0 = o * std::sin(a0) + V3(0, 0, std::cos(a0)), N1 = o * std::sin(a1) + V3(0, 0, std::cos(a1));
            uint32_t b = uint32_t(M.p.size()); for (V3 p : {p0, p1, q1, q0}) M.p.push_back(p); for (V3 q : {N0, N0, N1, N1}) M.n.push_back(q); for (int t = 0; t < 4; t++) M.t.push_back(e); for (uint32_t t : {0u, 1u, 2u, 0u, 2u, 3u}) M.idx.push_back(b + t); M.mat.push_back(uint8_t(STEEL)); M.mat.push_back(uint8_t(STEEL)); } }
    for (size_t i = 1; i + 1 < n; i++) { V3 a = in[0], b = in[i], d = in[i + 1]; a.z = b.z = d.z = zt; addTri(a, b, d, V3(0, 0, 1), brush, mat); }
}
static void vine(Field& F, const vector<V3>& pts, float r, float flat, int shape, float tw, int wraps, int barbs, Rng& R, float side) {  // a claw with thinner strands wound around it and barbs on one side
    Curve C = hornCurve(pts, r, flat, shape, tw, .35f, .7f); vector<V3> ax; for (auto& q : C.c) ax.push_back(q.p); Flow W(ax);
    for (int w = 0; w < wraps; w++) { Curve Q; const int n = 26; float a = R.r(-.02f, .12f), b = R.r(.55f, .95f), ph = R.r(0, 7), tn = R.r(1.1f, 2.0f) * (w & 1 ? 1 : 1), rr = r * R.r(.22f, .38f); for (int i = 0; i < n; i++) { float u = clampf(float(i - 1) / (n - 3), 0, 1), s = mixf(a, b, u), h = r * std::pow(1 - clampf(s, 0, .97f), .7f), g = std::pow(std::max(0.f, std::sin(PI * std::pow(u, .7f))), .7f); Q.c.push_back(cp(W.at(s, h * (1.0f + .6f * vnoise(V3(s * 6, ph, 0)) + 1.6f * std::pow(u, 5.f)), ph + tn * 2 * PI * s), rr * g, rr * g * .7f, u * 3)); } F.add(Q); }
    C.finish(); for (int i = 0; i < barbs; i++) { float u = .16f + .66f * i / std::max(1, barbs - 1); CP q; V3 d; C.eval(C.spans() * u, q, d); V3 T = norm(d), o = norm(cross(V3(0, 0, 1), T)) * side + V3(0, 0, R.r(.1f, .5f)); float L = r * R.r(2.4f, 3.6f) * (1 - .55f * u); Curve t = thorn(q.p, o * .7f + T, T, L, std::min(q.rx * .55f, L * .10f), R.r(.4f, 1.0f), .65f, ELLIPSE, 0); F.add(t); }
    Curve D = hornCurve(pts, r, flat, shape, tw, .35f, .7f); F.add(D);
}
static void homeScene(Scene& S, float cell) {
    Rng R(7); Field A, G, WI; A.k = .016f; G.k = .012f;
    vine(A, {V3(-2.75f, -1.75f, -.35f), V3(-2.15f, -1.28f, .12f), V3(-1.55f, -1.05f, .30f), V3(-.85f, -1.12f, .26f), V3(-.15f, -1.24f, .15f), V3(.55f, -1.10f, .03f)}, .145f, .6f, ELLIPSE, 1.2f, 3, 6, R, 1);
    vine(A, {V3(-2.45f, -1.9f, -.3f), V3(-2.12f, -1.1f, .16f), V3(-1.98f, -.5f, .30f), V3(-2.10f, .15f, .22f), V3(-1.98f, .72f, .04f)}, .125f, .5f, LENS, -2.2f, 2, 5, R, -1);
    vine(A, {V3(-2.6f, -1.6f, -.3f), V3(-2.0f, -1.12f, .30f), V3(-1.45f, -.74f, .42f), V3(-1.02f, -.72f, .22f), V3(-.78f, -.86f, .03f)}, .075f, .7f, ELLIPSE, 1.f, 1, 2, R, 1);
    vine(A, {V3(2.75f, 1.75f, -.35f), V3(2.15f, 1.26f, .14f), V3(1.50f, 1.06f, .32f), V3(.80f, 1.14f, .27f), V3(.10f, 1.22f, .15f), V3(-.60f, 1.08f, .03f)}, .155f, .5f, LENS, 2.2f, 3, 6, R, 1);
    vine(A, {V3(2.45f, 1.9f, -.3f), V3(2.14f, 1.1f, .18f), V3(2.00f, .48f, .32f), V3(2.12f, -.18f, .22f), V3(1.96f, -.78f, .04f)}, .13f, .62f, ELLIPSE, -1.2f, 2, 5, R, -1);
    vine(A, {V3(2.6f, 1.6f, -.3f), V3(1.98f, 1.10f, .32f), V3(1.42f, .72f, .40f), V3(1.05f, .70f, .22f), V3(.84f, .82f, .03f)}, .07f, .7f, ELLIPSE, 1.f, 1, 2, R, 1);
    for (int e = 0; e < 2; e++) { float m = e ? 1.f : -1.f;
        for (int i = 0; i < 9; i++) { float a = R.r(-.35f, 1.9f), L = R.r(.35f, .95f); V3 b(m * R.r(1.85f, 2.15f), m * R.r(1.02f, 1.22f), R.r(.0f, .22f)), d(-m * std::cos(a), -m * std::sin(a), R.r(.0f, .7f)); Curve t = thorn(b, d, V3(d.x * .6f - m * .5f, d.y * .4f, -.9f), L, .022f + L * .045f, R.r(.6f, 1.4f), R.r(.45f, .8f), i % 3 ? ELLIPSE : LENS, R.r(-2, 2)); A.add(t); }
        for (int i = 0; i < 9; i++) { float r = .012f + .034f * std::pow(R.f(), 2.2f); V3 p = i & 1 ? V3(m * R.r(.6f, 1.75f), m * R.r(.86f, 1.02f), r * .35f) : V3(m * R.r(1.45f, 1.8f), m * R.r(.1f, .9f), r * .35f); V3 d = norm(V3(R.g(), R.g(), 0)); Curve C; for (int j = 0; j < 6; j++) C.c.push_back(cp(p + d * ((j - 2.5f) * r * .25f), r, r)); A.add(C); } }
    A.finish(); Mesher(A, cell, CHROME);
    for (int e = 0; e < 2; e++) for (int i = 0; i < 4; i++) { float m = e ? 1.f : -1.f; bool v = i & 1; vector<V3> p; float x0 = R.r(2.2f, 2.6f), y0 = R.r(1.2f, 1.6f), lift = R.r(.08f, .4f); for (int j = 0; j < 6; j++) { float u = j / 5.f; V3 q = v ? V3(x0 - .35f * u + .16f * vnoise(V3(u * 3, float(i), 5.f + e)), y0 - u * R.r(1.7f, 2.3f), 0) : V3(x0 - u * R.r(2.0f, 3.0f), y0 - .25f * u + .16f * vnoise(V3(u * 3, float(i), 9.f + e)), 0); q.z = -.3f + (lift + .3f) * std::sin(PI * std::min(1.f, .15f + u * .85f)) + .02f; p.push_back(V3(q.x * m, q.y * m, q.z)); } if (i < 2) { Curve c = hornCurve(p, .035f, .8f, ELLIPSE, 1.f, 0); G.add(c); } else { Curve c = hornCurve(p, .010f, 1, ELLIPSE, 0, 0, .1f); WI.add(c); } }
    G.finish(); Mesher(G, cell, GUNMETAL); WI.finish(); sweepTubes(WI, WIRE, cell);
    if (cell > 0) {
        // the seam runs from corner to corner
        V3 a(-4.f, -2.33f, 0), b(4.f, 2.33f, 0), d = norm(b - a), n(-d.y, d.x, 0); float g = .014f; V3 br = norm(V3(.93f, -.36f, 0)), br2 = norm(V3(.80f, .60f, 0));
        plate({a - n * g, V3(-4, -4, 0), V3(4, -4, 0), b - n * g}, 0, .022f, .25f, br, PLATE); plate({a + n * g, b + n * g, V3(4, 4, 0), V3(-4, 4, 0)}, -.012f, .022f, .25f, br2, PLATE);
        V3 q0 = a - n * .2f, q1 = b - n * .2f, q2 = b + n * .2f, q3 = a + n * .2f; for (V3* q : {&q0, &q1, &q2, &q3}) q->z = -.22f; addTri(q0, q1, q2, V3(0, 0, 1), d, EMBER); addTri(q0, q2, q3, V3(0, 0, 1), d, EMBER);
    }
    S.kind = 1; S.eye = V3(-.15f, -.55f, 6.f); S.at = V3(0, -.02f, 0); S.fov = 40; S.focus = 5.85f; S.aperture = .035f;
    S.skyA = rgb(.20f, .235f, .28f); S.skyB = rgb(.03f, .04f, .055f); S.floorA = rgb(.022f, .022f, .026f); S.back = rgb(.0f, .0f, .0f);
    S.cards = {{V3(-3.6f, 5.2f, 3.6f), V3(2.4f, .6f, .9f), V3(-.5f, .5f, -1.5f), rgb(6.6f, 7.3f, 8.2f), .7f, .02f, 3},
               {V3(6.5f, 1.5f, 3.f), V3(.25f, 0, .4f), V3(-.3f, 3.2f, .0f), rgb(6.f, 7.6f, 10.f), .2f, .05f, 0},
               {V3(4.2f, -4.8f, 1.6f), V3(2.6f, .7f, .6f), V3(-.3f, .5f, -1.2f), rgb(12.f, 3.8f, .7f), .6f, .03f, 0},
               {V3(-6.2f, -1.2f, 2.f), V3(.1f, .3f, 1.6f), V3(-.2f, 1.7f, -.3f), rgb(1.6f, 2.2f, 3.1f), .8f, .03f, 2},
               {V3(-1.5f, 4.2f, 9.f), V3(4.5f, 1.6f, 0), V3(-.35f, 1.f, 0), rgb(.66f, .78f, .95f), .8f, .6f, 0}};
}

// ---------------------------------------------------------------- the tile's frame; one unit is 264 pixels, the outline of the frame
static void tileScene(Scene& S, float) {
    const float U = 264.f; auto ring = [&](const vector<V3>& pf, int mat, float r0, float r1) {  // profile (inset, height, -) in pixels, swept around the rounded square
        const int P = int(pf.size()), Q = 4 * 160; auto pos = [&](float a, float e, float z) {  // a: 0..4 around
            float h = 264 - e, r = mixf(r0, r1, clampf(e / 78, 0, 1)), arc = PI / 2 * r, st = 2 * (h - r), per = arc + st; int q = int(std::floor(a)); float s = (a - q) * per; V3 p; if (s < st) p = V3(h, -h + r + s, 0); else { float t = (s - st) / r; p = V3(h - r + r * std::cos(t), h - r + r * std::sin(t), 0); }
            for (int i = 0; i < (q & 3); i++) p = V3(-p.y, p.x, 0); p.z = z; return p / U; };
        uint32_t b = uint32_t(M.p.size());
        for (int i = 0; i < Q; i++) for (int j = 0; j < P; j++) { float a = 4.f * i / Q; V3 p = pos(a, pf[j].x, pf[j].y), da = pos(a + .002f, pf[j].x, pf[j].y) - pos(a - .002f + (i ? 0 : 4), pf[j].x, pf[j].y); int j0 = std::max(0, j - 1), j1 = std::min(P - 1, j + 1); V3 de = pos(a, pf[j1].x, pf[j1].y) - pos(a, pf[j0].x, pf[j0].y); V3 n = norm(cross(de, da)); if (n.z < 0) n = -n; if (j == 0) n = norm(V3(p.x, p.y, 0) * .0f + n); M.p.push_back(p); M.n.push_back(n); M.t.push_back(norm(da)); }
        for (int i = 0; i < Q; i++) for (int j = 0; j + 1 < P; j++) { uint32_t i1 = uint32_t((i + 1) % Q); uint32_t v0 = b + i * P + j, v1 = b + i * P + j + 1, v2 = b + i1 * P + j + 1, v3 = b + i1 * P + j; for (uint32_t t : {v0, v1, v2, v0, v2, v3}) M.idx.push_back(t); M.mat.push_back(uint8_t(mat)); M.mat.push_back(uint8_t(mat)); } };
    vector<V3> o, c, l; const float e0 = 33, h0 = 36;
    for (int i = 0; i <= 48; i++) { float t = PI / 2 * i / 48; o.push_back(V3(e0 * .72f * (1 - std::cos(t)), h0 * std::sin(t), 0)); }  // heavy round rim
    for (int i = 1; i <= 32; i++) { float t = PI / 2 * i / 32; o.push_back(V3(e0 * .72f + e0 * .28f * std::sin(t), h0 - 12 * (1 - std::cos(t)), 0)); } ring(o, CHROME, 90, 26);
    for (int i = 0; i <= 40; i++) { float u = i / 40.f; c.push_back(V3(e0 - .5f + 31 * u, h0 - 13 - 11 * std::sin(PI * std::pow(u, .8f)) - 3 * u, 0)); } ring(c, GUNMETAL, 90, 26);  // dark hollow
    for (int i = 0; i <= 30; i++) { float t = PI / 2 * i / 30; l.push_back(V3(63 + 14 * std::sin(t), 3 + 17 * std::cos(t), 0)); } l.push_back(V3(80, 3, 0)); l.push_back(V3(120, 3, 0)); ring(l, LIP, 90, 26);
    // two forged thorns grip the corners: they come over the rim and run out in the hollow
    for (float ac : {1.86f, 3.86f}) { const int Q = 420, P = 25; uint32_t b0 = uint32_t(M.p.size()); vector<V3> pp;
        for (int i = 0; i <= Q; i++) { float u = 2.f * i / Q - 1, a = ac + u * (u < 0 ? .84f : .66f), w = 14.5f * std::pow(std::max(0.f, 1 - std::pow(std::fabs(u), 1.5f)), .9f) + .15f, e = 38.f + 24.f * std::sin(PI / 2 * u);
            float zs = e < 24 ? 36 * std::sqrt(std::max(0.f, 1 - (1 - e / 24) * (1 - e / 24))) : e < 33 ? mixf(36, 26, (e - 24) / 9) : mixf(26, 13, sstep(33, 50, e));  // it climbs over the rim and dives into the hollow
            for (int j = 0; j < P; j++) { float t = PI * j / (P - 1), in = e - w * std::cos(t), z = zs - 3 + 1.45f * w * std::sin(t); float h = 264 - in, rr = mixf(90, 26, clampf(in / 78, 0, 1)), arc = PI / 2 * rr, st = 2 * (h - rr), per = arc + st; int q = int(std::floor(a)); float s2 = (a - q) * per; V3 p; if (s2 < st) p = V3(h, -h + rr + s2, 0); else { float t2 = (s2 - st) / rr; p = V3(h - rr + rr * std::cos(t2), h - rr + rr * std::sin(t2), 0); }
                for (int k = 0; k < (q & 3); k++) p = V3(-p.y, p.x, 0); p.z = z; pp.push_back(p / U); } }
        for (int i = 0; i <= Q; i++) for (int j = 0; j < P; j++) { auto at = [&](int a, int c) { return pp[size_t(std::max(0, std::min(Q, a))) * P + std::max(0, std::min(P - 1, c))]; }; V3 da = at(i + 1, j) - at(i - 1, j), dj = at(i, j + 1) - at(i, j - 1), n = norm(cross(dj, da)); if (n.z < 0) n = -n; M.p.push_back(at(i, j)); M.n.push_back(n); M.t.push_back(norm(da)); }
        for (int i = 0; i < Q; i++) for (int j = 0; j + 1 < P; j++) { uint32_t v = b0 + i * P + j; for (uint32_t t : {v, v + 1, v + P + 1, v, v + P + 1, v + P}) M.idx.push_back(t); M.mat.push_back(CHROME); M.mat.push_back(CHROME); } }
    S.kind = 2; S.eye = V3(0, 0, 6); S.at = V3(0, 0, 0); S.ortho = 288.f / U; S.clamp = 30;
    S.skyA = rgb(.85f, .95f, 1.06f); S.skyB = rgb(.07f, .09f, .12f); S.floorA = rgb(.03f, .03f, .034f); S.back = rgb(0, 0, 0);
    S.cards = {{V3(-1.6f, 3.2f, 1.8f), V3(1.9f, .5f, .2f), V3(-.2f, .3f, -.9f), rgb(4.6f, 5.1f, 5.7f), .5f, .03f, 0},
               {V3(3.3f, .4f, 1.4f), V3(.1f, 0, .35f), V3(-.2f, 1.6f, 0), rgb(2.6f, 3.4f, 4.6f), .2f, .05f, 0},
               {V3(1.6f, -3.0f, .9f), V3(1.7f, .5f, 0), V3(-.1f, .2f, .5f), rgb(7.f, 2.3f, .42f), .6f, .05f, 0},
               {V3(-3.2f, -.8f, 1.2f), V3(0, .2f, .5f), V3(0, 1.2f, 0), rgb(.8f, 1.1f, 1.6f), .3f, .05f, 0},
               {V3(-.6f, 1.6f, 5.f), V3(2.6f, .9f, 0), V3(-.3f, .8f, 0), rgb(.7f, .78f, .9f), .8f, .25f, 0}};
}
static Scene makeScene(const std::string& n, float cell) { Scene S; if (n == "hero") hero(S, cell); else if (n == "home") homeScene(S, cell); else tileScene(S, cell); return S; }
