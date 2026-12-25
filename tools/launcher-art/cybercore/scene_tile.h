// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

// tile.png: a plate of dark lacquered plastic with cut corners on a slab of clear blue resin, and a lamp tube
// around the window of the icon. One unit is 100 pixels, seen straight from above.
#pragma once
struct Tile {
  static constexpr float STEP = .9f, EPS = .0010f, FAR_ = 30.f, SCATTER = .35f, SCATTER2 = .35f, CLAMP = 6.f, NOISE = .0015f;
  static constexpr int BOUNCES = 12;
  Box key = mkbox(prm(11, -.25f), prm(12, .60f), 1.f, 0, 1, 0), rimT = mkbox(-.35f, 1.f, .22f, 0, 0, 1), rimL = mkbox(-1.f, -.1f, .30f, 0, 0, 1), rimB = mkbox(.45f, -1.f, .10f, 0, 0, 1);
  Cam camera() const { Cam c = look(0, 0, 10, 0, 0, 0, 0, 1, 10, 0); c.tanh_ = 2.88f; c.ortho = true; return c; }
  static ME vf rr(V3 p, float h, float r) { vf x = vabs(p.x) - (h - r), y = vabs(p.y) - (h - r); return len2(mx(x, F(0.f)), mx(y, F(0.f))) + mn(mx(x, y), F(0.f)) - r; }
  static ME vf slab(vf d, vf z, float lo, float hi, float r) { vf a = d + r, b = vabs(z - (lo + hi) * .5f) - (hi - lo) * .5f + r; return len2(mx(a, F(0.f)), mx(b, F(0.f))) + mn(mx(a, b), F(0.f)) - r; }
  struct Parts { vf base, plate, tube, chrome, back; };
  ME void parts(V3 p, Parts &o) const {
    vf dome = (p.x * p.x + p.y * p.y) * .017f;
    vf outer = rr(p, 2.64f, .90f);
    o.base = slab(outer, p.z, -.42f, .10f, .15f);
    vf cut = (vabs(p.x) + vabs(p.y)) * .70711f - 2.95f;
    vf pl = smax(smax(rr(p, 2.49f, .76f), cut, .05f), -rr(p, 2.075f, .42f), .02f);
    o.plate = slab(pl, p.z + dome, -.10f, .42f, .13f);
    vf win = rr(p, 1.885f, .29f);
    o.plate = mn(o.plate, slab(win, p.z, -.1f, .22f, .04f));
    o.tube = len2(rr(p, 1.975f, .35f), p.z - .15f) - .050f;
    // floor of the channel, and a bright bar in each cut corner
    vf ch = mx(rr(p, 2.12f, .44f), -rr(p, 1.87f, .27f)); o.chrome = slab(ch, p.z, -.05f, .10f, .01f);
    o.back = p.z + .36f;
  }
  ME vf sd(V3 p, vi inside, vi act) const { Parts o; parts(p, o); vf s = mn(mn(o.plate, o.tube), o.chrome); return sel(inside, mn(mn(-o.base, s), o.back), mn(o.base, s)); }
  ME vi mat(V3 p, vi inside) const {
    Parts o; parts(p, o); vf best = sel(inside, -o.base, o.base); vi m = I(RESIN);
    auto tk = [&](vf d, int id) { vi c = d < best; best = sel(c, d, best); m = seli(c, I(id), m); };
    tk(o.plate, DARK); tk(o.tube, GLOW); tk(o.chrome, CHROME); tk(sel(inside, o.back, F(9.f)), WHITE); return m;
  }
  ME void surface(V3 p, vi m, V3 &le, V3 &alb, vf &rough) const {
    le = sel(m == GLOW, v3(1, 1, 1), v3(0, 0, 0));
    alb = sel(m == CHROME, v3(.35f, .60f, .75f), sel(m == WHITE, v3(.03f, .34f, .85f), v3(.003f, .008f, .022f)));
    rough = sel(m == CHROME, F(.25f), sel(m == RESIN, F(.01f), F(.035f)));
  }
  ME V3 lamp(V3 le, vi m, vf c) const { vf c2 = c * c, c4 = c2 * c2; return le * V3{.01f + c4 * .30f, .62f * c + c4 * 1.15f, 1.05f * c + c4 * 1.35f}; }
  ME vf thick(V3 p) const { return F(0.f); }
  ME V3 absorb(vf t, vf k) const { return {vexp(t * -4.f), vexp(t * -.95f), vexp(t * -.25f)}; }
  ME V3 air(V3 o, V3 d, vf t) const { return v3(0, 0, 0); }
  ME V3 airSample(V3 o, V3 d, vf t, vf u, vf &q) const { return o; }
  ME vf shadow(V3, Rng &) const { return F(1.f); }
  ME V3 holo(V3 o, V3 d, vf t, int b) const { return v3(0, 0, 0); }
  ME V3 env(V3 o, V3 d, vi primary) const {
    vf k = softbox(d, key.c, key.u, 1.1f, .46f, .02f) * prm(13, 3.2f), a = softbox(d, rimT.c, rimT.u, 1.7f, .32f, .06f) * 22.f, b = softbox(d, rimL.c, rimL.u, 1.4f, .22f, .05f) * 9.f, c = softbox(d, rimB.c, rimB.u, 1.2f, .16f, .06f) * 11.f;
    vf y = d.y * .5f + .5f;
    return {.003f + k * .22f + a * .62f + b * .20f + c * .03f, .008f + .02f * y + k * .66f + a * .92f + b * .75f + c * .35f, .02f + .05f * y + k + a + b + c};
  }
};
