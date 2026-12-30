// Makes models small: finds what nobody can see, and leaves out points where the shape stays the same.
#include <algorithm>
#include <cmath>
#include <vector>
#include "meshoptimizer/meshoptimizer.h"
extern "C" {
// Distance of n places to a closed smooth model, negative inside, and the direction away from it.
void away(const float* v, const unsigned* idx, int nt, const float* p, int n, float* dist, float* dir, float* place) {
    for (int k = 0; k < n; k++) {
        const float* q = p + 3 * k; float best = 1e30f, bn[3]{0, 1, 0}, bp[3]{};
        for (int t = 0; t < nt; t++) {
            const float *a = v + 6 * idx[3 * t], *b = v + 6 * idx[3 * t + 1], *c = v + 6 * idx[3 * t + 2]; float ab[3], ac[3], ap[3], bpv[3], cp[3]; for (int i = 0; i < 3; i++) ab[i] = b[i] - a[i], ac[i] = c[i] - a[i], ap[i] = q[i] - a[i], bpv[i] = q[i] - b[i], cp[i] = q[i] - c[i];
            auto dot = [](const float* x, const float* y) { return x[0] * y[0] + x[1] * y[1] + x[2] * y[2]; };
            float d1 = dot(ab, ap), d2 = dot(ac, ap), d3 = dot(ab, bpv), d4 = dot(ac, bpv), d5 = dot(ab, cp), d6 = dot(ac, cp), u, w;
            float vc = d1 * d4 - d3 * d2, vb = d5 * d2 - d1 * d6, va = d3 * d6 - d5 * d4;
            if (d1 <= 0 && d2 <= 0) u = w = 0; else if (d3 >= 0 && d4 <= d3) u = 1, w = 0; else if (d6 >= 0 && d5 <= d6) u = 0, w = 1;
            else if (vc <= 0 && d1 >= 0 && d3 <= 0) u = d1 / (d1 - d3), w = 0; else if (vb <= 0 && d2 >= 0 && d6 <= 0) u = 0, w = d2 / (d2 - d6);
            else if (va <= 0 && d4 - d3 >= 0 && d5 - d6 >= 0) w = (d4 - d3) / ((d4 - d3) + (d5 - d6)), u = 1 - w; else { float s = va + vb + vc; if (std::fabs(s) < 1e-12f) continue; u = vb / s; w = vc / s; }
            float c0[3], e[3]; for (int i = 0; i < 3; i++) c0[i] = a[i] + u * ab[i] + w * ac[i], e[i] = q[i] - c0[i]; float l = dot(e, e);
            if (l < best) { best = l; for (int i = 0; i < 3; i++) bp[i] = e[i], bn[i] = a[3 + i] * (1 - u - w) + b[3 + i] * u + c[3 + i] * w; }
        }
        float l = std::sqrt(best), s = bp[0] * bn[0] + bp[1] * bn[1] + bp[2] * bn[2], m = std::sqrt(bn[0] * bn[0] + bn[1] * bn[1] + bn[2] * bn[2]) + 1e-9f; dist[k] = s < 0 ? -l : l; for (int i = 0; i < 3; i++) dir[3 * k + i] = bn[i] / m, place[3 * k + i] = q[i] - bp[i];
    }
}
// One picture for each direction: the kind of thing seen (0 nothing, else kind[t]) and its normal. Triangles are drawn from both sides, those from behind as kind 3 if they are hair.
void look(const float* v, const unsigned* idx, int nt, const unsigned char* kind, const float* dirs, int views, int size, unsigned char* what, float* nor) {
    std::vector<float> z(size * size);
    for (int k = 0; k < views; k++) {
        const float* d = dirs + 3 * k; float x[3]{d[2], 0, -d[0]}; float l = std::hypot(x[0], x[2]); x[0] /= l; x[2] /= l; float u[3]{d[1] * x[2] - d[2] * x[1], d[2] * x[0] - d[0] * x[2], d[0] * x[1] - d[1] * x[0]};
        std::fill(z.begin(), z.end(), -1e9f); const float s = size / 120.f; unsigned char* W = what + k * size * size; float* N = nor + 3 * k * size * size;
        for (int t = 0; t < nt; t++) {
            float p[3][3]; const float* n[3];
            for (int c = 0; c < 3; c++) { const float* q = v + 6 * idx[t * 3 + c]; n[c] = q + 3; float w[3]{q[0], q[1] - 25, q[2]}; p[c][0] = (w[0] * x[0] + w[1] * x[1] + w[2] * x[2]) * s + size / 2.f; p[c][1] = (w[0] * u[0] + w[1] * u[1] + w[2] * u[2]) * s + size / 2.f; p[c][2] = w[0] * d[0] + w[1] * d[1] + w[2] * d[2]; }
            float A = (p[1][0] - p[0][0]) * (p[2][1] - p[0][1]) - (p[1][1] - p[0][1]) * (p[2][0] - p[0][0]); if (std::fabs(A) < 1e-9f) continue;
            if (kind[t] == 2 && A < 0) continue;
            int x0 = std::max(0, (int)std::ceil(std::min({p[0][0], p[1][0], p[2][0]}) - .5f)), x1 = std::min(size - 1, (int)std::floor(std::max({p[0][0], p[1][0], p[2][0]}) - .5f)), y0 = std::max(0, (int)std::ceil(std::min({p[0][1], p[1][1], p[2][1]}) - .5f)), y1 = std::min(size - 1, (int)std::floor(std::max({p[0][1], p[1][1], p[2][1]}) - .5f));
            for (int j = y0; j <= y1; j++) for (int i = x0; i <= x1; i++) {
                float X = i + .5f, Y = j + .5f, e0 = ((p[1][0] - X) * (p[2][1] - Y) - (p[1][1] - Y) * (p[2][0] - X)) / A, e1 = ((p[2][0] - X) * (p[0][1] - Y) - (p[2][1] - Y) * (p[0][0] - X)) / A, e2 = 1 - e0 - e1;
                if (e0 < 0 || e1 < 0 || e2 < 0) continue; float Z = e0 * p[0][2] + e1 * p[1][2] + e2 * p[2][2]; int o = j * size + i; if (Z <= z[o]) continue;
                z[o] = Z; W[o] = kind[t] == 1 && A < 0 ? 3 : kind[t]; float m[3], q = 1e-9f; for (int c = 0; c < 3; c++) m[c] = e0 * n[0][c] + e1 * n[1][c] + e2 * n[2][c], q += m[c] * m[c]; q = 1 / std::sqrt(q); for (int c = 0; c < 3; c++) N[o * 3 + c] = m[c] * q;
            }
        }
    }
}
// v: n points of 6 floats (place, normal); a: na more values for each point that should stay as they are, w: how much they count. Returns the number of indices left.
int slim(const float* v, int n, const float* a, int na, const float* w, const unsigned* idx, int ni, unsigned* out, float error, const unsigned char* lock, int target, float* got) {
    return (int)meshopt_simplifyWithAttributes(out, idx, ni, v, n, 24, a, 4 * na, w, na, lock, target, error, meshopt_SimplifyErrorAbsolute, got);
}
// Looks at the model from many sides, and counts for each triangle the pixels of its front and its back that are seen. The first `other` triangles only hide what is behind them.
void seen(const float* v, const unsigned* idx, int nt, int other, int views, int size, float low, int* front, int* back) {
    std::vector<int> F(nt), B(nt);
#pragma omp parallel if (nt > 100000)
    {
        std::vector<float> z(size * size); std::vector<int> id(size * size); std::vector<int> f(nt), b(nt);
#pragma omp for schedule(dynamic)
        for (int k = 0; k < views; k++) {
            float y = low + (1 - low) * (k + .5f) / views, r = std::sqrt(std::max(0.f, 1 - y * y)), a = 2.399963f * k;
            float d[3]{r * std::sin(a), y, r * std::cos(a)}; float x[3]{d[2], 0, -d[0]}; float l = std::hypot(x[0], x[2]); if (l < 1e-6f) x[0] = 1, x[2] = 0, l = 1; x[0] /= l; x[2] /= l;
            float u[3]{d[1] * x[2] - d[2] * x[1], d[2] * x[0] - d[0] * x[2], d[0] * x[1] - d[1] * x[0]};
            std::fill(z.begin(), z.end(), -1e9f); std::fill(id.begin(), id.end(), 0); const float s = size / 130.f;
            for (int t = 0; t < nt; t++) {
                float p[3][3];
                for (int c = 0; c < 3; c++) { const float* q = v + 6 * idx[t * 3 + c]; float w[3]{q[0], q[1] - 25, q[2]}; p[c][0] = (w[0] * x[0] + w[1] * x[1] + w[2] * x[2]) * s + size / 2.f; p[c][1] = (w[0] * u[0] + w[1] * u[1] + w[2] * u[2]) * s + size / 2.f; p[c][2] = w[0] * d[0] + w[1] * d[1] + w[2] * d[2]; }
                float A = (p[1][0] - p[0][0]) * (p[2][1] - p[0][1]) - (p[1][1] - p[0][1]) * (p[2][0] - p[0][0]); if (std::fabs(A) < 1e-9f) continue;
                int x0 = std::max(0, (int)std::ceil(std::min({p[0][0], p[1][0], p[2][0]}) - .5f)), x1 = std::min(size - 1, (int)std::floor(std::max({p[0][0], p[1][0], p[2][0]}) - .5f)), y0 = std::max(0, (int)std::ceil(std::min({p[0][1], p[1][1], p[2][1]}) - .5f)), y1 = std::min(size - 1, (int)std::floor(std::max({p[0][1], p[1][1], p[2][1]}) - .5f));
                for (int j = y0; j <= y1; j++) for (int i = x0; i <= x1; i++) {
                    float X = i + .5f, Y = j + .5f, e0 = ((p[1][0] - X) * (p[2][1] - Y) - (p[1][1] - Y) * (p[2][0] - X)) / A, e1 = ((p[2][0] - X) * (p[0][1] - Y) - (p[2][1] - Y) * (p[0][0] - X)) / A, e2 = 1 - e0 - e1;
                    if (e0 < 0 || e1 < 0 || e2 < 0) continue; float Z = e0 * p[0][2] + e1 * p[1][2] + e2 * p[2][2]; int o = j * size + i; if (Z > z[o]) { z[o] = Z; id[o] = A > 0 ? t + 1 : -t - 1; }
                }
            }
            for (int q : id) if (q > 0) f[q - 1]++; else if (q < 0) b[-q - 1]++;
        }
#pragma omp critical
        for (int t = 0; t < nt; t++) F[t] += f[t], B[t] += b[t];
    }
    for (int t = other; t < nt; t++) front[t - other] = F[t], back[t - other] = B[t];
}
}
