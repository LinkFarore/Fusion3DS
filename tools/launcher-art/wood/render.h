// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

// Ray caster shared by the three pictures of the "Wood" theme: distance fields, one warm area light with
// soft shadows, sky light with occlusion and one bounce. Part of the generator, see make.py.
#pragma once
#include "timber.h"

struct Light {
    V3 c, u, v, col;  // centre, half axes, radiant exitance * area is folded into col
};
struct Scene {
    int W = 0, H = 0;
    float zmax = 1, zmin = -4;
    V3 cam{0, 0, 170};
    float width = 80;   // cm across the picture at z = 0
    Light key;
    V3 sky{.5f, .5f, .5f}, skydir{0, 0, 1};
    float skyk = .5f;   // how much of the sky light comes from skydir
    float aodist = 12, stepk = .9f, neps = .012f, bump = 1;
    bool thrift = false;  // sky rays, which are dear, for every other sample only
    Finish fin;
    virtual ~Scene() {}
    virtual float map(V3 p, int& id) const = 0;
    virtual const Board& board(int id, V3 p) const = 0;
    virtual V3 mean(int id) const = 0;                                 // colour for bounced light
    virtual V3 glow(V3, V3, int) const { return {}; }                  // light from hidden lamps
    virtual V3 shine(V3) const { return {}; }                          // what else the finish mirrors
    virtual void touch(V3, V3, int, Wood&) const {}                    // dirt, glue lines, burnt edges
    virtual bool alpha() const { return false; }

    V3 skyc(V3 d) const { return sky * mix(1.f, 2 * clamp(dot(d, skydir)) , skyk); }
    // true when something was hit
    bool march(V3 o, V3 d, float t0, float t1, float& t, int& id) const {
        t = t0;
        for (int i = 0; i < 160; i++) {
            V3 p = o + d * t;
            if ((d.z > 0 && p.z > zmax) || p.z < zmin) return false;
            float m = map(p, id);
            if (m < .0012f + .00001f * t) return true;
            t += m * stepk;
            if (t > t1) return false;
        }
        return true;
    }
    V3 normal(V3 p) const {
        int id;
        const float e = neps;
        const V3 a{1, -1, -1}, b{-1, -1, 1}, c{-1, 1, -1}, d{1, 1, 1};
        return norm(a * map(p + a * e, id) + b * map(p + b * e, id) + c * map(p + c * e, id) +
                    d * map(p + d * e, id));
    }
    // light at a surface point without its fine structure, for bounces
    V3 rough_light(V3 p, V3 n, int id, Rng& R) const {
        V3 L = key.c + key.u * (2 * R() - 1) + key.v * (2 * R() - 1) - p;
        float d2 = dot(L, L), dl = std::sqrt(d2);
        L = L * (1 / dl);
        V3 E = skyc(n) * .45f + glow(p, n, id);
        float c = dot(n, L);
        if (c > 0) {
            float t;
            int k;
            if (!march(p + n * .03f, L, .02f, dl, t, k)) {
                V3 ln = norm(cross(key.u, key.v));
                E = E + key.col * (c * std::fabs(dot(ln, L)) / d2 * (1 / 3.14159f));
            }
        }
        return mean(id) * E;
    }
    // rgb and coverage; sw: weight of the sky light, 0 leaves out its rays
    void sample(float px, float py, Rng& R, float su, float sv, float sa, float sb, float sw, float* out) const {
        float k = width / W;
        V3 g{(px - W * .5f) * k, (H * .5f - py) * k, 0};
        V3 d = norm(g - cam);
        float t0 = (zmax - cam.z) / d.z, t;
        int id = 0;
        if (!march(cam, d, t0, 1e4f, t, id)) return;
        V3 p = cam + d * t, n = normal(p), v = d * -1.f;
        if (dot(n, v) < 0) n = norm(n - v * (1.02f * dot(n, v)));
        const Board& B = board(id, p);
        V3 t1 = norm(std::fabs(n.x) < .7f ? cross(cross(n, V3{1, 0, 0}), n) : cross(cross(n, V3{0, 1, 0}), n));
        V3 t2 = cross(n, t1);
        float hx, hy;
        Wood w = B.at(p, n, t1, t2, hx, hy);
        touch(p, n, id, w);
        V3 nb = norm(n - (t1 * hx + t2 * hy) * bump);
        V3 c{};
        // key light
        V3 lp = key.c + key.u * (2 * su - 1) + key.v * (2 * sv - 1), L = lp - p;
        float d2 = dot(L, L), dl = std::sqrt(d2);
        L = L * (1 / dl);
        if (dot(n, L) > 0) {
            float ts;
            int k2;
            if (!march(p + n * .012f, L, .01f, dl, ts, k2)) {
                V3 ln = norm(cross(key.u, key.v));
                c = c + brdf(w, fin, n, nb, L, v) * key.col * (std::fabs(dot(ln, L)) / d2);
            }
        }
        // sky and bounce
        if (sw > 0) {
            float ph = 6.28318f * sa, r = std::sqrt(sb), z = std::sqrt(std::max(0.f, 1 - sb));
            V3 h = norm(t1 * (r * std::cos(ph)) + t2 * (r * std::sin(ph)) + n * z);
            float ta;
            int k2 = 0;
            V3 in;
            if (march(p + n * .012f, h, .01f, aodist, ta, k2)) {
                V3 q = p + h * ta;
                in = rough_light(q, normal(q), k2, R);
            } else in = skyc(h);
            // the finish reflects a little of it
            c = c + (w.alb * in + in * (fres(std::max(dot(n, v), .35f)) * .8f * w.gloss)) * sw;
        }
        c = c + w.alb * glow(p, n, id);
        c = c + shine(nb * (2 * dot(nb, v)) - v) * (fres(std::max(dot(nb, v), .35f)) * w.gloss);
        out[0] += c.x;
        out[1] += c.y;
        out[2] += c.z;
        out[3] += 1;
    }
};

