// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

// The two scenes: camera, light, sky, ribbons, land. Plants and glass are placed in aero.cpp.
#pragma once
#include "sky.h"

struct Scene {
    bool details;
    float tanx, shift; // half width of the view in the tangent plane, vertical lens shift (horizon)
    V cam;
    float focus, aperture;
    Sky sky;
    V sun, sunE; // direction to the sun for the land, irradiance
    float water;
    float hazeD;
    V haze;
    std::function<float(float, float)> h;
    // stereographic view, centred on the horizon: balls stay round everywhere in the picture and the horizon straight
    static V dir(float X, float Y) { return norm(V(X, Y, 1 - (X * X + Y * Y) * .25f)); }
    V normal(float x, float z) const {
        float e = .004f + .002f * std::fabs(z);
        return norm(V(h(x - e, z) - h(x + e, z), 2 * e, h(x, z - e) - h(x, z + e)));
    }
};
inline float bump(float x, float z, float cx, float cz, float wx, float wz) {
    float a = (x - cx) / wx, b = (z - cz) / wz;
    return std::exp(-(a * a + b * b));
}

inline Scene makeScene(bool details, int W, bool cache, const std::string& tmp) {
    Scene s;
    s.details = details;
    Sky& k = s.sky;
    if (details) {
        s.tanx = .5543f;
        s.shift = .105f;
        s.cam = V(0, .215f, 0);
        s.focus = 1.0f;
        s.aperture = .0021f;
        s.sun = norm(V(-.30f, .62f, .55f));
        s.sunE = V(5.6f, 5.2f, 4.3f);
        s.water = -.74f;
        s.hazeD = 230;
        s.haze = V(.30f, .72f, .95f);
        s.h = [](float x, float z) {
            float r = std::sqrt(x * x + z * z);
            float y = .050f * gnoise(V(x * 1.1f, 0, z * .8f + 5)) + .020f * gnoise(V(x * 2.7f, 3, z * 2.1f));
            y += .13f * sstep(.20f, 1.2f, std::fabs(x + .12f)) * std::exp(-std::max(0.f, z) * .35f); // the meadow rises at both sides
            y -= 1.30f * sstep(1.45f, 8.f, z + .20f * std::fabs(x) + .55f * std::sin(x * 1.5f + .6f));
            y += 5.6f * bump(x, z, -36, 60, 21, 15) + 3.0f * bump(x, z, -13, 76, 13, 11) + 6.4f * bump(x, z, 43, 70, 20, 16) + 2.6f * bump(x, z, 18, 84, 15, 9);
            y += 10.f * bump(x, z, -74, 118, 36, 20) + 9.5f * bump(x, z, 82, 132, 44, 22) + 4.0f * bump(x, z, 8, 150, 60, 14);
            y += 1.05f * bump(x, z, -10.5f, 17, 5.2f, 5) + 1.25f * bump(x, z, 13.5f, 21, 6, 6);
            y += sstep(20, 45, r) * .35f * gnoise(V(x * .09f, 3, z * .09f));
            return y;
        };
        k.grad = {{0, V(.60f, .90f, .97f)}, {.07f, V(.30f, .74f, .95f)}, {.16f, V(.055f, .42f, .88f)}, {.28f, V(.010f, .20f, .68f)}, {.42f, V(.003f, .085f, .46f)}, {1.01f, V(.004f, .06f, .34f)}};
        k.x0 = -.95f, k.x1 = .95f, k.y0 = -.10f, k.y1 = .72f;
        k.sunDir = norm(V(-.150f, .365f, 1));
        k.glowCol = V(1.0f, .98f, .86f);
    } else {
        s.tanx = .5543f;
        s.shift = .172f;
        s.cam = V(0, .62f, 0);
        s.focus = 6;
        s.aperture = .004f;
        s.sun = norm(V(-.50f, .60f, .40f));
        s.sunE = V(5.4f, 5.1f, 4.3f);
        s.water = 0;
        s.hazeD = 230;
        s.haze = V(.32f, .73f, .95f);
        s.h = [](float x, float z) {
            float y = -.55f + .06f * gnoise(V(x * .35f, 1, z * .35f));
            y += 1.02f * bump(x, z, -3.4f, 3.7f, 2.4f, 2.3f) + .92f * bump(x, z, 4.0f, 4.6f, 1.9f, 2.0f); // near banks at both sides
            y += 4.3f * bump(x, z, -23, 34, 11, 9) + 2.3f * bump(x, z, -9, 45, 9, 6) + 5.0f * bump(x, z, 26, 40, 11, 9) + 2.2f * bump(x, z, 11, 52, 10, 6);
            y += 9.f * bump(x, z, -46, 82, 22, 14) + 8.0f * bump(x, z, 52, 94, 28, 15) + 4.6f * bump(x, z, -4, 104, 26, 12);
            y += sstep(14, 30, z) * .22f * gnoise(V(x * .12f, 3, z * .12f));
            return y;
        };
        k.grad = {{0, V(.66f, .92f, .97f)}, {.08f, V(.38f, .79f, .95f)}, {.20f, V(.08f, .48f, .90f)}, {.36f, V(.012f, .23f, .71f)}, {.52f, V(.003f, .10f, .49f)}, {1.01f, V(.004f, .06f, .34f)}};
        k.x0 = -.90f, k.x1 = .90f, k.y0 = -.10f, k.y1 = .72f;
        k.sunDir = norm(V(-.43f, .565f, 1));
        k.glowCol = V(.9f, .95f, .90f);
        k.glow = .8f;
    }
    k.cloudSun = V(1.05f, 1.02f, .97f);
    k.cloudTop = V(.36f, .47f, .58f);
    k.cloudLow = V(.20f, .36f, .54f);
    std::string f = tmp + "/sky-" + (details ? "details" : "home") + "-" + std::to_string(W);
    if (cache && k.plane.load(f + "-p.bin") && k.dome.load(f + "-d.bin") && k.rib.load(f + "-r.bin")) return s;
    V L = norm(V(-.55f, .75f, -.45f)); // the clouds are lit from the front, so that they are white and round
    int res = W >= 2000 ? 512 : 288;
    k.shapes.resize(4);
    k.shapes[0].bake(3, res, .50f, .46f, L, 8, .42f, k.sigma);
    k.shapes[1].bake(11, res, .36f, .40f, L, 10, .62f, k.sigma);
    k.shapes[2].bake(23, res, .62f, .55f, L, 6, .5f, k.sigma);
    k.shapes[3].bake(31, res, .24f, .34f, L, 13, .35f, k.sigma);
    if (details) {
        k.clouds = {
            {3, .10f, .030f, .50f, 60, false, 1, .45f}, {1, -.24f, .036f, .34f, 55, true, 1, .38f}, {1, .62f, .045f, .46f, 50, false, 1, .28f},
            {0, -.50f, .060f, .50f, 40, false, 1, .12f}, {2, .40f, .070f, .33f, 36, false, 1, .12f}, {3, -.05f, .150f, .22f, 34, true, .85f, .2f},
            // behind and beside the viewer: only seen in reflections
            {0, 1.6f, .15f, 1.2f, 30, true, 1, .1f}, {2, -1.8f, .2f, 1.3f, 30, false, 1, .1f},
        };
        k.ribbons = {
            {{V(-1.05f, .03f, .10f), V(-.62f, .13f, .16f), V(-.28f, .245f, .20f), V(.06f, .215f, .19f), V(.38f, .30f, .22f), V(.70f, .52f, .24f), V(1.05f, .60f, .20f)}, .4f, .62f, 2.6f, .50f, 2.2f, V(.60f, 1.0f, .95f), V(.10f, .78f, 1.0f), 1},
            {{V(-1.0f, .34f, .10f), V(-.60f, .25f, .13f), V(-.22f, .13f, .13f), V(.12f, .165f, .15f), V(.48f, .14f, .15f), V(1.0f, .28f, .14f)}, 2.2f, .8f, 3.1f, .34f, 2.6f, V(.78f, 1.0f, .50f), V(.12f, .95f, .48f), 2},
            {{V(-1.0f, -.02f, .10f), V(-.50f, .09f, .15f), V(-.05f, .19f, .19f), V(.30f, .225f, .21f), V(.62f, .40f, .25f), V(.95f, .72f, .22f)}, 1.4f, 1.0f, 3.4f, .30f, 1.8f, V(.95f, 1.0f, .90f), V(.20f, .85f, 1.0f), 3},
        };
    } else {
        k.clouds = {
            {3, -.12f, .012f, .46f, 70, true, 1, .5f}, {1, .30f, .020f, .36f, 60, false, 1, .42f}, {0, -.47f, .030f, .40f, 50, false, 1, .25f}, {2, .53f, .036f, .28f, 46, true, 1, .22f},
            {0, 1.6f, .15f, 1.2f, 30, true, 1, .1f}, {2, -1.8f, .2f, 1.3f, 30, false, 1, .1f},
        };
        k.ribbons = {
            {{V(-1.0f, .30f, .16f), V(-.60f, .22f, .20f), V(-.24f, .27f, .22f), V(.14f, .22f, .22f), V(.50f, .30f, .24f), V(1.0f, .44f, .22f)}, .3f, .75f, 2.7f, .30f, 2.0f, V(.55f, 1.0f, .95f), V(.12f, .72f, 1.0f), 5},
            {{V(-1.0f, .10f, .10f), V(-.55f, .16f, .13f), V(-.15f, .14f, .14f), V(.25f, .11f, .15f), V(.60f, .17f, .16f), V(1.0f, .15f, .12f)}, 2.4f, .9f, 3.0f, .22f, 2.4f, V(.62f, 1.0f, .70f), V(.08f, .85f, .85f), 6},
            {{V(-1.0f, .50f, .12f), V(-.50f, .42f, .16f), V(-.05f, .46f, .18f), V(.40f, .40f, .18f), V(1.0f, .58f, .16f)}, 1.2f, .8f, 2.9f, .20f, 1.8f, V(.50f, .95f, 1.0f), V(.10f, .55f, 1.0f), 7},
        };
    }
    float ppu = W / (2 * s.tanx);
    k.make(ppu);
    k.splat(ppu);
    if (cache) k.plane.save(f + "-p.bin"), k.dome.save(f + "-d.bin"), k.rib.save(f + "-r.bin");
    return s;
}
