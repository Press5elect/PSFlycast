/*
 * RTE - Runtime Texture Enhancement
 * Copyright (C) 2026 Press5elect
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Additional terms (GPL-3.0 section 7(b)): keep the attribution "RTE by Press5elect"; see NOTICE.
 * Additional terms (GPL-3.0 section 7(b)): keep the attribution "OGBox by Press5elect" for the
 * edge-directed filter taken from OGBox's tex/texup.h; see NOTICE.
 *
 * Built with -ffp-contract=off (CMakeLists.txt): the references must round as written, so a
 * compiler fusing a multiply and an add cannot change a byte against OGBox's C reference.
 */
#include "rte/reference.h"
#include "reference_internal.h"

#include <cmath>
#include <cstddef>

namespace rte {

namespace {

int wrap_or_clamp(int x, int n, bool wrap)
{
    if (wrap) {
        return ((x % n) + n) % n;
    }
    return x < 0 ? 0 : x >= n ? n - 1 : x;
}

} // namespace

float lanczos2(float r)
{
    if (r >= 2.0f) {
        return 0.0f;
    }
    if (r < 1.0e-4f) {
        return 1.0f;
    }
    const float x = 3.14159265f * r;
    return 2.0f * std::sin(x) * std::sin(0.5f * x) / (x * x);
}

float lanczos3(float x)
{
    const float a = std::fabs(x);
    if (a >= 3.0f) {
        return 0.0f;
    }
    if (a < 1.0e-4f) {
        return 1.0f;
    }
    const float p = 3.14159265f * a;
    return 3.0f * std::sin(p) * std::sin(p / 3.0f) / (p * p);
}

/* hle_texup_ref (OGBox, tex/texup.h), statement for statement: one output texel's premultiplied
 * result r (de-ringed) and the nearest source texel's colour cn, before the unpremultiply */
void edge_lanczos2_texel(const std::uint8_t *src, std::uint32_t w, std::uint32_t h, unsigned f, unsigned wrap,
                         std::uint32_t ox, std::uint32_t oy, float r[4], float cn[4])
{
    const float sx = ((float)ox + 0.5f) / (float)f - 0.5f, sy = ((float)oy + 0.5f) / (float)f - 0.5f;
    const float bx = std::floor(sx), by = std::floor(sy), fx = sx - bx, fy = sy - by;
    float c[16][4], pm[16][4], l[16];
    for (int j = 0; j < 4; j++) {
        for (int i = 0; i < 4; i++) {
            const int x = wrap_or_clamp((int)bx + i - 1, (int)w, (wrap & 1) != 0);
            const int y = wrap_or_clamp((int)by + j - 1, (int)h, (wrap & 2) != 0);
            const std::uint8_t *s = src + 4 * ((std::size_t)y * w + (std::size_t)x);
            float *t = c[j * 4 + i], *q = pm[j * 4 + i];
            for (int k = 0; k < 4; k++) {
                t[k] = s[k] / 255.0f;
            }
            q[0] = t[0] * t[3];
            q[1] = t[1] * t[3];
            q[2] = t[2] * t[3];
            q[3] = t[3];
            l[j * 4 + i] = 0.5f * (0.299f * q[0] + 0.587f * q[1] + 0.114f * q[2] + q[3]);
        }
    }
    float sxx = 0, syy = 0, sxy = 0;
    for (int k = 0; k < 4; k++) {
        const int i = 1 + (k & 1), j = 1 + (k >> 1);
        const float gx = 0.5f * (l[j * 4 + i + 1] - l[j * 4 + i - 1]);
        const float gy = 0.5f * (l[(j + 1) * 4 + i] - l[(j - 1) * 4 + i]);
        const float wk = ((k & 1) ? fx : 1.0f - fx) * ((k >> 1) ? fy : 1.0f - fy);
        sxx += wk * gx * gx;
        syy += wk * gy * gy;
        sxy += wk * gx * gy;
    }
    const float tr = sxx + syy, d = std::sqrt((sxx - syy) * (sxx - syy) + 4.0f * sxy * sxy);
    const float l1 = 0.5f * (tr + d);
    float nx = sxx >= syy ? 1.0f : 0.0f, ny = sxx >= syy ? 0.0f : 1.0f;
    if (std::fabs(sxy) > 1.0e-8f) {
        const float vx = sxy, vy = l1 - sxx, vl = std::sqrt(vx * vx + vy * vy);
        nx = vx / vl;
        ny = vy / vl;
    }
    float a = tr > 1.0e-8f ? d / tr : 0.0f;
    const float e = tr / 0.002f;    /* edge strength: smoothstep(0, 0.002, tr) */
    const float es = e >= 1.0f ? 1.0f : e * e * (3.0f - 2.0f * e);
    a = a * a * es;
    const float su = 1.0f, sv = 1.0f / (1.0f + a);
    float acc[4] = { 0, 0, 0, 0 }, ws = 0;
    for (int j = 0; j < 4; j++) {
        for (int i = 0; i < 4; i++) {
            const float dx = (float)(i - 1) - fx, dy = (float)(j - 1) - fy;
            const float u = (dx * nx + dy * ny) * su, v = (-dx * ny + dy * nx) * sv;
            const float wt = lanczos2(std::sqrt(u * u + v * v));
            for (int k = 0; k < 4; k++) {
                acc[k] += wt * pm[j * 4 + i][k];
            }
            ws += wt;
        }
    }
    static const int mid[4] = { 5, 6, 9, 10 };
    for (int k = 0; k < 4; k++) {
        float mn = pm[5][k], mx = pm[5][k];
        for (int m = 1; m < 4; m++) {
            mn = std::fmin(mn, pm[mid[m]][k]);
            mx = std::fmax(mx, pm[mid[m]][k]);
        }
        const float bl = (pm[5][k] * (1 - fx) + pm[6][k] * fx) * (1 - fy) +
                         (pm[9][k] * (1 - fx) + pm[10][k] * fx) * fy;
        r[k] = ws > 1.0e-4f ? acc[k] / ws : bl;
        r[k] = std::fmin(std::fmax(r[k], mn), mx);
    }
    const int near = (fy >= 0.5f ? 9 : 5) + (fx >= 0.5f ? 1 : 0);
    for (int k = 0; k < 4; k++) {
        cn[k] = c[near][k];
    }
}

/* an output texel from its premultiplied result, as hle_texup_ref writes it */
void edge_lanczos2_store(const float r[4], const float cn[4], std::uint8_t *q)
{
    float o[4];
    if (r[3] > 1.0f / 512.0f) {
        for (int k = 0; k < 3; k++) {
            o[k] = std::fmin(r[k] / r[3], 1.0f);
        }
    } else {
        for (int k = 0; k < 3; k++) {
            o[k] = cn[k];
        }
    }
    o[3] = r[3];
    for (int k = 0; k < 4; k++) {
        q[k] = (std::uint8_t)std::lrint(o[k] * 255.0f);
    }
}

void edge_lanczos2(const std::uint8_t *src, std::uint32_t w, std::uint32_t h, unsigned f, unsigned wrap,
                   std::uint8_t *dst)
{
    for (std::uint32_t oy = 0; oy < h * f; oy++) {
        for (std::uint32_t ox = 0; ox < w * f; ox++) {
            float r[4], cn[4];
            edge_lanczos2_texel(src, w, h, f, wrap, ox, oy, r, cn);
            edge_lanczos2_store(r, cn, dst + 4 * ((std::size_t)oy * w * f + ox));
        }
    }
}

void lanczos3_scale(const std::uint8_t *src, std::uint32_t w, std::uint32_t h, unsigned f, unsigned wrap,
                    std::uint8_t *dst)
{
    for (std::uint32_t oy = 0; oy < h * f; oy++) {
        const float sy = ((float)oy + 0.5f) / (float)f - 0.5f;
        const float by = std::floor(sy), fy = sy - by;
        float wy[6];
        for (int j = 0; j < 6; j++) {
            wy[j] = lanczos3((float)(j - 2) - fy);
        }
        for (std::uint32_t ox = 0; ox < w * f; ox++) {
            const float sx = ((float)ox + 0.5f) / (float)f - 0.5f;
            const float bx = std::floor(sx), fx = sx - bx;
            float wx[6];
            for (int i = 0; i < 6; i++) {
                wx[i] = lanczos3((float)(i - 2) - fx);
            }
            float acc[4] = { 0, 0, 0, 0 }, ws = 0;
            for (int j = 0; j < 6; j++) {
                const int y = wrap_or_clamp((int)by + j - 2, (int)h, (wrap & 2) != 0);
                for (int i = 0; i < 6; i++) {
                    const int x = wrap_or_clamp((int)bx + i - 2, (int)w, (wrap & 1) != 0);
                    const std::uint8_t *s = src + 4 * ((std::size_t)y * w + (std::size_t)x);
                    const float wt = wx[i] * wy[j], al = s[3] / 255.0f;
                    acc[0] += wt * (s[0] / 255.0f) * al;
                    acc[1] += wt * (s[1] / 255.0f) * al;
                    acc[2] += wt * (s[2] / 255.0f) * al;
                    acc[3] += wt * al;
                    ws += wt;
                }
            }
            float r[4];
            for (int k = 0; k < 4; k++) {
                r[k] = std::fmin(std::fmax(acc[k] / ws, 0.0f), 1.0f);
            }
            const int nx = wrap_or_clamp((int)bx + (fx >= 0.5f ? 1 : 0), (int)w, (wrap & 1) != 0);
            const int ny = wrap_or_clamp((int)by + (fy >= 0.5f ? 1 : 0), (int)h, (wrap & 2) != 0);
            const std::uint8_t *near = src + 4 * ((std::size_t)ny * w + (std::size_t)nx);
            float o[4];
            for (int k = 0; k < 3; k++) {
                o[k] = r[3] > 1.0f / 512.0f ? std::fmin(r[k] / r[3], 1.0f) : near[k] / 255.0f;
            }
            o[3] = r[3];
            std::uint8_t *q = dst + 4 * ((std::size_t)oy * w * f + ox);
            for (int k = 0; k < 4; k++) {
                q[k] = (std::uint8_t)std::lrint(o[k] * 255.0f);
            }
        }
    }
}

} // namespace rte