// The part X0, Y0, CW, CH of the picture; spp = a * a samples a pixel; writes linear float RGBA
static void render(const Scene& S, int a, const char* path, int X0, int Y0, int CW, int CH) {
    std::vector<float> img((size_t)CW * CH * 4);
    int spp = a * a, done = 0;
#pragma omp parallel for schedule(dynamic, 8)
    for (int y = Y0; y < Y0 + CH; y++) {
        std::vector<int> pa(spp), pb(spp);
        for (int x = X0; x < X0 + CW; x++) {
            Rng R((uint32_t)(y * 8191 + x) * 31u + 7);
            for (int i = 0; i < spp; i++) pa[i] = pb[i] = i;
            for (int i = spp - 1; i > 0; i--) {
                std::swap(pa[i], pa[(int)(R() * (i + 1))]);
                std::swap(pb[i], pb[(int)(R() * (i + 1))]);
            }
            float s[4] = {};
            for (int i = 0; i < spp; i++) {
                // tent filter of one pixel radius
                auto tent = [](float u) { return u < .5f ? std::sqrt(2 * u) - 1 : 1 - std::sqrt(2 - 2 * u); };
                float fx = tent((i % a + R()) / a) * .85f, fy = tent((i / a + R()) / a) * .85f;
                float o[4] = {};
                S.sample(x + .5f + fx, y + .5f + fy, R, (pa[i] % a + R()) / a, (pa[i] / a + R()) / a,
                         (pb[i] % a + R()) / a, (pb[i] / a + R()) / a, S.thrift ? (i + i / a) % 2 * 2.f : 1.f, o);
                // tame single bright samples
                float m = std::max(o[0], std::max(o[1], o[2]));
                float w = m > 4 ? 4 / m : 1;
                for (int c = 0; c < 3; c++) s[c] += o[c] * w;
                s[3] += o[3];
            }
            for (int c = 0; c < 4; c++) img[((size_t)(y - Y0) * CW + x - X0) * 4 + c] = s[c] / spp;
        }
#pragma omp critical
        if (++done % (CH / 10) == 0) std::fprintf(stderr, "%d%% ", done * 100 / CH), std::fflush(stderr);
    }
    std::fprintf(stderr, "\n");
    FILE* f = std::fopen(path, "wb");
    std::fwrite(img.data(), 4, img.size(), f);
    std::fclose(f);
}
