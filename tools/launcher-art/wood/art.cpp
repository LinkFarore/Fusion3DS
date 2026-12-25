// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

// The scenes of the "Wood" theme. ./art <home|details|tile> <width> <samples per side> <out.raw> [x y w h]
#include <cstring>
#include <omp.h>

#include "details.h"
#include "render.h"

// ---------------------------------------------------------------- home: oiled walnut planks
struct Home : Scene {
    struct Plank {
        float x0, x1, y0, y1, z;
        V3 tilt;
        Board b;
    };
    std::vector<Plank> pl;
    struct Inlay {  // key: a bow tie of maple across a joint, else a round plug of end grain
        float x, y, z;
        bool key;
        Board b;
    };
    std::vector<Inlay> in;
    std::vector<std::vector<int>> rows;
    std::vector<float> ry;
    float gap = .055f, rad = .17f;

    Home(int w) {
        W = w;
        H = w * 9 / 16;
        width = 80;
        cam = {0, 0, 150};
        zmax = .3f;
        zmin = -1.6f;
        key.c = {-56, 57, 48};
        key.u = V3{15, 13, 0};
        key.v = norm(cross(key.u, norm(key.c * -1.f))) * 13;
        key.col = V3{1.f, .86f, .68f} * 25500.f;
        sky = V3{.30f, .27f, .25f} * .85f;
        skydir = norm({-.5f, .6f, .6f});
        skyk = .7f;
        aodist = 6;
        Rng R(11);
        const float ys[] = {-30, -20.6f, -10.6f, -1.4f, 9.2f, 20.3f, 30};
        const float cut[][2] = {{-14, 99}, {21, 99}, {-23, 99}, {99, 99}, {24.5f, 99}, {-27, 99}};
        int n = 0;
        for (int r = 0; r < 6; r++) {
            rows.emplace_back();
            float x = -60;
            for (int k = 0; k < 2 && x < 60; k++) {
                Plank p;
                p.x0 = x;
                p.x1 = std::min(cut[r][k], 60.f);
                p.y0 = ys[r];
                p.y1 = ys[r + 1];
                p.z = .05f * (R() - .5f);
                p.tilt = {.004f * (R() - .5f), .008f * (R() - .5f), 0};
                Species s = WALNUT;
                s.ring *= .8f + .6f * R();
                float mid = (p.y0 + p.y1) / 2;
                p.b.place({p.x0, mid, 0}, 0.f + .02f * (R() - .5f), (R() < .5f ? -1 : 1) * (.012f + .03f * R()),
                          2.2f + 4.5f * R(), 5 * (R() - .5f), 100 + n * 7, s);
                p.b.tint = .10f + .34f * (R() - .5f);
                rows.back().push_back(n++);
                pl.push_back(p);
                x = p.x1;
            }
        }
        for (float y : ys) ry.push_back(y);
        pl[7].b.knot({6, 15.9f, 0}, .75f, .2f);
        pl[6].b.knot({-31, 1.9f, 0}, .5f, .1f);
        pl[5].b.knot({29, -5.0f, 0}, .95f, .8f);
        pl[2].b.knot({-9, -13.6f, 0}, .45f, .1f);
        pl[1].b.knot({24, -23.2f, 0}, .6f, .3f);
        auto inlay = [&](float x, float y, bool key) {
            Inlay i;
            i.x = x, i.y = y, i.z = -9, i.key = key;
            for (const Plank& q : pl)
                if (x > q.x0 && x < q.x1 && y > q.y0 - .5f && y < q.y1 + .5f)
                    i.z = std::max(i.z, q.z + q.tilt.x * (x - (q.x0 + q.x1) / 2) + q.tilt.y * (y - (q.y0 + q.y1) / 2) + .025f);
            if (key) i.b.place({x, y, 0}, 1.5708f, .03f, 4, 1, 900 + (int)in.size(), CHERRY), i.b.tint = -.1f;
            else i.b.place({x, y, 0}, .4f, 60, 1.5f, .5f, 950 + (int)in.size(), DARKWALNUT), i.b.tint = .5f;
            in.push_back(i);
        };
        inlay(14.4f, 20.3f, true);
        for (int r = 0; r < 6; r++) {
            float x = cut[r][0], a = ys[r], b = ys[r + 1];
            if (x > 50) continue;
            for (float s : {-1.f, 1.f})
                for (float y : {a + 2.1f, b - 2.1f})
                    if (std::fabs(y) < 21.5f) inlay(x + s * 2.1f, y, false);
        }
    }
    static float keyd(const Inlay& i, V3 p) {
        float x = std::fabs(p.x - i.x), y = std::fabs(p.y - i.y);
        if (!i.key) return std::sqrt(x * x + y * y) - .52f;
        return std::max((x - .62f - .29f * y) * .960f, y - 1.95f);
    }
    float plank(const Plank& p, V3 q) const {
        float cx = (p.x0 + p.x1) / 2, cy = (p.y0 + p.y1) / 2, hx = (p.x1 - p.x0) / 2 - gap, hy = (p.y1 - p.y0) / 2 - gap;
        float dx = std::fabs(q.x - cx) - hx + rad, dy = std::fabs(q.y - cy) - hy + rad;
        float dz = q.z - p.z - p.tilt.x * (q.x - cx) - p.tilt.y * (q.y - cy) + rad;
        // hand planed: the edges are not quite straight
        float w = .018f * gn(q.x * .25f, q.y * .25f, cy, 5);
        dx += w;
        dy += w;
        float mx = std::max(dx, 0.f), my = std::max(dy, 0.f), mz = std::max(dz, 0.f);
        return std::sqrt(mx * mx + my * my + mz * mz) + std::min(std::max(dx, std::max(dy, dz)), 0.f) - rad;
    }
    float map(V3 p, int& id) const override {
        float d = p.z + 1.5f;
        id = -1;
        for (size_t r = 0; r < rows.size(); r++) {
            if (p.y < ry[r] - .6f || p.y > ry[r + 1] + .6f) continue;
            for (int k : rows[r]) {
                if (p.x < pl[k].x0 - .6f || p.x > pl[k].x1 + .6f) continue;
                float e = plank(pl[k], p);
                if (e < d) d = e, id = k;
            }
        }
        for (size_t k = 0; k < in.size(); k++) {
            const Inlay& i = in[k];
            if (std::fabs(p.x - i.x) > 3.5f || std::fabs(p.y - i.y) > 3.5f) continue;
            const float r = .05f;
            float a = keyd(i, p) + r, b = p.z - i.z + r;
            float e = std::sqrt(std::max(a, 0.f) * std::max(a, 0.f) + std::max(b, 0.f) * std::max(b, 0.f)) + std::min(std::max(a, b), 0.f) - r;
            if (e < d) d = e, id = 100 + (int)k;
        }
        return d;
    }
    const Board& board(int id, V3) const override { return id >= 100 ? in[id - 100].b : pl[std::max(id, 0)].b; }
    V3 mean(int id) const override { return id < 0 ? V3{.01f, .008f, .006f} : V3{.17f, .085f, .045f}; }
    void touch(V3 p, V3, int id, Wood& w) const override {
        for (const Inlay& i : in) {  // glue line
            float d = std::fabs(keyd(i, p));
            if (d < .1f) w.alb = w.alb * mix(.35f, 1.f, sstep(.01f, .08f, d));
        }
        if (id < 0) w.alb = w.alb * .1f, w.gloss = 0;
        float k = sstep(-.05f, -.45f, p.z);  // old oil and dust in the joints
        w.alb = w.alb * (1 - .75f * k);
        w.gloss *= 1 - k;
    }
};

