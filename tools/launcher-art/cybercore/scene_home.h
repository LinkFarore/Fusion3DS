// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

// home.jpg: the same gate, small and far away over the horizon of a world tiled with glass. The ground is worked
// out in one step (ray and sphere); only the gate is marched.
#pragma once
struct Home {
  static constexpr float STEP = Gate::STEP, EPS = .004f, FAR_ = 400.f, SCATTER = Gate::SCATTER, SCATTER2 = Gate::SCATTER2, CLAMP = 8.f, NOISE = .005f;
  static constexpr int BOUNCES = 8;
  static constexpr float WR = 190.f;        // radius of the world
  Gate g;
  float camP[3], ctr[3];
  struct Arc { float c[3], n[3], e[3], f[3], r, span, head; int green; } arcs[3];
  Home() {
    g.rot = rotXYZ(prm(0, -.35f), prm(1, .55f), .1f);
    // the gate is in the middle of the coordinates; the camera stands low over the ground, far off
    float dist = prm(2, 74), alt = prm(3, 11.5f), gateAlt = prm(4, 7.5f);
    camP[0] = 0; camP[1] = 0; camP[2] = dist;
    // centre of the world: below, so that the camera has the height alt and the gate gateAlt
    float a = WR + alt, b = WR + gateAlt, z = (a * a - b * b - dist * dist) / (2 * dist);   // |c-(0,0,d)|=a, |c|=b, c=(0,y,-z)
    ctr[0] = 0; ctr[2] = -z; ctr[1] = -std::sqrt(b * b - z * z);
    // light bridges over the ground, from the foot of the gate and between far places
    auto at = [&](float x, float z_, float up, float *o) { float u = x / WR, v = std::atan2(-ctr[2], -ctr[1]) + z_ / WR; o[0] = sinf(u) * (WR + up); o[1] = ctr[1] + cosf(u) * cosf(v) * (WR + up); o[2] = ctr[2] + cosf(u) * sinf(v) * (WR + up); };
    const float def[3][6] = {{2, 4, 44, 26, 11, .66f}, {4, 7, 30, 33, 6.5f, .74f}, {-3, 6, -30, 34, 8, .60f}};
    for (int i = 0; i < 3; i++) {
      float A[3], B[3], M[3], P[3], Q[3]; Arc &k = arcs[i];
      at(def[i][0], def[i][1], 0, A); at(def[i][2], def[i][3], 0, B); at((def[i][0] + def[i][2]) / 2, (def[i][1] + def[i][3]) / 2, def[i][4], M);
      float l = 0, h_ = 0, m2 = 0; for (int j = 0; j < 3; j++) { P[j] = B[j] - A[j]; l += P[j] * P[j]; } l = std::sqrt(l);
      for (int j = 0; j < 3; j++) { P[j] /= l; Q[j] = M[j] - (A[j] + B[j]) / 2; h_ += Q[j] * Q[j]; } h_ = std::sqrt(h_); for (float &q : Q) q /= h_;
      k.r = (l * l / 4 + h_ * h_) / (2 * h_);
      for (int j = 0; j < 3; j++) { k.c[j] = M[j] - Q[j] * k.r; k.e[j] = -P[j]; k.f[j] = Q[j]; }
      k.n[0] = P[1] * Q[2] - P[2] * Q[1]; k.n[1] = P[2] * Q[0] - P[0] * Q[2]; k.n[2] = P[0] * Q[1] - P[1] * Q[0];
      k.span = std::asin(std::min(1.f, l / 2 / k.r)); if (h_ > k.r) k.span = (float)M_PI - k.span; k.head = def[i][5]; k.green = i == 2; (void)m2;
    }
  }
  ME V3 bridges(V3 o, V3 d, vf t, float pix) const {
    vf c = F(0.f), g = F(0.f);
    for (const Arc &k : arcs) {
      vf dn = d.x * k.n[0] + d.y * k.n[1] + d.z * k.n[2], on = (o.x - k.c[0]) * k.n[0] + (o.y - k.c[1]) * k.n[1] + (o.z - k.c[2]) * k.n[2];
      vf s = -on / dn; vi ok = (s > 0.f) & (s < t); if (!any(ok)) continue;
      V3 q = o + d * s - v3(k.c[0], k.c[1], k.c[2]);
      vf x = q.x * k.e[0] + q.y * k.e[1] + q.z * k.e[2], y = q.x * k.f[0] + q.y * k.f[1] + q.z * k.f[2];
      vf a = vatan2(x, y);   // 0 at the top, + to the start
      vf u = .5f - a * (.5f / k.span); 
      vf ca = vcos(a), sa = vsin(a); vf dt = (d.x * k.e[0] + d.y * k.e[1] + d.z * k.e[2]) * ca - (d.x * k.f[0] + d.y * k.f[1] + d.z * k.f[2]) * sa;
      vf fs = vsqrt(mx(1.f - dt * dt, F(.01f)));            // how much of the length is seen
      vf ds = (len2(x, y) - k.r) * vabs(dn) / fs, al = (k.head - u) * 2.f * k.span * k.r * fs;
      vf w = pix * s; vf v = k.head - u; vf tail = vexp(mx(v, F(0.f)) * -4.5f) * smooth(-.6f, .6f, al / w);
      vf li = vexp(ds * ds / (w * w) * -1.f) * (.13f + tail * .85f) * smooth(0.f, .06f, u) * smooth(1.f, .94f, u) + vexp(ds * ds / (w * w * 40.f) * -1.f) * tail * .07f;
      vf hd = (al * al + ds * ds) / (w * w); li += vexp(hd * -.16f) * 1.5f + vexp(hd * -.012f) * .18f;
      li = sel(ok & (u > 0.f) & (u < 1.f), li, F(0.f)); if (k.green) g += li; else c += li;
    }
    return {c * .22f + g * .30f, c * .85f + g * .90f, c * 1.05f + g * .04f};
  }
  Cam camera() const {
    float up[3] = {0, -ctr[1], camP[2] - ctr[2]}, l = std::sqrt(up[1] * up[1] + up[2] * up[2]); up[1] /= l; up[2] /= l;
    // look a given angle below the local level, turned to the right of the gate
    float p = prm(5, -29.f) * (float)M_PI / 180, y = prm(6, 15.5f) * (float)M_PI / 180;
    float f[3] = {0, up[2], -up[1]};  // level, away from the viewer
    if (f[2] > 0) { f[1] = -f[1]; f[2] = -f[2]; }
    float d[3] = {sinf(y) * cosf(p), cosf(y) * cosf(p) * f[1] + sinf(p) * up[1], cosf(y) * cosf(p) * f[2] + sinf(p) * up[2]};
    return look(camP[0], camP[1], camP[2], camP[0] + d[0], camP[1] + d[1], camP[2] + d[2], prm(7, 0.f), prm(8, 40.f), 60.f, prm(9, .0f));
  }
  ME vf sd(V3 p, vi inside, vi act) const { return g.sd(p, inside, act); }
  ME vi mat(V3 p, vi inside) const { return g.mat(p, inside); }
  ME void surface(V3 p, vi m, V3 &le, V3 &alb, vf &rough) const { g.surface(p, m, le, alb, rough); }
  ME V3 lamp(V3 le, vi m, vf c) const { return g.lamp(le, m, c); }
  ME vf thick(V3 p) const { return g.thick(p); }
  ME V3 absorb(vf t, vf k) const { return g.absorb(t, k); }
  ME vf shadow(V3, Rng &) const { return F(1.f); }
  ME V3 airSample(V3 o, V3 d, vf t, vf u, vf &q) const { return o; }

