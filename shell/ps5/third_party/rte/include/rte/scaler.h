/*
 * RTE - Runtime Texture Enhancement
 * Copyright (C) 2026 Press5elect
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Additional terms (GPL-3.0 section 7(b)): keep the attribution "RTE by Press5elect"; see NOTICE.
 * Additional terms (GPL-3.0 section 7(b)): keep the attribution "OGBox by Press5elect" for the
 * plan taken from OGBox's tex/texup.h and vk/draw.c; see NOTICE.
 *
 * AdaptiveScaler: the image a texture gets.
 *
 * The plan is OGBox's (tex/texup.h hle_texup_plan, vk/draw.c up_make): the factor halves until
 * the image's sides fit maxSide; the image's level s = log2(f) is the game's level 0, its levels
 * s.. the game's levels, as many as a full chain of the image has room for; its bytes are RGBA8's,
 * or the game's block format's when the source is BC1-3 and keepBlockFormat is on.
 *
 * 6x (not OGBox's): the factor is not a power of two, so no level of the image is the game's
 * size. Its levels are level 0 and two halvings (6x, 3x, 1.5x), none of the game's levels is
 * copied, and the image is RGBA8 whatever the game's format. When its sides do not fit maxSide,
 * 6x falls back to 4x, then halves as before. plan_exact() tells the two kinds apart.
 *
 * With Config::adaptive on (off by default), one rule is added: a 4x (or 6x) image that does not
 * fit in the budget's free bytes (Pressure) is planned at the next factor down (6x: 4x, then 2x)
 * instead of evicting others for it. Nothing
 * else is adaptive yet: rules that need a console's measurements (GPU time, queue backlog) come
 * with the Vulkan backend and are not guessed here.
 */
#ifndef RTE_SCALER_H
#define RTE_SCALER_H

#include "rte/config.h"
#include "rte/types.h"

#include <cstdint>

namespace rte {

struct Plan {
    std::uint32_t factor = 0;   /* 2, 4 or 6 */
    std::uint32_t shift = 0;    /* log2(factor): the image's level that is the game's level 0
                                   (6x: 2, the halvings after level 0; no level is the game's) */
    std::uint32_t w = 0, h = 0; /* the image's level 0 */
    std::uint32_t levels = 0;   /* the image's levels */
    std::uint64_t bytes = 0;    /* its GPU bytes in fmt */
    Format fmt = Format::RGBA8; /* the image's storage */
    Algo algo = Algo::EdgeLanczos2;
};

/* The memory the budget has left, for the adaptive rule */
struct Pressure {
    std::uint64_t budget = 0;   /* Config::budget, or less if the device reports less */
    std::uint64_t used = 0;     /* bytes of images held now */
};

/* Whether the image's level `shift` is the game's level 0, the game's levels copied below it and
 * a BC source's format kept (rte/vk.h): every factor but 6, so that any other factor plans
 * exactly as OGBox's hle_texup_plan does (tests/parity) */
inline bool plan_exact(const Plan &p)
{
    return p.factor != 6;
}

/* A BC block's bytes (0 for RGBA8): hle_texbc_block_bytes */
std::uint32_t block_bytes(Format f);

/* One level's bytes: blocks for BC (hle_texbc_level_bytes), 4 a texel for RGBA8 */
std::uint64_t level_bytes(Format f, std::uint32_t w, std::uint32_t h);

/* hle_texup_plan, exactly, for 2x and 4x (6x as above): false when no image (factor under 2 after halving, a side under
 * minSide, no levels). The bytes are RGBA8's. */
bool plan_size(std::uint32_t w, std::uint32_t h, std::uint32_t levels, unsigned f, const Config &c, Plan *p);

/* The whole plan for an eligible texture (rte/classifier.h): its size, its format and bytes,
 * the algorithm; the adaptive rule when on. False: no image. */
bool choose(const TextureDesc &d, const Config &c, const Pressure &pr, Plan *p);

} // namespace rte

#endif
