/*
 * RTE - Runtime Texture Enhancement
 * FidelityFX Super Resolution 1.0 (EASU and RCAS): AMD's ffx_fsr1.h FsrEasuF and FsrRcasF (the
 * 32-bit paths), by way of OGBox's GLSL ports (shaders/glsl/ogbox/fsr1.frag, rcas.frag).
 * Copyright (c) 2021 Advanced Micro Devices, Inc. All rights reserved. MIT (licenses/FidelityFX-FSR-LICENSE.txt).
 * RTE's changes: Copyright (C) 2026 Press5elect
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Additional terms (GPL-3.0 section 7(b)): keep the attributions "RTE by Press5elect" and
 * "OGBox by Press5elect"; see NOTICE.
 *
 * The CPU references of shaders/easu.comp and shaders/rcas.comp, statement for statement (see
 * rte/reference.h). Built with -ffp-contract=off (CMakeLists.txt).
 */
#include "rte/reference.h"

#include <cmath>
#include <cstring>
#include <vector>

namespace rte {

namespace {

struct V4 {
    float v[4];
};

int addr(int x, int n, bool wrap)
{
    if (wrap) {
        return ((x % n) + n) % n;
    }
    return x < 0 ? 0 : x >= n ? n - 1 : x;
}

const std::uint8_t *texel(const std::uint8_t *src, std::uint32_t w, std::uint32_t h, unsigned wrap, int x, int y)
{
    const int ax = addr(x, (int)w, (wrap & 1) != 0), ay = addr(y, (int)h, (wrap & 2) != 0);
    return src + 4 * ((std::size_t)ay * w + (std::size_t)ax);
}

/* a tap, premultiplied */
V4 tap(const std::uint8_t *src, std::uint32_t w, std::uint32_t h, unsigned wrap, int x, int y)
{
    const std::uint8_t *s = texel(src, w, h, wrap, x, y);
    const float a = s[3] / 255.0f;
    return V4{ { s[0] / 255.0f * a, s[1] / 255.0f * a, s[2] / 255.0f * a, a } };
}

float luma(const V4 &c)
{
    return c.v[2] * 0.5f + (c.v[0] * 0.5f + c.v[1]);
}

void easu_set(float dir[2], float &len, const float pp[2], int which, float lA, float lB, float lC, float lD,
              float lE)
{
    float w = 0.0f;
    if (which == 0) {
        w = (1.0f - pp[0]) * (1.0f - pp[1]);
    }
    if (which == 1) {
        w = pp[0] * (1.0f - pp[1]);
    }
    if (which == 2) {
        w = (1.0f - pp[0]) * pp[1];
    }
    if (which == 3) {
        w = pp[0] * pp[1];
    }
    const float dc = lD - lC, cb = lC - lB;
    float lenX = std::fmax(std::fabs(dc), std::fabs(cb));
    lenX = 1.0f / std::fmax(lenX, 1.0f / 65536.0f);
    const float dirX = lD - lB;
    dir[0] += dirX * w;
    lenX = std::fmin(std::fmax(std::fabs(dirX) * lenX, 0.0f), 1.0f);
    lenX *= lenX;
    len += lenX * w;
    const float ec = lE - lC, ca = lC - lA;
    float lenY = std::fmax(std::fabs(ec), std::fabs(ca));
    lenY = 1.0f / std::fmax(lenY, 1.0f / 65536.0f);
    const float dirY = lE - lA;
    dir[1] += dirY * w;
    lenY = std::fmin(std::fmax(std::fabs(dirY) * lenY, 0.0f), 1.0f);
    lenY *= lenY;
    len += lenY * w;
}

void easu_tap(float aC[4], float &aW, float ox, float oy, const float dir[2], const float len[2], float lob,
              float clp, const V4 &c)
{
    float vx = ox * dir[0] + oy * dir[1], vy = ox * -dir[1] + oy * dir[0];
    vx *= len[0];
    vy *= len[1];
    const float d2 = std::fmin(vx * vx + vy * vy, clp);
    float wB = 2.0f / 5.0f * d2 - 1.0f;
    float wA = lob * d2 - 1.0f;
    wB *= wB;
    wA *= wA;
    wB = 25.0f / 16.0f * wB - (25.0f / 16.0f - 1.0f);
    const float wt = wB * wA;
    for (int k = 0; k < 4; k++) {
        aC[k] += c.v[k] * wt;
    }
    aW += wt;
}

/* easu.comp's main before the store: the premultiplied result, and the nearest source texel */
V4 easu_texel(const std::uint8_t *src, std::uint32_t w, std::uint32_t h, unsigned f, unsigned wrap,
              std::uint32_t ox, std::uint32_t oy, const std::uint8_t **nearest)
{
    float pp[2] = { ((float)ox + 0.5f) / (float)f - 0.5f, ((float)oy + 0.5f) / (float)f - 0.5f };
    const float fpx = std::floor(pp[0]), fpy = std::floor(pp[1]);
    pp[0] -= fpx;
    pp[1] -= fpy;
    const int x = (int)fpx, y = (int)fpy;
    const V4 bC = tap(src, w, h, wrap, x, y - 1), cC = tap(src, w, h, wrap, x + 1, y - 1);
    const V4 eC = tap(src, w, h, wrap, x - 1, y), fC = tap(src, w, h, wrap, x, y);
    const V4 gC = tap(src, w, h, wrap, x + 1, y), hC = tap(src, w, h, wrap, x + 2, y);
    const V4 iC = tap(src, w, h, wrap, x - 1, y + 1), jC = tap(src, w, h, wrap, x, y + 1);
    const V4 kC = tap(src, w, h, wrap, x + 1, y + 1), lC = tap(src, w, h, wrap, x + 2, y + 1);
    const V4 nC = tap(src, w, h, wrap, x, y + 2), oC = tap(src, w, h, wrap, x + 1, y + 2);
    const float bL = luma(bC), cL = luma(cC), eL = luma(eC), fL = luma(fC), gL = luma(gC), hL = luma(hC);
    const float iL = luma(iC), jL = luma(jC), kL = luma(kC), lL = luma(lC), nL = luma(nC), oL = luma(oC);
    float dir[2] = { 0.0f, 0.0f }, len = 0.0f;
    easu_set(dir, len, pp, 0, bL, eL, fL, gL, jL);
    easu_set(dir, len, pp, 1, cL, fL, gL, hL, kL);
    easu_set(dir, len, pp, 2, fL, iL, jL, kL, nL);
    easu_set(dir, len, pp, 3, gL, jL, kL, lL, oL);
    const float d2x = dir[0] * dir[0], d2y = dir[1] * dir[1];
    float dirR = d2x + d2y;
    const bool zro = dirR < 1.0f / 32768.0f;
    dirR = 1.0f / std::sqrt(std::fmax(dirR, 1.0f / 32768.0f));
    dirR = zro ? 1.0f : dirR;
    dir[0] = zro ? 1.0f : dir[0];
    dir[0] *= dirR;
    dir[1] *= dirR;
    len = len * 0.5f;
    len *= len;
    const float stretch = (dir[0] * dir[0] + dir[1] * dir[1]) /
                          std::fmax(std::fmax(std::fabs(dir[0]), std::fabs(dir[1])), 1.0f / 65536.0f);
    const float len2[2] = { 1.0f + (stretch - 1.0f) * len, 1.0f - 0.5f * len };
    const float lob = 0.5f + ((1.0f / 4.0f - 0.04f) - 0.5f) * len;
    const float clp = 1.0f / lob;
    V4 mn, mx;
    for (int k = 0; k < 4; k++) {
        mn.v[k] = std::fmin(std::fmin(fC.v[k], gC.v[k]), std::fmin(jC.v[k], kC.v[k]));
        mx.v[k] = std::fmax(std::fmax(fC.v[k], gC.v[k]), std::fmax(jC.v[k], kC.v[k]));
    }
    float aC[4] = { 0, 0, 0, 0 }, aW = 0.0f;
    easu_tap(aC, aW, 0.0f - pp[0], -1.0f - pp[1], dir, len2, lob, clp, bC);
    easu_tap(aC, aW, 1.0f - pp[0], -1.0f - pp[1], dir, len2, lob, clp, cC);
    easu_tap(aC, aW, -1.0f - pp[0], 1.0f - pp[1], dir, len2, lob, clp, iC);
    easu_tap(aC, aW, 0.0f - pp[0], 1.0f - pp[1], dir, len2, lob, clp, jC);
    easu_tap(aC, aW, 0.0f - pp[0], 0.0f - pp[1], dir, len2, lob, clp, fC);
    easu_tap(aC, aW, -1.0f - pp[0], 0.0f - pp[1], dir, len2, lob, clp, eC);
    easu_tap(aC, aW, 1.0f - pp[0], 1.0f - pp[1], dir, len2, lob, clp, kC);
    easu_tap(aC, aW, 2.0f - pp[0], 1.0f - pp[1], dir, len2, lob, clp, lC);
    easu_tap(aC, aW, 2.0f - pp[0], 0.0f - pp[1], dir, len2, lob, clp, hC);
    easu_tap(aC, aW, 1.0f - pp[0], 0.0f - pp[1], dir, len2, lob, clp, gC);
    easu_tap(aC, aW, 1.0f - pp[0], 2.0f - pp[1], dir, len2, lob, clp, oC);
    easu_tap(aC, aW, 0.0f - pp[0], 2.0f - pp[1], dir, len2, lob, clp, nC);
    V4 r;
    for (int k = 0; k < 4; k++) {
        r.v[k] = std::fmin(mx.v[k], std::fmax(mn.v[k], aC[k] / aW));
    }
    *nearest = texel(src, w, h, wrap, x + (pp[0] >= 0.5f ? 1 : 0), y + (pp[1] >= 0.5f ? 1 : 0));
    return r;
}

/* the unpremultiplied byte texel the shaders store */
void store(const V4 &r, const std::uint8_t *nearest, std::uint8_t *q)
{
    float o[4];
    for (int k = 0; k < 3; k++) {
        o[k] = r.v[3] > 1.0f / 512.0f ? std::fmin(r.v[k] / r.v[3], 1.0f) : nearest[k] / 255.0f;
    }
    o[3] = r.v[3];
    for (int k = 0; k < 4; k++) {
        const float c = std::fmin(std::fmax(o[k], 0.0f), 1.0f);
        q[k] = (std::uint8_t)std::lrint(c * 255.0f);
    }
}

float lobe_of(float mn4, float mx4, float e)
{
    const float lo = mx4 > 0.0f ? -(std::fmin(mn4, e) * (1.0f / (4.0f * mx4))) : -1.0f;
    const float hi = mn4 < 1.0f ? (1.0f - std::fmax(mx4, e)) * (1.0f / (4.0f * mn4 - 4.0f)) : -1.0f;
    return std::fmax(lo, hi);
}

} // namespace

std::uint16_t half_from_float(float v)
{
    std::uint32_t u;
    std::memcpy(&u, &v, 4);
    const std::uint32_t sign = (u >> 16) & 0x8000u;
    const std::uint32_t ex = (u >> 23) & 0xFFu;
    std::uint32_t man = u & 0x7FFFFFu;
    if (ex == 0xFFu) {
        return (std::uint16_t)(sign | 0x7C00u | (man ? 0x200u : 0u));
    }
    const int e = (int)ex - 127 + 15;
    if (e >= 31) {
        return (std::uint16_t)(sign | 0x7C00u);
    }
    if (e <= 0) {                       /* a subnormal half, or zero */
        if (e < -10) {
            return (std::uint16_t)sign;
        }
        man |= 0x800000u;
        const unsigned shift = (unsigned)(14 - e);
        std::uint32_t hm = man >> shift;
        const std::uint32_t rem = man & ((1u << shift) - 1u), halfway = 1u << (shift - 1u);
        if (rem > halfway || (rem == halfway && (hm & 1u))) {
            hm++;
        }
        return (std::uint16_t)(sign | hm);
    }
    std::uint32_t hv = (std::uint32_t)e << 10 | man >> 13;
    const std::uint32_t rem = man & 0x1FFFu;
    if (rem > 0x1000u || (rem == 0x1000u && (hv & 1u))) {
        hv++;                           /* may carry into the exponent, up to infinity: right */
    }
    return (std::uint16_t)(sign | hv);
}

float half_to_float(std::uint16_t h)
{
    const std::uint32_t sign = (std::uint32_t)(h & 0x8000u) << 16;
    const std::uint32_t ex = (h >> 10) & 31u, man = h & 0x3FFu;
    std::uint32_t u;
    if (ex == 0) {
        const float v = (float)man * (1.0f / 16777216.0f);
        std::memcpy(&u, &v, 4);
        u |= sign;
    } else if (ex == 31) {
        u = sign | 0x7F800000u | man << 13;
    } else {
        u = sign | (ex + 112u) << 23 | man << 13;
    }
    float v;
    std::memcpy(&v, &u, 4);
    return v;
}

void easu(const std::uint8_t *src, std::uint32_t w, std::uint32_t h, unsigned f, unsigned wrap, std::uint8_t *dst)
{
    for (std::uint32_t oy = 0; oy < h * f; oy++) {
        for (std::uint32_t ox = 0; ox < w * f; ox++) {
            const std::uint8_t *nearest;
            const V4 r = easu_texel(src, w, h, f, wrap, ox, oy, &nearest);
            store(r, nearest, dst + 4 * ((std::size_t)oy * w * f + ox));
        }
    }
}

void easu_rcas(const std::uint8_t *src, std::uint32_t w, std::uint32_t h, unsigned f, unsigned wrap, float con,
               std::uint8_t *dst)
{
    const std::uint32_t dw = w * f, dh = h * f;
    std::vector<V4> t((std::size_t)dw * dh);
    std::vector<const std::uint8_t *> near((std::size_t)dw * dh);
    for (std::uint32_t oy = 0; oy < dh; oy++) {
        for (std::uint32_t ox = 0; ox < dw; ox++) {
            const std::size_t i = (std::size_t)oy * dw + ox;
            V4 r = easu_texel(src, w, h, f, wrap, ox, oy, &near[i]);
            for (int k = 0; k < 4; k++) {   /* the rgba16f temporary */
                r.v[k] = half_to_float(half_from_float(r.v[k]));
            }
            t[i] = r;
        }
    }
    const auto at = [&](int x, int y) -> const V4 & {
        return t[(std::size_t)addr(y, (int)dh, (wrap & 2) != 0) * dw + (std::size_t)addr(x, (int)dw, (wrap & 1) != 0)];
    };
    const float limit = 0.25f - (1.0f / 16.0f);
    for (std::uint32_t oy = 0; oy < dh; oy++) {
        for (std::uint32_t ox = 0; ox < dw; ox++) {
            const int x = (int)ox, y = (int)oy;
            const V4 &b = at(x, y - 1), &d = at(x - 1, y), &e = at(x, y), &f4 = at(x + 1, y), &hh = at(x, y + 1);
            float mn4[4], mx4[4];
            for (int k = 0; k < 4; k++) {
                mn4[k] = std::fmin(std::fmin(b.v[k], d.v[k]), std::fmin(f4.v[k], hh.v[k]));
                mx4[k] = std::fmax(std::fmax(b.v[k], d.v[k]), std::fmax(f4.v[k], hh.v[k]));
            }
            float lobe = std::fmax(std::fmax(lobe_of(mn4[0], mx4[0], e.v[0]), lobe_of(mn4[1], mx4[1], e.v[1])),
                                   std::fmax(lobe_of(mn4[2], mx4[2], e.v[2]), lobe_of(mn4[3], mx4[3], e.v[3])));
            lobe = std::fmax(-limit, std::fmin(lobe, 0.0f)) * con;
            const float rcpL = 1.0f / (4.0f * lobe + 1.0f); /* exact, not APrxMedRcpF1 (rcas.comp) */
            V4 r;
            for (int k = 0; k < 4; k++) {
                const float c = (lobe * b.v[k] + lobe * d.v[k] + lobe * hh.v[k] + lobe * f4.v[k] + e.v[k]) * rcpL;
                r.v[k] = std::fmin(std::fmax(c, 0.0f), 1.0f);
            }
            store(r, near[(std::size_t)oy * dw + ox], dst + 4 * ((std::size_t)oy * dw + ox));
        }
    }
}

} // namespace rte
