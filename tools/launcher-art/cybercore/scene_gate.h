// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

// details.jpg: a ring gate grown from resin pods, armour and chrome vertebrae; a wire sphere of light in its middle.
#pragma once
struct Gate {
  static constexpr float STEP = .80f, EPS = .0009f, FAR_ = 60.f, SCATTER = .12f, SCATTER2 = .4f, CLAMP = 10.f, NOISE = .007f;
  static constexpr int BOUNCES = 12;
  static constexpr float R = 3.f, N = 12.f;
  M3 rot = rotXYZ(prm(0, -.62f), prm(1, .48f), prm(2, .12f));
  Box top = mkbox(-.35f, 1.f, .35f, 0, 0, 1), side = mkbox(-1.f, .15f, .55f, 0, 1, 0), side2 = mkbox(-1.f, .15f, 1.15f, 0, 1, 0), back = mkbox(.9f, .25f, -.6f, 0, 1, 0), low = mkbox(.7f, -1.f, .3f, 1, 0, 0);
  float aspect_ = 0;

  Cam camera() const { return look(0, 0, prm(3, 5.4f), 0, 0, 0, prm(7, 0), prm(4, 62), prm(8, 4.3f), prm(9, .008f), prm(5, .50f), prm(6, -.06f)); }

  struct Loc { V3 q; vf rho, u, w, s, s2, id, phi; };
  IN Loc local(const M3 &rot, V3 p) {
    Loc l; l.q = mulT(rot, p);
    l.rho = len2(l.q.x, l.q.y); l.phi = vatan2(l.q.y, l.q.x);
    // blades lean into the turn
    vf a = l.phi * (float)(N / (2 * M_PI)); l.id = vround(a);
    l.u = l.rho - R; l.w = l.q.z; l.s = (a - l.id) * (float)(2 * M_PI / N) * l.rho;
    vf in_ = mx(-l.u - .28f, F(0.f)), ou_ = mx(l.u - .36f, F(0.f));
    vf lean = in_ * in_ / (in_ + .22f) * -.46f + ou_ * ou_ / (ou_ + .15f) * .60f;
    vf aj = (l.phi + lean) * (float)(N / (2 * M_PI)) + .5f;
    l.s2 = (aj - vround(aj)) * (float)(2 * M_PI / N) * l.rho;  // way to the joint
    return l;
  }
  struct Parts { vf pod, chrome, gun, dark, led, line, glow, white; };
  ME void parts(const Loc &l, Parts &o, bool in) const {
    vf cr = len2(l.u, l.w), as = vabs(l.s);
    // pod: a swollen capsule of clear blue resin
    vf rs = .36f - .22f * l.s * l.s;
    o.pod = smax((cr - rs) * .95f, as - .62f, .12f);
    // glowing core, a thin glowing filament and a white wire wound around it, white hoops
    o.glow = o.white = F(9.f);
    if (in) {
      vf ps = l.s * 9.f, cx = vcos(ps) * .175f, cy = vsin(ps) * .175f;
      o.glow = mn(cr - .021f, len2(l.u - cx, l.w - cy) * .55f - .0035f);
      vf k = clampv(vround(l.s * (1 / .20f)), -2.f, 2.f) * .20f;
      vf hx = len2(mx(vabs(l.s - k) - .010f, F(0.f)), mx(vabs(cr - (.258f - .22f * k * k)) - .022f, F(0.f))) - .008f;
      o.white = mn(hx, len2(l.u + cx, l.w + cy) * .55f - .0055f);
    }
    // armour: an open shell around the outer half
    vf ca = l.u * .86f + l.w * .51f;   // it opens to the inside and to the viewer
    vf cb = l.u * .30f - l.w * .95f;
    vf cs = .535f - .20f * l.s * l.s;
    vf shell = smax((vabs(cr - cs) - .055f) * .96f, -(mx(ca, cb * .0f + ca)) + .10f, .05f);
    shell = smax(shell, as - .665f + .10f * l.u, .05f);
    // a light slot runs through the armour
    vf slot = sel(l.u * .8139f + l.w * .5810f > 0.f, vabs(l.w * .8139f - l.u * .5810f), F(1.f));
    vf groove = mx(slot - .030f, cs + .015f - cr); groove = mx(groove, as - .50f);
    shell = smax(shell, -groove, .018f);
    // engraved seams, and a chrome rivet at each corner
    vf seam = mn(vabs(slot - .135f), vabs(as - .565f)); shell = shell + smooth(.007f, .003f, seam) * .010f;
    vf rv = vsqrt((slot - .190f) * (slot - .190f) + (as - .515f) * (as - .515f) + (cr - cs - .052f) * (cr - cs - .052f)) - .020f;
    o.dark = F(9.f); if (clear_ > 0) o.pod = mn(o.pod, shell); else o.dark = shell;
    o.line = mx(mx(slot - .019f, vabs(cr - cs - .022f) - .012f), as - .47f);
    // vertebra at the joint
    vf j = vabs(l.s2);
    vf col = len2(cr - .345f, j - .105f) - .050f;
    vf col2 = len2(cr - .47f, j) - .085f;
    o.gun = smax(cr - .345f + .05f * vabs(fract(l.s2 * 11.f) - .5f), j - .13f, .03f);
    // claws to the middle and blades to the outside, one body with the collar
    vf a = sat((-l.u - .30f) * (1 / 1.35f));
    vf th = .085f * (1.f - a * .92f), wd = .24f * (1.f - a) * (1.f - .3f * a) + .012f;
    vf wc = l.w - .62f * a * a + .12f * a;
    vf claw = (len2(j / th, wc / wd) - 1.f) * mn(th, wd) * .68f;
    claw = smax(smax(claw, -l.u - 1.66f, .02f), l.u + .2f, .06f);
    vf b = sat((l.u - .35f) * (1 / 1.05f));
    vf tf = .075f * (1.f - b * .85f), wf = .26f * (1.f - b * .75f);
    vf fin = (len2(j / tf, (l.w + .30f * b * b) / wf) - 1.f) * mn(tf, wf) * .62f;
    fin = smax(smax(fin, l.u - 1.40f, .03f), .2f - l.u, .06f);
    o.chrome = smin(mn(col, col2), mn(claw, fin), .10f);
    // two hoops through the blades
    vf rail = len2(l.u - .80f, l.w + .02f) - .022f;
    o.chrome = mn(mn(o.chrome, rail), rv);
    // short light bars on the hoop
    vf bs = l.phi * (float)(N * 2 / (2 * M_PI)) + .5f; vf bb = (bs - vround(bs)) * (float)(2 * M_PI / (N * 2)) * l.rho;
    vf dx = mx(vabs(bb) - .07f, F(0.f));
    o.led = vsqrt((l.u - .80f) * (l.u - .80f) + (l.w + .02f) * (l.w + .02f) + dx * dx) - .027f;
  }
  ME vf bound(V3 p) const { V3 q = mulT(rot, p); vf r = len2(q.x, q.y); vf ra = vabs(r - (R - .13f)) - 1.55f; return len2(mx(ra, F(0.f)), mx(vabs(q.z) - .62f, F(0.f))); }
  ME vf sd(V3 p, vi inside, vi act) const {
    vf bd = bound(p); vi nearb = bd < .12f;
    if (!any(nearb & act)) return bd + .03f;
    Loc l = local(rot, p); Parts o; parts(l, o, any(inside));
    vf solid = mn(mn(mn(o.chrome, o.gun), mn(o.dark, o.led)), o.line);
    vf ou = mn(o.pod, solid);
    vf d = ou;
    if (any(inside)) d = sel(inside, mn(mn(-o.pod, solid), mn(o.glow, o.white)), ou);
    return sel(nearb, d, bd + .03f);
  }
  ME vi mat(V3 p, vi inside) const {
    Loc l = local(rot, p); Parts o; parts(l, o, any(inside));
    vf best = sel(inside, -o.pod, o.pod); vi m = I(RESIN);
    auto tk = [&](vf d, int id) { vi c = d < best; best = sel(c, d, best); m = seli(c, I(id), m); };
    tk(o.chrome, CHROME); tk(o.gun, GUN); tk(o.dark, DARK); tk(o.led, LED); tk(o.line, LINE);
    tk(sel(inside, o.glow, F(9.f)), GLOW); tk(sel(inside, o.white, F(9.f)), WHITE);
    return m;
  }
  ME void surface(V3 p, vi m, V3 &le, V3 &alb, vf &rough) const {
    le = sel(m == GLOW, v3(2.6f, 9.f, 11.f), v3(0, 0, 0)); le = sel(m == LED, v3(.62f, 2.2f, .02f), le); le = sel(m == LINE, v3(.5f, 3.6f, 4.6f), le);
    alb = sel(m == CHROME, v3(.66f, .78f, .90f), sel(m == WHITE, v3(.75f, .85f, .92f), sel(m == GUN, v3(.03f, .05f, .09f), v3(.010f, .035f, .13f))));
    rough = sel(m == CHROME, F(.045f), sel(m == RESIN, F(.008f), sel(m == GUN, F(.3f), F(.05f))));
  }
  // lamps are hot in the middle and coloured at the rim
  ME V3 lamp(V3 le, vi m, vf c) const {
    vf c2 = c * c, c6 = c2 * c2 * c2;
    V3 hot = V3{.05f + c6 * 7.f, .9f * c + c6 * 11.f, 2.2f * c + c6 * 12.f};
    return sel(m == GLOW, hot, le * (.15f + .85f * c2));
  }
  // clear resin of the pods (0), darker and milky plastic of the armour (1)
  float clear_ = prm(10, 1);
  ME vf thick(V3 p) const { Loc l = local(rot, p); return smooth(.40f, .42f, len2(l.u, l.w)); }
  ME V3 absorb(vf t, vf k) const { return {vexp(t * mix(F(-3.6f), F(-9.f), k)), vexp(t * mix(F(-1.2f), F(-5.0f), k)), vexp(t * mix(F(-.25f), F(-1.8f), k))}; }

