// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

// Sky: gradient, baked and lit cumulus clouds, ribbons of light. Result: a high resolution window around
// the view ("plane", tangent plane coordinates dir.xy/dir.z) and a coarse dome for all other directions.
#pragma once
#include "base.h"

struct CloudShape {
    int nx, ny, nz;
    float hy, hz; // size in units of the width
    std::vector<float> d, tau, up;
    float* D(int x, int y, int z) { return &d[(size_t(z) * ny + y) * nx + x]; }
    static float tri(const std::vector<float>& g, int nx, int ny, int nz, float x, float y, float z) {
        x -= .5f, y -= .5f, z -= .5f;
        if (x < 0 || y < 0 || z < 0 || x >= nx - 1 || y >= ny - 1 || z >= nz - 1) return 0;
        int X = int(x), Y = int(y), Z = int(z);
        x -= X, y -= Y, z -= Z;
        const float* q = &g[(size_t(Z) * ny + Y) * nx + X];
        size_t sy = nx, sz = size_t(nx) * ny;
        float a = mixf(mixf(q[0], q[1], x), mixf(q[sy], q[sy + 1], x), y);
        q += sz;
        float b = mixf(mixf(q[0], q[1], x), mixf(q[sy], q[sy + 1], x), y);
        return mixf(a, b, z);
    }
    // a heap of balls with smaller balls on them (cauliflower), flat base, eroded with cellular noise
    void bake(int seed, int res, float Hy, float Hz, V L, int lobes, float peak, float sigma) {
        Rng r(seed, 77);
        hy = Hy, hz = Hz;
        nx = res, ny = int(res * hy), nz = int(res * hz);
        d.assign(size_t(nx) * ny * nz, 9.f);
        struct S {
            V c;
            float r;
        };
        std::vector<S> s;
        for (int i = 0; i < lobes; i++) {
            float u = (i + .5f + r.r(-.35f, .35f)) / lobes, e = std::pow(std::max(0.f, 1 - std::pow(std::fabs(u - peak) / (u < peak ? peak : 1 - peak), 1.7f)), .8f);
            float R = mixf(.045f, .30f * hy, e) * r.r(.8f, 1.15f), top = mixf(.05f, hy * .60f, e) * r.r(.75f, 1.1f);
            float x = mixf(.11f, .89f, u);
            for (float y = .02f; y < top + .01f; y += R * .75f)
                s.push_back({V(x + r.r(-.3f, .3f) * R, y, hz * (.5f + r.r(-.16f, .16f))), R * mixf(1.f, .72f, y / std::max(top, .01f))});
        }
        size_t a = 0;
        for (int lv = 0; lv < 3; lv++) {
            size_t b = s.size();
            for (size_t i = a; i < b; i++)
                for (int k = 0; k < (lv == 0 ? 9 : lv == 1 ? 6 : 4); k++) {
                    V n = norm(V(r.g(), r.g() * .9f + .35f, r.g()));
                    float q = s[i].r * r.r(.34f, .58f);
                    s.push_back({s[i].c + n * V(s[i].r * r.r(.72f, .95f)), q});
                }
            a = b;
        }
        float vx = 1.f / nx;
        for (auto& q : s) {
            float R = q.r + .06f;
            int x0 = std::max(0, int((q.c.x - R) * nx)), x1 = std::min(nx - 1, int((q.c.x + R) * nx));
            int y0 = std::max(0, int((q.c.y - R) * nx)), y1 = std::min(ny - 1, int((q.c.y + R) * nx));
            int z0 = std::max(0, int((q.c.z - R) * nx)), z1 = std::min(nz - 1, int((q.c.z + R) * nx));
            for (int z = z0; z <= z1; z++)
                for (int y = y0; y <= y1; y++)
                    for (int x = x0; x <= x1; x++) {
                        V p((x + .5f) * vx, (y + .5f) * vx, (z + .5f) * vx);
                        float& f = *D(x, y, z);
                        f = std::min(f, len(p - q.c) - q.r);
                    }
        }
        V off(seed * 17.3f, seed * 5.1f, seed * 9.7f);
        parallel(nz, [&](int z) {
            for (int y = 0; y < ny; y++)
                for (int x = 0; x < nx; x++) {
                    float& f = *D(x, y, z);
                    if (f > .035f) {
                        f = 0;
                        continue;
                    }
                    V p((x + .5f) * vx, (y + .5f) * vx, (z + .5f) * vx);
                    float yb = p.y - .045f, n = 0;
                    if (f > -.06f || yb < .06f) {
                        V w = p + V(gnoise(p * V(9) + off), gnoise(p * V(9) + off + V(31)), gnoise(p * V(9) + off + V(57))) * V(.018f);
                        n = (1 - worley(w * V(15) + off)) * .55f + (1 - worley(w * V(33) + off)) * .29f + (1 - worley(w * V(71) + off)) * .16f;
                    } else n = .5f;
                    float g = -f + (n - .60f) * .085f, soft = .010f + .02f * sstep(.12f, .0f, yb);
                    float v = clampf(g / soft);
                    v *= sstep(-.012f, .03f, yb + (n - .5f) * .05f);
                    float ex = std::min({p.x, 1 - p.x, p.z, hz - p.z, hy - p.y});
                    f = v * sstep(0.f, .03f, ex);
                }
        });
        crumbs();
        light(L, sigma);
    }
    // keep only what hangs together with the largest ball: no crumbs in the air
    void crumbs() {
        std::vector<uint8_t> in(d.size());
        std::vector<u32> st;
        for (int x = nx / 4; x < nx * 3 / 4; x++) {
            size_t i = (size_t(nz / 2) * ny + int(.085f * nx)) * nx + x; // a row just above the base
            if (d[i] > .5f && !in[i]) in[i] = 1, st.push_back(u32(i));
        }
        const long o[6] = {1, -1, nx, -nx, long(nx) * ny, -long(nx) * ny};
        while (!st.empty()) {
            long i = st.back();
            st.pop_back();
            for (long k : o) {
                long j = i + k;
                if (j >= 0 && j < long(d.size()) && !in[j] && d[j] > .01f) in[j] = 1, st.push_back(u32(j));
            }
        }
        for (size_t i = 0; i < d.size(); i++)
            if (!in[i]) d[i] = 0;
    }
    void light(V L, float sigma) {
        int hx = nx / 2, hy2 = ny / 2, hz2 = nz / 2;
        tau.assign(size_t(hx) * hy2 * hz2, 0);
        up = tau;
        parallel(hz2, [&](int z) {
            for (int y = 0; y < hy2; y++)
                for (int x = 0; x < hx; x++) {
                    V p(x * 2 + 1.f, y * 2 + 1.f, z * 2 + 1.f);
                    float st = 2.2f, s = 0, q = 0;
                    for (float t = st * .7f; t < nx && s < 30; t += st, st *= 1.03f) {
                        V c = p + L * V(t);
                        if (c.x < 0 || c.y < 0 || c.z < 0 || c.x > nx || c.y > ny || c.z > nz) break;
                        s += st * tri(d, nx, ny, nz, c.x, c.y, c.z);
                    }
                    for (float t = 2; p.y + t < ny; t += 4) q += 4 * tri(d, nx, ny, nz, p.x, p.y + t, p.z);
                    size_t i = (size_t(z) * hy2 + y) * hx + x;
                    tau[i] = s / nx * sigma;
                    up[i] = q / nx * sigma;
                }
        });
    }
};
struct Cloud {
    int shape;
    float X, Y, W, Z; // tangent plane position of the middle of the base, width there, distance
    bool flip;
    float alpha = 1, haze = 0;
};