  ME vf ground(V3 o, V3 d, vi &ok) const {
    V3 oc = o - v3(ctr[0], ctr[1], ctr[2]);
    vf b = -dot(oc, d), k = b * b - dot(oc, oc) + WR * WR; vf t = b - vsqrt(k); ok = (k > 0.f) & (t > 0.f); return sel(ok, t, F(FAR_));
  }
  ME V3 air(V3 o, V3 d, vf t) const {
    vi ok; vf tg = ground(o, d, ok); t = mn(t, tg);
    vf b = -dot(o, d), h2 = mx(dot(o, o) - b * b, F(0.f));
    vf h = vsqrt(h2 + .02f), a = (vatan2(t - b, h) + vatan2(b, h)) / h;
    vf hb = vsqrt(h2 + 6.f), gb = (vatan2(t - b, hb) + vatan2(b, hb)) / hb;
    vf f = vexp(h * -1.6f), f2 = vexp(h * -.11f);
    return {a * f * .10f + gb * f2 * .010f, a * f * .20f + gb * f2 * .10f, a * f * .24f + gb * f2 * .19f};
  }
  ME V3 holo(V3 o, V3 d, vf t, int bounce) const {
    V3 h = g.holo(o, d, t, bounce + 1) * .8f;
    if (bounce == 0) { vi ok; vf tg = ground(o, d, ok); h += bridges(o, d, mn(t, tg), .0011f) * .75f; }
    return h;
  }

