/*
 * RTE - Runtime Texture Enhancement
 * Copyright (C) 2026 Press5elect
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Additional terms (GPL-3.0 section 7(b)): keep the attribution "RTE by Press5elect"; see NOTICE.
 * Additional terms (GPL-3.0 section 7(b)): keep the attribution "OGBox by Press5elect" for the
 * plan taken from OGBox's tex/texup.h and vk/draw.c; see NOTICE.
 */
#include "rte/scaler.h"

#include "rte/classifier.h"

namespace rte {

std::uint32_t block_bytes(Format f)
{
    return f == Format::BC1 ? 8u : f == Format::RGBA8 ? 0u : 16u;
}

std::uint64_t level_bytes(Format f, std::uint32_t w, std::uint32_t h)
{
    if (f == Format::RGBA8) {
        return static_cast<std::uint64_t>(w) * h * 4;
    }
    return static_cast<std::uint64_t>((w + 3) / 4) * ((h + 3) / 4) * block_bytes(f);
}

bool plan_size(std::uint32_t w, std::uint32_t h, std::uint32_t levels, unsigned f, const Config &c, Plan *p)
{
    while (f > 1 && (w * f > c.maxSide || h * f > c.maxSide)) {
        f = f == 6 ? 4 : f / 2;         /* 6x falls back to 4x, the next factor that is exact */
    }
    if (f < 2 || w < c.minSide || h < c.minSide || !levels) {
        return false;
    }
    p->factor = f;
    p->shift = f >= 4 ? 2 : 1;
    p->w = w * f;
    p->h = h * f;
    std::uint32_t full = 1;
    for (std::uint32_t m = p->w > p->h ? p->w : p->h; m > 1; m >>= 1) {
        full++;
    }
    if (!plan_exact(*p)) {
        /* 6x: no level of the image is the game's size, so none of the game's levels is copied;
         * level 0 and two halvings (6x, 3x, 1.5x), every one at least the game's size */
        p->levels = p->shift + 1 < full ? p->shift + 1 : full;
    } else {
        p->levels = p->shift + levels < full ? p->shift + levels : full;
    }
    p->fmt = Format::RGBA8;
    p->bytes = 0;
    for (std::uint32_t l = 0; l < p->levels; l++) {
        const std::uint64_t lw = p->w >> l ? p->w >> l : 1, lh = p->h >> l ? p->h >> l : 1;
        p->bytes += lw * lh * 4;
    }
    return true;
}

namespace {

bool plan_at(const TextureDesc &d, const Config &c, unsigned f, Plan *p)
{
    if (!plan_size(d.w, d.h, d.levels, f, c, p)) {
        return false;
    }
    p->algo = c.algo;
    if (c.keepBlockFormat && d.fmt != Format::RGBA8 && plan_exact(*p)) {
        p->fmt = d.fmt;                 /* (vk/draw.c up_make: the bytes in blocks) */
        p->bytes = 0;
        for (std::uint32_t l = 0; l < p->levels; l++) {
            const std::uint32_t lw = p->w >> l ? p->w >> l : 1, lh = p->h >> l ? p->h >> l : 1;
            p->bytes += level_bytes(p->fmt, lw, lh);
        }
    }
    return true;
}

} // namespace

bool choose(const TextureDesc &d, const Config &c, const Pressure &pr, Plan *p)
{
    if (classify(d, c) != Verdict::Eligible || !plan_at(d, c, c.factor, p)) {
        return false;
    }
    if (c.adaptive && p->factor >= 4) {
        const std::uint64_t free = pr.budget > pr.used ? pr.budget - pr.used : 0;
        /* 6x tries 4x, then 2x; 4x tries 2x */
        for (unsigned f = p->factor == 6 ? 4u : 2u; p->bytes > free && f >= 2; f /= 2) {
            Plan lower;
            if (plan_at(d, c, f, &lower)) {
                *p = lower;
            }
        }
    }
    return true;
}

} // namespace rte
