/*
 * RTE - Runtime Texture Enhancement
 * Copyright (C) 2026 Press5elect
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Additional terms (GPL-3.0 section 7(b)): keep the attribution "RTE by Press5elect"; see NOTICE.
 *
 * Real-ESRGAN's compact network (rte/reference.h esr) on the CPU, the reference the shaders match.
 * The network is Real-ESRGAN's SRVGGNetCompact with its released weights realesr-general-x4v3
 * (xinntao/Real-ESRGAN, BSD-3-Clause, licenses/Real-ESRGAN-LICENSE.txt); this code is RTE's own.
 */
#include <cmath>
#include <cstring>

#include "rte/reference.h"
#include "reference_internal.h"

namespace rte {

namespace {

#include "esr_weights.inc"
static_assert(rte_esr_words_count == kEsrWords, "the embedded weights are the network's layout");

int b64(char c)
{
    return c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52
           : c == '+' ? 62 : c == '/' ? 63 : -1;
}

/* the words as floats, each layer [tap][in][out] (the pairs' halves in order), then bias, slope */
struct Net {
    std::vector<float> v;
    Net()
    {
        const std::vector<std::uint32_t> &w = esr_words();
        v.resize(w.size() * 2);
        for (std::size_t i = 0; i < w.size(); i++) {
            v[2 * i] = half_to_float((std::uint16_t)(w[i] & 0xFFFFu));
            v[2 * i + 1] = half_to_float((std::uint16_t)(w[i] >> 16));
        }
    }
};

const Net &net()
{
    static const Net n;
    return n;
}

std::uint32_t at(std::int64_t q, std::uint32_t n, bool wrap)
{
    return wrap ? (std::uint32_t)(((q % n) + n) % n) : (std::uint32_t)(q < 0 ? 0 : q >= n ? n - 1 : q);
}

/* one layer: in (w x h x ci) -> out (w x h x co); w0 its floats ([tap][ci][co], co bias, co slope
 * when act) */
void conv(const std::vector<float> &in, std::uint32_t w, std::uint32_t h, unsigned ci, unsigned co, unsigned wrap,
          const float *wt, bool act, std::vector<float> &out)
{
    out.assign((std::size_t)w * h * co, 0.0f);
    const float *bias = wt + 9 * ci * co, *slope = bias + co;
    std::vector<float> acc(co);
    for (std::uint32_t y = 0; y < h; y++) {
        for (std::uint32_t x = 0; x < w; x++) {
            for (unsigned o = 0; o < co; o++) {
                acc[o] = bias[o];
            }
            for (int ky = 0; ky < 3; ky++) {
                const std::uint32_t sy = at((std::int64_t)y + ky - 1, h, (wrap & 2u) != 0);
                for (int kx = 0; kx < 3; kx++) {
                    const std::uint32_t sx = at((std::int64_t)x + kx - 1, w, (wrap & 1u) != 0);
                    const float *px = &in[((std::size_t)sy * w + sx) * ci];
                    const float *tw = wt + (std::size_t)(ky * 3 + kx) * ci * co;
                    for (unsigned c = 0; c < ci; c++) {
                        const float a = px[c];
                        const float *wr = tw + (std::size_t)c * co;
                        for (unsigned o = 0; o < co; o++) {
                            acc[o] += wr[o] * a;
                        }
                    }
                }
            }
            float *q = &out[((std::size_t)y * w + x) * co];
            for (unsigned o = 0; o < co; o++) {
                q[o] = act && acc[o] < 0.0f ? acc[o] * slope[o] : acc[o];
            }
        }
    }
}

float catmull(float t, int k)
{
    /* Catmull-Rom's weight of tap k (-1..2) at the fraction t */
    const float t2 = t * t, t3 = t2 * t;
    switch (k) {
    case -1: return 0.5f * (-t3 + 2.0f * t2 - t);
    case 0: return 0.5f * (3.0f * t3 - 5.0f * t2 + 2.0f);
    case 1: return 0.5f * (-3.0f * t3 + 4.0f * t2 + t);
    default: return 0.5f * (t3 - t2);
    }
}

} // namespace

const std::vector<std::uint32_t> &esr_words()
{
    static const std::vector<std::uint32_t> w = [] {
        std::vector<std::uint8_t> bytes;
        bytes.reserve(rte_esr_words_count * 4);
        unsigned acc = 0;
        int bits = 0;
        for (const char *c = rte_esr_base64; *c; c++) {
            const int v = b64(*c);
            if (v < 0) {
                continue;
            }
            acc = (acc << 6) | (unsigned)v;
            bits += 6;
            if (bits >= 8) {
                bits -= 8;
                bytes.push_back((std::uint8_t)(acc >> bits));
            }
        }
        std::vector<std::uint32_t> out(rte_esr_words_count, 0);
        for (std::size_t i = 0; i < out.size() && 4 * i + 3 < bytes.size(); i++) {
            out[i] = (std::uint32_t)bytes[4 * i] | (std::uint32_t)bytes[4 * i + 1] << 8 |
                     (std::uint32_t)bytes[4 * i + 2] << 16 | (std::uint32_t)bytes[4 * i + 3] << 24;
        }
        return out;
    }();
    return w;
}

void esr_premul_rgb(const std::uint8_t *src, std::uint32_t w, std::uint32_t h, float *rgb)
{
    for (std::size_t i = 0; i < (std::size_t)w * h; i++) {
        const float a = src[4 * i + 3] / 255.0f;
        for (int k = 0; k < 3; k++) {
            rgb[3 * i + k] = src[4 * i + k] / 255.0f * a;
        }
    }
}

void esr_net(const float *rgb, std::uint32_t w, std::uint32_t h, unsigned wrap, float *out)
{
    const float *v = net().v.data();
    std::vector<float> a(rgb, rgb + (std::size_t)w * h * 3), b;
    conv(a, w, h, 3, kEsrFeat, wrap, v, true, b);
    std::size_t o = 2 * kEsrL0Words;
    for (unsigned k = 0; k < kEsrBody; k++) {
        conv(b, w, h, kEsrFeat, kEsrFeat, wrap, v + o, true, a);
        std::swap(a, b);
        o += 2 * kEsrLayerWords;
    }
    const unsigned S = kEsrScale, co = 3 * S * S;
    conv(b, w, h, kEsrFeat, co, wrap, v + 2 * kEsrLastAt, false, a);
    const std::uint32_t ow = w * S;
    for (std::uint32_t y = 0; y < h; y++) {
        for (std::uint32_t x = 0; x < w; x++) {
            const float *q = &a[((std::size_t)y * w + x) * co];
            for (unsigned c = 0; c < 3; c++) {
                for (unsigned i = 0; i < S; i++) {
                    for (unsigned j = 0; j < S; j++) {
                        out[(((std::size_t)y * S + i) * ow + x * S + j) * 3 + c] =
                            q[c * S * S + i * S + j] + rgb[((std::size_t)y * w + x) * 3 + c];
                    }
                }
            }
        }
    }
}

void esr_sample(const float *n, std::uint32_t w, std::uint32_t h, unsigned f, unsigned wrap, std::uint32_t ox,
                std::uint32_t oy, float rgb[3])
{
    const std::uint32_t nw = w * kEsrScale, nh = h * kEsrScale;
    const auto texel = [&](std::int64_t x, std::int64_t y, int k) {
        return n[((std::size_t)at(y, nh, (wrap & 2u) != 0) * nw + at(x, nw, (wrap & 1u) != 0)) * 3 + k];
    };
    for (int k = 0; k < 3; k++) {
        if (f == 4) {
            rgb[k] = texel(ox, oy, k);
        } else if (f == 2) {
            rgb[k] = 0.25f * (texel(2 * ox, 2 * oy, k) + texel(2 * ox + 1, 2 * oy, k) + texel(2 * ox, 2 * oy + 1, k) +
                              texel(2 * ox + 1, 2 * oy + 1, k));
        } else {                        /* 6: Catmull-Rom at (o + 0.5) 2/3 - 0.5 */
            const float ux = ((float)ox + 0.5f) * (2.0f / 3.0f) - 0.5f, uy = ((float)oy + 0.5f) * (2.0f / 3.0f) - 0.5f;
            const float bx = std::floor(ux), by = std::floor(uy), tx = ux - bx, ty = uy - by;
            float s = 0.0f;
            for (int j = -1; j <= 2; j++) {
                float r = 0.0f;
                for (int i = -1; i <= 2; i++) {
                    r += catmull(tx, i) * texel((std::int64_t)bx + i, (std::int64_t)by + j, k);
                }
                s += catmull(ty, j) * r;
            }
            rgb[k] = s;
        }
    }
}

void esr_merge(const std::uint8_t *src, std::uint32_t w, std::uint32_t h, unsigned f, unsigned wrap, const float *n,
               std::uint8_t *dst)
{
    const std::size_t ow = (std::size_t)w * f;
    for (std::uint32_t oy = 0; oy < h * f; oy++) {
        for (std::uint32_t ox = 0; ox < w * f; ox++) {
            float r[4], cn[4], c[3];
            edge_lanczos2_texel(src, w, h, f, wrap, ox, oy, r, cn);
            esr_sample(n, w, h, f, wrap, ox, oy, c);
            for (int k = 0; k < 3; k++) {
                r[k] = std::fmin(std::fmax(c[k], 0.0f), r[3]);
            }
            edge_lanczos2_store(r, cn, dst + 4 * (oy * ow + ox));
        }
    }
}

void esr(const std::uint8_t *src, std::uint32_t w, std::uint32_t h, unsigned f, unsigned wrap, std::uint8_t *dst)
{
    std::vector<float> rgb((std::size_t)w * h * 3), n((std::size_t)w * h * kEsrScale * kEsrScale * 3);
    esr_premul_rgb(src, w, h, rgb.data());
    esr_net(rgb.data(), w, h, wrap, n.data());
    esr_merge(src, w, h, f, wrap, n.data(), dst);
}

} // namespace rte