  // sky: near black, a thin bright band of air over the horizon, brightest behind the gate
  ME V3 sky(V3 o, V3 d) const {
    V3 oc = o - v3(ctr[0], ctr[1], ctr[2]);
    vf b = -dot(oc, d), hh = vsqrt(mx(dot(oc, oc) - b * b, F(0.f))) - WR;   // height of the closest point
    hh = sel(b > 0.f, mx(hh, F(0.f)), F(1e3f));
    V3 gd = norm(-o); vf az = vexp((1.f - dot(d, gd)) * -9.f), az2 = vexp((1.f - dot(d, gd)) * -2.2f);
    vf e1 = vexp(hh * -2.6f), e2 = vexp(hh * -.55f), e3 = vexp(hh * -.12f);
    vf a = e1 * (.10f + 1.5f * az), c = e2 * (.10f + .55f * az2), f = e3 * (.05f + .10f * az2);
    return {.0008f + a * .45f + c * .02f + f * .01f, .004f + a * 1.0f + c * .22f + f * .14f, .016f + a * 1.15f + c * .55f + f * .62f};
  }
  ME V3 env(V3 o, V3 d, vi primary) const {
    vi ok; vf t = ground(o, d, ok);
    V3 s = sky(o, d);
    // lights for the small gate
    V3 e = g.env(o, d, I(0));
    s = sel(primary, s, s + e * .8f);
    if (!any(ok)) return s;
    V3 c = v3(ctr[0], ctr[1], ctr[2]);
    V3 p = o + d * t; V3 n = (p - c) * (1.f / WR);
    // plane coordinates that keep lengths near the middle: angle from the foot of a point ahead of the viewer
    float a0 = prm(10, .62f);
    vf X = vatan2(n.x, vsqrt(n.y * n.y + n.z * n.z)) * WR, Z = vatan2(n.z, n.y) * WR;
    vf u = X * cosf(a0) + Z * sinf(a0), v = -X * sinf(a0) + Z * cosf(a0);
    const float CELL = 3.4f;
    vf cu = u * (1 / CELL), cv = v * (1 / CELL), iu = vfloor(cu), iv = vfloor(cv), fu = cu - iu - .5f, fv = cv - iv - .5f;
    vf far = vexp(t * -.018f);
    // rounded cushion of glass in each cell
    vf qx = vabs(fu) - .33f, qy = vabs(fv) - .33f; vf r = len2(mx(qx, F(0.f)), mx(qy, F(0.f))) + mn(mx(qx, qy), F(0.f)) - .13f;  // <0 inside, border at 0
    vf edge = smooth(-.12f, -.005f, r), gap = smooth(-.006f, .012f, r);
    vf gx = sel(qx > qy, vsign(fu), F(0.f)), gy = sel(qx > qy, F(0.f), vsign(fv));
    vi cor = (qx > 0.f) & (qy > 0.f); vf il = 1.f / mx(len2(qx, qy), F(1e-4f)); gx = sel(cor, vsign(fu) * qx * il, gx); gy = sel(cor, vsign(fv) * qy * il, gy);
    vf slope = edge * edge * .42f * (1.f - gap); vf sx = gx * slope + fu * .05f, sy = gy * slope + fv * .05f;
    V3 tx = norm(cross(v3(0, 0, -1), n)); tx = sel(dot(tx, v3(1, 0, 0)) < 0.f, -tx, tx); V3 tz = cross(tx, n); tz = sel(tz.z < 0.f, -tz, tz);
    V3 tu = tx * cosf(a0) + tz * sinf(a0), tv = tz * cosf(a0) - tx * sinf(a0);
    vf id = iu * 17.13f + iv * 57.31f; vf h1 = hash1(id), h2 = hash1(id + 7.7f), h3 = hash1(id + 21.3f);
    sx = sx + (h1 - .5f) * .035f; sy = sy + (h2 - .5f) * .035f;     // no two lie quite level
    V3 m = norm(n + (tu * sx + tv * sy) * (.25f + .75f * far));
    vf cs = sat(-dot(d, m)); vf f5 = 1.f - cs; f5 = f5 * f5 * f5 * f5 * f5; vf fr = .04f + .85f * f5;
    V3 rd = reflect(d, m);
    V3 R = sky(p, rd) + bridges(p, rd, F(FAR_), .004f) * 1.5f;
    // the light of the gate on the glass: a long glitter
    V3 L = -p; vf ll = length(L); V3 ld = L * (1.f / ll); vf ca = dot(rd, ld);
    vf sp = vexp((ca - 1.f) * 900.f) * 14.f + vexp((ca - 1.f) * 90.f) * 2.2f + vexp((ca - 1.f) * 14.f) * .28f;
    vf calm = .30f + .70f * smooth(18.f, 60.f, t); sp = sp * mix(F(1.f), calm, edge); // the borders close to the viewer stay quiet
    vf df = sat(dot(m, ld)) * 60.f / (ll * ll + 60.f);
    // studio strip high above, only a faint sheen on the cushions
    vf st = vexp(-(rd.y - .80f) * (rd.y - .80f) * 60.f) * .35f;
    V3 col = R * fr;
    col += V3{sp * .55f, sp * .95f, sp * 1.1f} * (fr * 1.6f + .01f);
    col += V3{st * .10f, st * .5f, st} * fr;
    vf depthGlass = (1.f - edge) * .5f + .5f;
    col += V3{.0010f + df * .010f, .0050f + df * .10f, .022f + df * .26f} * depthGlass;
    // light in the joints
    vf w = .010f + .00004f * t; vf ln = vexp(-(mn(.5f - vabs(fu), .5f - vabs(fv)) * mn(.5f - vabs(fu), .5f - vabs(fv))) / (w * w));
    vf halo = vexp((mn(.5f - vabs(fu), .5f - vabs(fv))) * -14.f);
    vf near_ = 40.f / (ll + 25.f); vf amp = (.16f + .55f * near_ * near_) * vexp(t * -.006f);
    // runs of brighter light on some joints
    vf hu = hash1(vround(cu) * 3.7f + 1.f), hv = hash1(vround(cv) * 5.3f + 2.f);
    vf pu = fract(cv * (1 / 9.f) + hu * 7.f), pv = fract(cu * (1 / 11.f) + hv * 5.f);
    vf onU = sel(vabs(cu - vround(cu)) < .06f, F(1.f), F(0.f)) * sel(hu > .60f, F(1.f), F(0.f)) * pu * pu * pu * pu, onV = sel(vabs(cv - vround(cv)) < .06f, F(1.f), F(0.f)) * sel(hv > .60f, F(1.f), F(0.f)) * pv * pv * pv * pv;
    vf run = mx(onU, onV); vi ac = sel(onU > onV, hu, hv) > .90f;
    vf li = ln * amp;
    col += V3{li * .06f, li * .55f, li * .95f} + V3{halo * amp * .004f, halo * amp * .035f, halo * amp * .11f};
    vf rl = ln * run * 1.5f * vexp(t * -.010f); col += sel(ac, V3{rl * .45f, rl * .95f, rl * .03f}, V3{rl * .25f, rl * .95f, rl * 1.15f});
    // a few cushions are lit from below
    vf lit = sel(h3 > .955f, F(1.f), F(0.f)) * (1.f - gap) * (.35f + .65f * edge) * vexp(t * -.012f) * h1; col += V3{lit * .01f, lit * .13f, lit * .26f};
    // a fine lattice of light dots in some of them
    vf du = fract(cu * 11.f) - .5f, dv = fract(cv * 11.f) - .5f; vf grade = sel(h1 > .5f, fu + .5f, .5f - fv);
    vf dot_ = smooth(.055f, -.055f, len2(du, dv) - .36f * vsqrt(sat(grade * 1.15f - .1f))) * sel(h3 < .30f, F(1.f), F(0.f)) * (1.f - gap) * (1.f - edge) * vexp(t * -.022f);
    col += V3{dot_ * .003f, dot_ * .036f, dot_ * .078f};
    // air between
    vf hz = 1.f - vexp(t * -.010f); hz = hz * hz; V3 hs = sky(o, norm(d + n * .002f)); col = col * (1.f - hz * .55f) + V3{hz * .004f, hz * .05f, hz * .14f} * (.35f + .65f * vexp((1.f - dot(d, norm(-o))) * -4.f));
    return sel(ok, col, s);
  }
};
