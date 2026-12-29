/*
 * RTE - Runtime Texture Enhancement
 * Copyright (C) 2026 Press5elect
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Additional terms (GPL-3.0 section 7(b)): keep the attribution "RTE by Press5elect"; see NOTICE.
 *
 * TextureIdentity: the rules for content keys. The adapters hash with their emulator's own
 * function (OGBox: hle_texpack_key, XXH3 seeded with format, levels and size; Crux2:
 * GSTextureCache::HashCacheKey); these helpers only keep the keys valid and fold extra state in
 * the way OGBox's decoder already does (pb/pbres.c, the alpha-coverage key).
 */
#ifndef RTE_IDENTITY_H
#define RTE_IDENTITY_H

#include "rte/types.h"

namespace rte {

constexpr std::uint64_t kGoldenRatio64 = 0x9E3779B97F4A7C15ull;

/* A key that is never 0 (0 means "no key"): hle_texpack_key's `k | !k` */
constexpr Key key_nonzero(Key k)
{
    return k | static_cast<Key>(k == 0);
}

/* k with state s folded in (a different reading of the same texels gets its own image), as
 * pbres.c does for alpha coverage: k ^ golden * s, never 0. s == 0 leaves k as it is. */
constexpr Key key_with(Key k, std::uint64_t s)
{
    return key_nonzero(k ^ (kGoldenRatio64 * s));
}

/* Two 64-bit halves of a wider key (Crux2's HashCacheKey) folded into one */
constexpr Key key_fold(std::uint64_t a, std::uint64_t b)
{
    return key_nonzero(a ^ (b * kGoldenRatio64 + (a << 6) + (a >> 2)));
}

} // namespace rte

#endif