// ---------------------------------------------------------------- tile: a chunky frame, mitred corners
struct Tile : Scene {
    Board b[4], floor;
    float ho = 5.5f, ro = 1.875f, hi = 4.10f, ri = .78f, top = 1.5f, bed = .62f;

    Tile(int w) {
        W = H = w;
        width = 12;  // 576 px = 12 cm
        cam = {0, 0, 900};
        zmax = 1.8f;
        zmin = 0;
        key.c = {-66, 80, 66};
        key.u = V3{24, 20, 0};
        key.v = norm(cross(key.u, norm(key.c * -1.f))) * 16;
        key.col = V3{1.f, .91f, .79f} * 37000.f;
        sky = V3{.30f, .28f, .27f} * .95f;
        skydir = norm({-.4f, .6f, .7f});
        skyk = .6f;
        aodist = 5;
        stepk = .7f;
        fin.beta = .22f, fin.alpha = .20f, fin.coat = 2.2f;
        for (int i = 0; i < 4; i++) {  // top, left, bottom, right
            Species s = CHERRY;
            s.light = rgb(238, 176, 117);
            s.dark = rgb(158, 86, 46);
            s.ring = .27f, s.contrast = .64f, s.sharp = 1.6f, s.streak = .14f, s.curl = .13f, s.fleck = .25f, s.pore = .10f, s.porer = .06f, s.ringporous = .8f;
            s.sheen = .7f;
            const float a[4] = {0, 1.5708f, 0, 1.5708f}, t[4] = {.045f, -.05f, .04f, .05f}, D[4] = {2.6f, 3.4f, 3.0f, 2.4f};
            const V3 c[4] = {{0, 4.8f, 1.5f}, {-4.8f, 0, 1.5f}, {0, -4.8f, 1.5f}, {4.8f, 0, 1.5f}};
            b[i].place(c[i], a[i] + .02f, t[i], D[i], i & 1 ? 3.6f : -3.4f, 1200 + i * 11, s);
            b[i].tint = -.02f + .05f * (i & 1);
            b[i].wob = .5f;
        }
        floor.place({0, 0, 0}, 0, .02f, 4, 0, 1300, DARKWALNUT);
        floor.tint = .4f;
    }
    static float rbox(V3 p, float h, float r) {
        float x = std::fabs(p.x) - h + r, y = std::fabs(p.y) - h + r;
        float X = std::max(x, 0.f), Y = std::max(y, 0.f);
        return std::sqrt(X * X + Y * Y) + std::min(std::max(x, y), 0.f) - r;
    }
    float map(V3 p, int& id) const override {
        float a = -rbox(p, ho, ro), c = rbox(p, hi, ri);  // distance to the outer and to the inner edge
        float h = top;
        const float R = .70f, C = .30f;
        if (a < R) h -= (R - std::sqrt(std::max(0.f, R * R - (R - a) * (R - a)))) * .95f;  // round over
        // a slightly hollowed face, then a chamfer down into the recess
        float m = clamp((a - R) / 1.0f);
        h -= .05f * m * m * (3 - 2 * m);
        h -= 1.1f * std::max(0.f, C - c) * (c < C ? 1.f : 0.f);
        float d = std::max((p.z - h) * .72f, std::max(-a, -c));
        id = std::fabs(p.x) > std::fabs(p.y) ? (p.x < 0 ? 1 : 3) : (p.y > 0 ? 0 : 2);
        float f = std::max(p.z - bed, -a);
        if (f < d) d = f, id = 4;
        return d;
    }
    const Board& board(int id, V3) const override { return id == 4 ? floor : b[id]; }
    V3 mean(int id) const override { return id == 4 ? V3{.03f, .015f, .01f} : V3{.5f, .28f, .15f}; }
    // a band of windows up and to the left: a line of light along the round edges
    V3 shine(V3 r) const override {
        float a = (.78f * r.y - .62f * r.x) / (std::sqrt(r.x * r.x + r.y * r.y) + 1e-4f);
        float k = sstep(.10f, .32f, r.z) * (1 - sstep(.55f, .80f, r.z)) * sstep(.30f, .62f, a);
        return V3{1.f, .93f, .80f} * (4.8f * k);
    }
    void touch(V3 p, V3, int id, Wood& w) const override {
        if (id == 4) {
            w.gloss *= .25f;
            return;
        }
        float e = std::fabs(std::fabs(p.x) - std::fabs(p.y)) * .7071f;  // the mitre
        w.alb = w.alb * mix(.45f, 1.f, sstep(.012f, .06f, e));
    }
};

int main(int argc, char** argv) {
    if (argc < 5) return 1;
    int w = std::atoi(argv[2]), a = std::atoi(argv[3]);
    if (!std::getenv("OMP_NUM_THREADS")) omp_set_num_threads(2);
    Scene* s = nullptr;
    if (!std::strcmp(argv[1], "home")) s = new Home(w);
    if (!std::strcmp(argv[1], "details")) s = new Details(w);
    if (!std::strcmp(argv[1], "tile")) s = new Tile(w);
    if (!s) return 1;
    int c[4] = {0, 0, s->W, s->H};
    for (int i = 0; i < 4 && argc > 8; i++) c[i] = std::atoi(argv[5 + i]);
    render(*s, a, argv[4], c[0], c[1], c[2], c[3]);
}