// one ribbon of light: a sheet along a curve that turns around its axis, so that it folds over itself in
// the projection. It is splatted point by point: folds become bright lines by themselves.
struct Ribbon {
    std::vector<V> c; // control points in the tangent plane, z = half width
    float turn0, turns, curl, bright, sharp;
    V colA, colB;
    int seed;
};

struct Sky {
    // gradient stops
    std::vector<std::pair<float, V>> grad;
    V sunDir, glowCol;
    float glow = 1;
    std::vector<CloudShape> shapes;
    std::vector<Cloud> clouds;
    std::vector<Ribbon> ribbons;
    V cloudSun, cloudTop, cloudLow;
    float sigma = 60;
    float x0 = -1, x1 = 1, y0 = -.12f, y1 = .75f;
    Img plane, dome, rib;

    V base(V d) const {
        float e = std::max(0.f, d.y);
        V c = grad.back().second;
        for (size_t i = 1; i < grad.size(); i++)
            if (e < grad[i].first) {
                float t = (e - grad[i - 1].first) / (grad[i].first - grad[i - 1].first);
                c = mix(grad[i - 1].second, grad[i].second, t * t * (3 - 2 * t) * .5f + t * .5f);
                break;
            }
        float m = std::max(0.f, dot(d, sunDir)), a = std::acos(clampf(m, -1, 1));
        c += glowCol * V(glow * (.10f * std::exp(-a * 9.f) + 1.1f * std::exp(-a * 26.f))) + V(.22f, .50f, .50f) * V(glow * std::exp(-a * 8.f));
        c += V(.06f, .17f, .20f) * V(glow * std::exp(-a * 3.6f));
        return c;
    }
    V full(V d, Rng& r) const {
        V c = base(d);
        for (auto& k : clouds) {
            const CloudShape& s = shapes[k.shape];
            float W = k.W * k.Z;
            // rays from the eye in the cloud's box (x 0..1, y 0..hy, z 0..hz)
            V o = V(0) - V(k.X * k.Z - W * .5f, k.Y * k.Z, k.Z);
            o = o * V(1 / W);
            V q = d;
            if (k.flip) o.x = 1 - o.x, q.x = -q.x;
            float a = 0, b = 1e9f;
            V hi(1, s.hy, s.hz);
            bool miss = false;
            for (int i = 0; i < 3; i++) {
                float iv = 1 / (std::fabs(q[i]) < 1e-9f ? 1e-9f : q[i]), u = -o[i] * iv, v = (hi[i] - o[i]) * iv;
                a = std::max(a, std::min(u, v));
                b = std::min(b, std::max(u, v));
            }
            if (a >= b) miss = true;
            if (miss) continue;
            float st = 1.1f / s.nx, T = 1, n = float(s.nx);
            V L(0);
            for (float t = a + st * r.f(); t < b; t += st) {
                V p = o + q * V(t);
                float dn = CloudShape::tri(s.d, s.nx, s.ny, s.nz, p.x * n, p.y * n, p.z * n);
                if (dn < .004f) continue;
                float h = n * .5f, ta = CloudShape::tri(s.tau, s.nx / 2, s.ny / 2, s.nz / 2, p.x * h, p.y * h, p.z * h),
                      up = CloudShape::tri(s.up, s.nx / 2, s.ny / 2, s.nz / 2, p.x * h, p.y * h, p.z * h);
                float sun = .50f * std::exp(-ta) + .30f * std::exp(-.22f * ta) + .20f * std::exp(-.05f * ta);
                float op = .35f * std::exp(-.9f * up) + .65f * std::exp(-.10f * up);
                V rad = cloudSun * V(sun) + mix(cloudLow, cloudTop, op);
                float al = 1 - std::exp(-sigma * dn * st);
                L += rad * V(T * al);
                T *= 1 - al;
                if (T < .01f) break;
            }
            float A = (1 - T) * k.alpha;
            if (A <= 0) continue;
            L = L * V(k.alpha);
            c = c * V(1 - A) + mix(L, base(d) * V(A), k.haze);
        }
        return c;
    }
    static V curve(const std::vector<V>& c, float u) { // Catmull-Rom
        int n = int(c.size()) - 1;
        float f = clampf(u) * n;
        int i = std::min(n - 1, int(f));
        f -= i;
        V a = c[std::max(0, i - 1)], b = c[i], d = c[i + 1], e = c[std::min(n, i + 2)];
        return (b * V(2) + (d - a) * V(f) + (a * V(2) - b * V(5) + d * V(4) - e) * V(f * f) + (b * V(3) - a - d * V(3) + e) * V(f * f * f)) * V(.5f);
    }
    void splat(float ppu) {
        rib.init(int((x1 - x0) * ppu), int((y1 - y0) * ppu));
        std::vector<Img> part(nThreads());
        int nr = int(ribbons.size());
        for (int ri = 0; ri < nr; ri++) {
            const Ribbon& R = ribbons[ri];
            const int NV = 900;
            float L = 0;
            for (int i = 0; i < 200; i++) L += len((curve(R.c, (i + 1) / 200.f) - curve(R.c, i / 200.f)) * V(1, 1, 0));
            int NU = int(L * ppu * 2.2f);
            std::vector<float> av(NV + 1);
            for (int j = 0; j <= NV; j++) {
                float v = float(j) / NV;
                float s = .62f + .9f * fbm(V(v * 9, R.seed * 3.3f, 0), 3) + .55f * fbm(V(v * 60, R.seed * 7.7f, 4), 3);
                av[j] = std::max(.05f, s) * (std::exp(-v * R.sharp) * sstep(0, .012f, v) + .16f * sstep(0, .25f, v)) * sstep(1, .55f, v);
            }
            const int CH = 64;
            for (auto& q : part)
                if (!q.w) q.init(rib.w, rib.h);
            std::atomic<int> k{0};
            std::vector<std::thread> th;
            for (int ti = 0; ti < nThreads(); ti++)
                th.emplace_back([&, ti] {
                    Img& I = part[ti];
                    for (int c; (c = k++) * CH < NU;) {
                        Rng r(c, R.seed + 1000);
                        for (int i = c * CH; i < std::min(NU, (c + 1) * CH); i++) {
                            float u = (i + .5f) / NU;
                            V p = curve(R.c, u), t = curve(R.c, u + .002f) - curve(R.c, u - .002f);
                            float tl = std::max(1e-9f, std::sqrt(t.x * t.x + t.y * t.y)), nxx = -t.y / tl, nyy = t.x / tl;
                            float ph = R.turn0 + R.turns * 2 * PI * u + .8f * gnoise(V(u * 3, R.seed * 1.7f, 9)), cu = R.curl * (1 + .5f * gnoise(V(u * 2.3f, R.seed * 2.9f, 3)));
                            float ends = sstep(0, .10f, u) * sstep(1, .90f, u), al = .75f + .5f * gnoise(V(u * 5, R.seed * 4.1f, 2));
                            float w = p.z, s0 = std::sin(ph);
                            float step = tl / .004f / NU; // each point is spread along the ribbon, so that no rows show
                            float e = R.bright * ends * al * w / NV * (tl / .004f) / NU * ppu * ppu;
                            for (int j = 0; j < NV; j++) {
                                float v = (j + r.f()) / NV, off = w * (std::sin(ph + cu * v) - s0) / cu;
                                float jt = (r.f() - .5f) * step * 2;
                                float X = (p.x + nxx * off + nyy * jt - x0) * ppu - .5f, Y = (y1 - (p.y + nyy * off - nxx * jt)) * ppu - .5f;
                                if (X < 0 || Y < 0 || X >= I.w - 1 || Y >= I.h - 1) continue;
                                int xi = int(X), yi = int(Y);
                                float fx = X - xi, fy = Y - yi;
                                V col = mix(R.colA, R.colB, clampf(v * 1.3f + .25f * gnoise(V(u * 4, v * 2, R.seed)))) * V(e * av[j]);
                                V* q = &I.at(xi, yi);
                                q[0] += col * V((1 - fx) * (1 - fy));
                                q[1] += col * V(fx * (1 - fy));
                                q[I.w] += col * V((1 - fx) * fy);
                                q[I.w + 1] += col * V(fx * fy);
                            }
                        }
                    }
                });
            for (auto& x : th) x.join();
        }
        for (auto& q : part)
            if (q.w)
                for (size_t i = 0; i < rib.p.size(); i++) rib.p[i] += q.p[i];
        // fade at the borders of the window
        for (int y = 0; y < rib.h; y++)
            for (int x = 0; x < rib.w; x++) {
                float m = std::min({x / (.08f * rib.w), (rib.w - 1 - x) / (.08f * rib.w), y / (.08f * rib.h)});
                rib.at(x, y) = rib.at(x, y) * V(sstep(0, 1, m));
            }
    }
    void make(float ppu) {
        plane.init(int((x1 - x0) * ppu), int((y1 - y0) * ppu));
        parallel(plane.h, [&](int y) {
            Rng r(y, 5);
            for (int x = 0; x < plane.w; x++) plane.at(x, y) = full(norm(V(x0 + (x + .5f) / ppu, y1 - (y + .5f) / ppu, 1)), r);
        });
        dome.init(1536, 512); // azimuth, elevation -10..90
        parallel(dome.h, [&](int y) {
            Rng r(y, 6);
            for (int x = 0; x < dome.w; x++) {
                float az = ((x + .5f) / dome.w - .5f) * 2 * PI, el = ((y + .5f) / dome.h * 100 - 10) * PI / 180;
                dome.at(x, y) = full(V(std::sin(az) * std::cos(el), std::sin(el), std::cos(az) * std::cos(el)), r);
            }
        });
    }
    V look(V d) const {
        V c(0);
        float in = 0, X = 0, Y = 0;
        if (d.z > .05f) {
            X = d.x / d.z, Y = d.y / d.z;
            float mx = .06f;
            in = sstep(0, 1, std::min({(X - x0) / mx, (x1 - X) / mx, (y1 - Y) / mx, (Y - y0) / .02f}));
        }
        if (in < 1) {
            float az = std::atan2(d.x, d.z), el = std::asin(clampf(d.y, -1, 1)) * 180 / PI;
            c = dome.sample((az / (2 * PI) + .5f) * dome.w, (el + 10) / 100 * dome.h);
        }
        if (in > 0) {
            float u = (X - x0) / (x1 - x0), v = (y1 - Y) / (y1 - y0);
            c = mix(c, plane.sample(u * plane.w, v * plane.h) + rib.sample(u * rib.w, v * rib.h), in);
        }
        return c;
    }
    V ribbon(V d) const {
        if (d.z < .05f) return V(0);
        float X = d.x / d.z, Y = d.y / d.z;
        if (X < x0 || X > x1 || Y < y0 || Y > y1) return V(0);
        return rib.sample((X - x0) / (x1 - x0) * rib.w, (y1 - Y) / (y1 - y0) * rib.h);
    }
};