  // light of the core in dusty air, integrated along the ray
  ME V3 air(V3 o, V3 d, vf t) const {
    vf b = -dot(o, d), h2 = mx(dot(o, o) - b * b, F(0.f));
    vf h = vsqrt(h2 + .02f), g = (vatan2(t - b, h) + vatan2(b, h)) / h;
    vf hb = vsqrt(h2 + 1.5f), gb = (vatan2(t - b, hb) + vatan2(b, hb)) / hb;
    vf f = vexp(h * -2.6f), f2 = vexp(h * -.27f);
    return {g * f * .10f + gb * f2 * .003f, g * f * .20f + gb * f2 * .044f, g * f * .23f + gb * f2 * .095f};
  }
  ME V3 airSample(V3 o, V3 d, vf t, vf u, vf &q) const {
    vf b = -dot(o, d), h = vsqrt(mx(dot(o, o) - b * b, F(0.f)) + .3f);
    vf a0 = vatan2(-b, h), a1 = vatan2(t - b, h), a = mix(a0, a1, u);
    q = clampv(b + h * vsin(a) / mx(vcos(a), F(1e-3f)), 0.f, FAR_); return o + d * q;
  }
  ME vf shadow(V3 p, Rng &rng) const {
    vf l = length(p); V3 d = -(p * (1.f / mx(l, F(1e-3f)))); vf t;
    vi hit = march(*this, p, d, l, I(-1), I(0), t, 60, .004f);
    vi m = this->mat(p + d * t, I(0));
    return sel(hit, sel(m == RESIN, F(.2f), F(0.f)), F(1.f));
  }
  ME vf wire(V3 n, float nl, float np, float w) const {
    vf la = vatan2(n.y, len2(n.x, n.z)), lo = vatan2(n.z, n.x);
    vf a = la * (float)(nl / M_PI), b = lo * (float)(np / (2 * M_PI));
    vf da = vabs(a - vround(a)) * (float)(M_PI / nl), db = vabs(b - vround(b)) * (float)(2 * M_PI / np) * len2(n.x, n.z);
    vf dd = mn(da, db) * (1 / w); return vexp(dd * dd * -1.f);
  }
  IN vf trail(vf s, vf d) { vf k = 1.f - s, w = .004f + .0085f * k; return k * k * (1.f + 2.5f * vexp(s * -22.f)) * smooth(0.f, .006f, s) * vexp(d * d / (w * w) * -1.f); }
  IN vf ln(vf x, float c, float w) { vf a = (x - c) * (1 / w); return vexp(a * a * -1.f); }
  ME V3 holo(V3 o, V3 d, vf t, int bounce) const {
    vf c = F(0.f), gr = F(0.f), fn = F(0.f);
    V3 lo = mulT(rot, o), ld = mulT(rot, d);
    // wire sphere
    const float rs = .80f;
    vf b = -dot(o, d), k = b * b - dot(o, o) + rs * rs, sq = vsqrt(k);
    for (int i = 0; i < 2; i++) { vf ti = i ? b + sq : b - sq; vi ok = (k > 0.f) & (ti > 0.f) & (ti < t);
      if (any(ok)) { V3 n = (lo + ld * ti) * (1 / rs); V3 m = {n.x, n.z, n.y}; c += sel(ok, wire(m, 12, 24, .009f) * (i ? .7f : 2.4f), F(0.f)); } }
    // rings of light in the plane of the gate
    vf tp = -lo.z / ld.z; vi ok = (tp > 0.f) & (tp < t);
    if (any(ok)) {
      vf x = lo.x + ld.x * tp, y = lo.y + ld.y * tp, r = len2(x, y), a = vatan2(y, x) * (float)(1 / (2 * M_PI)) + .5f;
      vf v = ln(r, 1.02f, .008f) * .9f + ln(r, 1.10f, .004f) * .5f;
      vf tk = vabs(fract(a * 120.f) - .5f) * (r * (float)(2 * M_PI / 120)); vf big = sel(vabs(fract(a * 12.f) - .5f) > .455f, F(1.f), F(0.f));
      v += smooth(.012f, .004f, .5f * r * (float)(2 * M_PI / 120) - tk) * smooth(1.13f, 1.14f, r) * smooth(1.f, .99f, r / (1.20f + big * .07f)) * .8f;
      // wide rings outside
      v += ln(r, 4.75f, .010f) * .5f + ln(r, 5.6f, .014f) * .45f;
      vf tk2 = vabs(fract(a * 180.f) - .5f) * (r * (float)(2 * M_PI / 180));
      v += smooth(.020f, .008f, .5f * r * (float)(2 * M_PI / 180) - tk2) * smooth(4.80f, 4.81f, r) * smooth(4.96f, 4.95f, r) * .5f;
      vf seg = hash1(vfloor(a * 24.f) + 3.f); v += sel(seg > .62f, F(1.f), F(0.f)) * smooth(.0f, .06f, .5f - vabs(fract(a * 24.f) - .5f)) * smooth(5.30f, 5.31f, r) * smooth(5.42f, 5.41f, r) * .35f;
      c += sel(ok, v, F(0.f));
    }
    // funnel of thin lines through the gate (hyperboloid)
    if (bounce == 0) {
      const float a2 = 2.35f * 2.35f, k2 = .80f * .80f;
      vf A = ld.x * ld.x + ld.y * ld.y - k2 * ld.z * ld.z, B = lo.x * ld.x + lo.y * ld.y - k2 * lo.z * ld.z, C = lo.x * lo.x + lo.y * lo.y - k2 * lo.z * lo.z - a2, D = B * B - A * C, q = vsqrt(D);
      for (int j = 0; j < 2; j++) { vf ti = (j ? q - B : -B - q) / A; vi k3 = (D > 0.f) & (ti > .4f) & (ti < t); if (!any(k3)) continue;
        vf x = lo.x + ld.x * ti, y = lo.y + ld.y * ti, z = lo.z + ld.z * ti, r = len2(x, y);
        vf a = (vatan2(y, x) - vatan2(.80f * z, F(2.35f)) * .9f) * (float)(48 / (2 * M_PI)); vf da = vabs(a - vround(a)) * (float)(2 * M_PI / 48) * r * .7f;
        vf zz = z * 1.7f, dz = vabs(zz - vround(zz)) * (1 / 1.7f) * 1.2f; vf w = .0035f + .0011f * ti;
        vf v = vexp(da * da / (w * w) * -1.f) + vexp(dz * dz / (w * w) * -1.f); vf nd = vexp(-(da * da + dz * dz) / (w * w * 9.f));
        v = (v * .30f + nd * .8f) * vexp(z * z * -.035f) * smooth(1.5f, 5.f, ti) * smooth(.25f, 1.2f, vabs(z));
        fn += sel(k3, v, F(0.f)); }
    }
    // light trails along the axis
    for (int i = 0; i < 4; i++) {
      const float rr = 1.15f + .27f * i; vf A = ld.x * ld.x + ld.y * ld.y, B = lo.x * ld.x + lo.y * ld.y, C = lo.x * lo.x + lo.y * lo.y - rr * rr, D = B * B - A * C, q = vsqrt(D);
      for (int j = 0; j < 2; j++) { vf ti = (j ? q - B : -B - q) / A; vi k2 = (D > 0.f) & (ti > .4f) & (ti < t); if (!any(k2)) continue;
        vf x = lo.x + ld.x * ti, y = lo.y + ld.y * ti, z = lo.z + ld.z * ti; vf a = (vatan2(y, x) * (float)(1 / (2 * M_PI)) + .5f) * 40.f; vf id = vfloor(a);
        vf h = hash1(id + 57.f * i), h2 = hash1(id * 3.f + 11.f + 31.f * i), h3 = hash1(id * 7.f + 5.f * i);
        vf dd = vabs(fract(a) - .5f) * (float)(2 * M_PI / 40) * rr; vf z0 = h * 5.f - 1.5f, len = 1.5f + 4.f * h2; vf s = (z0 - z) / len;
        vf v = sel((s > 0.f) & (s < 1.f) & (h3 > .55f), trail(s, dd), F(0.f));
        v = sel(k2, v * smooth(1.2f, 4.2f, ti), F(0.f)); vi gg = h2 > .86f; c += sel(gg, F(0.f), v * 1.2f); gr += sel(gg, v * 1.3f, F(0.f)); }
    }
    return {c * .22f + gr * .34f + fn * .01f, c * .95f + gr + fn * .10f, c * 1.15f + gr * .05f + fn * .26f};
  }
  ME V3 env(V3 o, V3 d, vi primary) const {
    vf y = d.y * .5f + .5f; V3 bg = {.0006f + .001f * y, .003f + .008f * y, .012f + .034f * y};
    V3 e = bg * 2.f;
    vf a = softbox(d, top.c, top.u, 1.2f, .13f, .04f) * 15.f, b = softbox(d, side.c, side.u, .14f, 1.3f, .03f) * 14.f, c = softbox(d, back.c, back.u, .35f, 1.1f, .08f) * 4.f, g = softbox(d, low.c, low.u, .7f, .16f, .06f) * 1.6f;
    vf b2 = softbox(d, side2.c, side2.u, .035f, 1.2f, .02f) * 16.f; e += V3{b2 * .38f, b2 * .83f, b2};
    e += V3{a * .32f, a * .79f, a}; e += V3{b * .22f, b * .72f, b}; e += V3{c * .05f, c * .35f, c}; e += V3{g * .45f, g, g * .15f};
    return sel(primary, bg, e);
  }
};
