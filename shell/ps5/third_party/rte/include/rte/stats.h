/*
 * RTE - Runtime Texture Enhancement
 * Copyright (C) 2026 Press5elect
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Additional terms (GPL-3.0 section 7(b)): keep the attribution "RTE by Press5elect"; see NOTICE.
 *
 * RTEStats: the counters an adapter puts in its periodic log line (OGBox's 10 s "texture
 * upscaling" line has the same ones) and, later, the GPU timings the Vulkan backend measures.
 */
#ifndef RTE_STATS_H
#define RTE_STATS_H

#include <cstdint>

namespace rte {

struct Stats {
    std::uint32_t made = 0;         /* images made */
    std::uint32_t madeBlock = 0;    /* of them in a BC format */
    std::uint64_t madePx = 0;       /* their level 0's texels */
    std::uint32_t reused = 0;       /* textures linked to an image another texture had made */
    std::uint32_t evicted = 0;      /* images that went for the budget */
    std::uint32_t reverted = 0;     /* textures redefined with other texels while linked */
    std::uint32_t failed = 0;       /* textures not enhanced (plan or image failed) */
    std::uint32_t deferred = 0;     /* frame ends cut short: no room or no slot */
    /* Config::spread, and Esr */
    std::uint32_t upgraded = 0;     /* edge-filter images replaced by the configured filter's */
    std::uint32_t upFailed = 0;     /* upgrades that could not be made: the edge filter's image stays */
    std::uint32_t netBegun = 0;     /* Esr networks begun */
    std::uint32_t netCancelled = 0; /* networks let go: their texture or image changed */
    std::uint64_t netTexels = 0;    /* network layers recorded, in source texels */
    std::uint32_t partBegun = 0;    /* images over the frame's budget begun in bands (spread) */
    std::uint32_t partCancelled = 0;/* of them let go: their texels made or not drawn any more */
};

} // namespace rte

#endif
