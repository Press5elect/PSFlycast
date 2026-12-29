/*
 * RTE - Runtime Texture Enhancement
 * Copyright (C) 2026 Press5elect
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Additional terms (GPL-3.0 section 7(b)): keep the attribution "RTE by Press5elect"; see NOTICE.
 * Additional terms (GPL-3.0 section 7(b)): keep the attribution "OGBox by Press5elect" for the
 * defaults and limits taken from OGBox's tex/texup.h; see NOTICE.
 *
 * RTEConfig: every setting, with OGBox's texture upscaling's values (tex/texup.h) as defaults,
 * so an adapter that sets only the factor gets exactly what OGBox does today. Off by default:
 * the emulator's own textures are the accurate picture, enhancement is the user's choice.
 */
#ifndef RTE_CONFIG_H
#define RTE_CONFIG_H

#include "rte/types.h"

#include <cstdint>

namespace rte {

struct Config {
    unsigned factor = 0;                    /* 0 (off), 2, 4 or 6 (6: not OGBox's): NC_HLE_TEXUP */
    bool keepBlockFormat = true;            /* BC textures' images in their own format: NC_HLE_TEXUP_BC */
    std::uint64_t budget = 1024ull << 20;   /* GPU bytes of images: HLE_TEXUP_BUDGET_MIB, NC_HLE_TEXUP_MIB */
    std::uint32_t minSide = 16;             /* HLE_TEXUP_MIN_SIDE */
    std::uint32_t maxSide = 2048;           /* HLE_TEXUP_MAX_SIDE: an image's largest side */
    std::uint32_t stableFrames = 60;        /* HLE_TEXUP_STABLE */
    std::uint32_t recentFrames = 2;         /* sampled within this many frames to be made */
    std::uint32_t entries = 1024;           /* HLE_TEXUP_ENTRIES: images at once */
    std::uint64_t framePx = 8u << 20;       /* HLE_TEXUP_FRAME_PX: image texels made a frame */
    std::uint32_t frameJobs = 16;           /* HLE_TEXUP_FRAME_N: images made a frame */
    Algo algo = Algo::EdgeLanczos2;
    float sharpnessStops = 1.0f;            /* EasuRcas: RCAS's sharpness in AMD's stops (0 the
                                               sharpest, each stop half as sharp): 1, OGBox's
                                               FSR1 default ("medium") */
    bool adaptive = false;                  /* AdaptiveScaler's memory rule (rte/scaler.h); off:
                                               the plan is OGBox's exactly */
    /* Spread (TextureScheduler, OGBox's NC_HLE_RTE_SPREAD): with Fsrcnn or Esr, a texture's image
     * is made by EdgeLanczos2 first, and the filter's in its place later, in frames that make no new
     * image, within spreadMs of GPU time a frame (the executor's learnt cost); Esr's network's
     * layers over several frames (Executor::netBegin, netStep). Off: the filter's image at once,
     * in one recording. */
    bool spread = false;
    float spreadMs = 2.0f;                  /* 0.5 .. 8 (NC_HLE_RTE_SPREAD_MS) */
};

/* NC_HLE_TEXUP's reading: 2, 4 or 6, anything else 0 (hle_texup_parse, with 6 added) */
unsigned parse_factor(const char *s);

/* NC_HLE_TEXUP_MIB's reading: 64..4096 MiB, anything else the default (hle_texup_budget) */
std::uint64_t parse_budget_mib(const char *s, std::uint64_t fallback = 1024ull << 20);

/* One setting by name ("factor", "keep_block_format", "budget_mib", "stable_frames",
 * "recent_frames", "entries", "frame_px", "frame_jobs",
 * "algo" (edge-lanczos2 | lanczos3 | easu | easu-rcas | fsrcnn | esr), "sharpness_stops" (0..8),
 * "adaptive", "min_side", "max_side", "spread", "spread_ms" (0.5..8)). False: an unknown name or a value out of range, and the
 * config is left as it was. */
bool config_set(Config &c, const char *name, const char *value);

/* Whether the config is usable (ranges that the cache and planner rely on) */
bool config_valid(const Config &c);

} // namespace rte

#endif
