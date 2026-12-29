/*
 * RTE - Runtime Texture Enhancement
 * Copyright (C) 2026 Press5elect
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Additional terms (GPL-3.0 section 7(b)): keep the attribution "RTE by Press5elect"; see NOTICE.
 * Additional terms (GPL-3.0 section 7(b)): keep the attribution "OGBox by Press5elect" for the
 * block encoder and decoder, OGBox's tex/texbc.h, ported here step for step; see NOTICE.
 *
 * The CPU reference of shaders/bc_encode.comp (rte/reference.h). The encoder (OGBox's, no
 * third-party code): a block's colours by the inset bounding box of its texels, the diagonal by
 * the signs of red's and blue's covariance with green (blue's with red's when green is flat), the
 * endpoints rounded to 5:6:5, each texel the nearest colour (ties to the lower index); BC1 with a
 * texel under alpha 128: three colours and transparent; BC2: 4-bit alpha, rounded; BC3: alpha
 * endpoints the block's largest and smallest, eight steps. Integer arithmetic only, so the GPU
 * gives the same words; the parity test checks these against OGBox's header itself.
 */
#include "rte/reference.h"

namespace rte {

namespace {

using Px = std::uint8_t[16][4];

std::uint32_t pack565(const int e[3])
{
    const std::uint32_t r = (std::uint32_t)(e[0] * 31 + 127) / 255, g = (std::uint32_t)(e[1] * 63 + 127) / 255,
                        b = (std::uint32_t)(e[2] * 31 + 127) / 255;
    return r << 11 | g << 5 | b;
}

void unpack565(std::uint32_t c, int o[3])
{
    const int r = (int)(c >> 11) & 31, g = (int)(c >> 5) & 63, b = (int)c & 31;
    o[0] = r << 3 | r >> 2;
    o[1] = g << 2 | g >> 4;
    o[2] = b << 3 | b >> 2;
}

void color(const Px &px, bool punch, std::uint32_t out[2])
{
    bool use[16];
    unsigned n = 0;
    int mn[3] = { 255, 255, 255 }, mx[3] = { 0, 0, 0 };
    for (unsigned i = 0; i < 16; i++) {
        use[i] = !punch || px[i][3] >= 128;
        if (use[i]) {
            n++;
            for (unsigned k = 0; k < 3; k++) {
                mn[k] = px[i][k] < mn[k] ? px[i][k] : mn[k];
                mx[k] = px[i][k] > mx[k] ? px[i][k] : mx[k];
            }
        }
    }
    const bool three = punch && n < 16;
    if (!n) {
        out[0] = 0;
        out[1] = 0xFFFFFFFFu;
        return;
    }
    int ce[3];
    for (unsigned k = 0; k < 3; k++) {
        ce[k] = (mn[k] + mx[k]) >> 1;
    }
    int crg = 0, cbg = 0, crb = 0;
    for (unsigned i = 0; i < 16; i++) {
        if (use[i]) {
            const int r = px[i][0] - ce[0], g = px[i][1] - ce[1], b = px[i][2] - ce[2];
            crg += r * g;
            cbg += b * g;
            crb += r * b;
        }
    }
    for (unsigned k = 0; k < 3; k++) {
        const int d = (mx[k] - mn[k]) >> 4;
        mn[k] += d;
        mx[k] -= d;
    }
    int e0[3] = { mx[0], mx[1], mx[2] }, e1[3] = { mn[0], mn[1], mn[2] };
    const bool flat_g = mx[1] == mn[1];
    if (!flat_g ? crg < 0 : false) {
        e0[0] = mn[0];
        e1[0] = mx[0];
    }
    if (!flat_g ? cbg < 0 : crb < 0) {
        e0[2] = mn[2];
        e1[2] = mx[2];
    }
    std::uint32_t c0 = pack565(e0), c1 = pack565(e1);
    if (three ? c0 > c1 : c0 < c1) {
        const std::uint32_t t = c0;
        c0 = c1;
        c1 = t;
    }
    int p[4][3];
    unpack565(c0, p[0]);
    unpack565(c1, p[1]);
    for (unsigned k = 0; k < 3; k++) {
        if (three) {
            p[2][k] = (p[0][k] + p[1][k]) / 2;
            p[3][k] = p[2][k];
        } else {
            p[2][k] = (2 * p[0][k] + p[1][k]) / 3;
            p[3][k] = (p[0][k] + 2 * p[1][k]) / 3;
        }
    }
    const unsigned ncol = c0 == c1 ? 1u : three ? 3u : 4u;
    std::uint32_t idx = 0;
    for (unsigned i = 0; i < 16; i++) {
        unsigned best = 0;
        if (!use[i]) {
            best = 3;
        } else {
            int bd = 0x7FFFFFFF;
            for (unsigned c = 0; c < ncol; c++) {
                const int dr = px[i][0] - p[c][0], dg = px[i][1] - p[c][1], db = px[i][2] - p[c][2];
                const int d = dr * dr + dg * dg + db * db;
                if (d < bd) {
                    bd = d;
                    best = c;
                }
            }
        }
        idx |= (std::uint32_t)best << (2 * i);
    }
    out[0] = c0 | c1 << 16;
    out[1] = idx;
}

void alpha4(const Px &px, std::uint32_t out[2])
{
    out[0] = out[1] = 0;
    for (unsigned i = 0; i < 16; i++) {
        out[i >> 3] |= (std::uint32_t)((px[i][3] * 15 + 127) / 255) << (4 * (i & 7));
    }
}

void alpha8(const Px &px, std::uint32_t out[2])
{
    int a0 = 0, a1 = 255;
    for (unsigned i = 0; i < 16; i++) {
        a0 = px[i][3] > a0 ? px[i][3] : a0;
        a1 = px[i][3] < a1 ? px[i][3] : a1;
    }
    int pal[8];
    pal[0] = a0;
    pal[1] = a1;
    for (int k = 2; k < 8; k++) {
        pal[k] = ((8 - k) * a0 + (k - 1) * a1) / 7;
    }
    const unsigned npal = a0 == a1 ? 1u : 8u;
    std::uint32_t lo = 0, hi = 0;
    for (unsigned i = 0; i < 16; i++) {
        unsigned best = 0;
        int bd = 256;
        for (unsigned k = 0; k < npal; k++) {
            const int d = px[i][3] > pal[k] ? px[i][3] - pal[k] : pal[k] - px[i][3];
            if (d < bd) {
                bd = d;
                best = k;
            }
        }
        const unsigned bit = 3 * i;
        if (bit < 32) {
            lo |= (std::uint32_t)best << bit;
            if (bit > 29) {
                hi |= (std::uint32_t)best >> (32 - bit);
            }
        } else {
            hi |= (std::uint32_t)best << (bit - 32);
        }
    }
    out[0] = (std::uint32_t)a0 | (std::uint32_t)a1 << 8 | (lo & 0xFFFFu) << 16;
    out[1] = lo >> 16 | hi << 16;
}

void block(unsigned kind, const Px &px, std::uint32_t out[4])
{
    if (kind == 1) {
        color(px, true, out);
        return;
    }
    if (kind == 2) {
        alpha4(px, out);
    } else {
        alpha8(px, out);
    }
    color(px, false, out + 2);
}

void decode(unsigned kind, const std::uint32_t w[4], Px &px)
{
    const std::uint32_t *cb = kind == 1 ? w : w + 2;
    const std::uint32_t c0 = cb[0] & 0xFFFF, c1 = cb[0] >> 16;
    int p[4][4];
    unpack565(c0, p[0]);
    unpack565(c1, p[1]);
    const bool three = kind == 1 && c0 <= c1;
    for (unsigned k = 0; k < 3; k++) {
        p[2][k] = three ? (p[0][k] + p[1][k]) / 2 : (2 * p[0][k] + p[1][k]) / 3;
        p[3][k] = three ? 0 : (p[0][k] + 2 * p[1][k]) / 3;
    }
    for (unsigned c = 0; c < 4; c++) {
        p[c][3] = three && c == 3 ? 0 : 255;
    }
    for (unsigned i = 0; i < 16; i++) {
        const unsigned ix = (cb[1] >> (2 * i)) & 3;
        for (unsigned k = 0; k < 4; k++) {
            px[i][k] = (std::uint8_t)p[ix][k];
        }
    }
    if (kind == 2) {
        for (unsigned i = 0; i < 16; i++) {
            px[i][3] = (std::uint8_t)(((w[i >> 3] >> (4 * (i & 7))) & 15) * 17);
        }
    } else if (kind == 3) {
        const int a0 = (int)(w[0] & 0xFF), a1 = (int)((w[0] >> 8) & 0xFF);
        const std::uint64_t bits = (std::uint64_t)(w[0] >> 16) | (std::uint64_t)w[1] << 16;
        for (unsigned i = 0; i < 16; i++) {
            const int k = (int)((bits >> (3 * i)) & 7);
            int a;
            if (k < 2) {
                a = k ? a1 : a0;
            } else if (a0 > a1) {
                a = ((8 - k) * a0 + (k - 1) * a1) / 7;
            } else {
                a = k == 6 ? 0 : k == 7 ? 255 : ((6 - k) * a0 + (k - 1) * a1) / 5;
            }
            px[i][3] = (std::uint8_t)a;
        }
    }
}

} // namespace

std::size_t bc_words(unsigned kind, std::uint32_t w, std::uint32_t h)
{
    return (std::size_t)((w + 3) / 4) * ((h + 3) / 4) * (kind == 1 ? 2u : 4u);
}

void bc_encode(unsigned kind, const std::uint8_t *src, std::uint32_t w, std::uint32_t h, std::uint32_t *words)
{
    const std::uint32_t bw = (w + 3) / 4, bh = (h + 3) / 4, n = kind == 1 ? 2u : 4u;
    for (std::uint32_t by = 0; by < bh; by++) {
        for (std::uint32_t bx = 0; bx < bw; bx++) {
            Px px;
            for (unsigned i = 0; i < 16; i++) {
                std::uint32_t x = bx * 4 + (i & 3), y = by * 4 + (i >> 2);
                x = x < w ? x : w - 1;
                y = y < h ? y : h - 1;
                for (unsigned k = 0; k < 4; k++) {
                    px[i][k] = src[4 * ((std::size_t)y * w + x) + k];
                }
            }
            std::uint32_t o[4];
            block(kind, px, o);
            for (unsigned k = 0; k < n; k++) {
                words[((std::size_t)by * bw + bx) * n + k] = o[k];
            }
        }
    }
}

void bc_decode(unsigned kind, const std::uint32_t *words, std::uint32_t w, std::uint32_t h, std::uint8_t *dst)
{
    const std::uint32_t bw = (w + 3) / 4, bh = (h + 3) / 4, n = kind == 1 ? 2u : 4u;
    for (std::uint32_t by = 0; by < bh; by++) {
        for (std::uint32_t bx = 0; bx < bw; bx++) {
            std::uint32_t wd[4] = { 0, 0, 0, 0 };
            for (unsigned k = 0; k < n; k++) {
                wd[k] = words[((std::size_t)by * bw + bx) * n + k];
            }
            Px px;
            decode(kind, wd, px);
            for (unsigned i = 0; i < 16; i++) {
                const std::uint32_t x = bx * 4 + (i & 3), y = by * 4 + (i >> 2);
                if (x < w && y < h) {
                    for (unsigned k = 0; k < 4; k++) {
                        dst[4 * ((std::size_t)y * w + x) + k] = px[i][k];
                    }
                }
            }
        }
    }
}

} // namespace rte
