/*
 * RTE - Runtime Texture Enhancement
 * Copyright (C) 2026 Press5elect
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Additional terms (GPL-3.0 section 7(b)): keep the attribution "RTE by Press5elect"; see NOTICE.
 *
 * RTE's C interface, for adapters written in C (OGBox's renderer, hakuX's vk/draw.c). The same
 * objects as the C++ headers (rte/scheduler.h is the reference for what each call does), behind an
 * opaque context. One thread (the emulator's render thread) calls everything; nothing is locked.
 */
#ifndef RTE_RTE_C_H
#define RTE_RTE_C_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct RteContext RteContext;

enum { RTE_FMT_RGBA8 = 0, RTE_FMT_BC1 = 1, RTE_FMT_BC2 = 2, RTE_FMT_BC3 = 3 };
enum { RTE_CLS_UNKNOWN = 0, RTE_CLS_COLOUR, RTE_CLS_DATA, RTE_CLS_TEXT, RTE_CLS_PIXELART };
enum { RTE_ALGO_EDGE_LANCZOS2 = 0, RTE_ALGO_LANCZOS3 = 1, RTE_ALGO_EASU = 2, RTE_ALGO_EASU_RCAS = 3, RTE_ALGO_FSRCNN = 4,
       RTE_ALGO_ESR = 5, RTE_ALGO_XBRZ = 6 };

typedef struct RteTextureDesc {
    uint32_t w, h, depth, levels, faces;
    uint8_t fmt;            /* RTE_FMT_* */
    uint8_t cls;            /* RTE_CLS_* */
    bool replacement, non_colour, ready;
} RteTextureDesc;

typedef struct RtePlan {
    uint32_t factor, shift, w, h, levels;
    uint64_t bytes;
    uint8_t fmt, algo;
} RtePlan;

typedef struct RteJob {
    uint32_t id, entry, wrap;
    uint64_t key;
    RtePlan plan;
} RteJob;

typedef struct RteExecutor {
    void *user;
    bool (*can_make)(void *user);
    void (*evicted)(void *user, uint32_t entry);
    bool (*make)(void *user, const RteJob *job);
} RteExecutor;

typedef struct RteStats {
    uint32_t made, made_block, reused, evicted, reverted, failed, deferred;
    uint64_t made_px;
    uint32_t images;        /* entries held now */
    uint64_t bytes, budget; /* their bytes, and the budget */
} RteStats;

/* A description with the defaults (1 level, 1 face, depth 1, RGBA8, unknown class, ready) */
void rte_desc_init(RteTextureDesc *d);

/* A context for objects ids 0..objects-1, its config from name=value settings (rte/config.h
 * config_set's names) over the defaults; NULL when a setting is rejected (*bad its index) */
RteContext *rte_create(uint32_t objects, const char *const *names, const char *const *values, unsigned n,
                       unsigned *bad);
void rte_destroy(RteContext *c);

/* The factor (0: off), and the config's other words the adapter needs */
unsigned rte_factor(const RteContext *c);
uint32_t rte_entries(const RteContext *c);
uint64_t rte_frame(const RteContext *c);
/* EasuRcas's sharpness, AMD's stops (rte_vk_create takes it) */
float rte_sharpness_stops(const RteContext *c);

void rte_defined(RteContext *c, uint32_t id, uint64_t key, const RteTextureDesc *d);
void rte_describe(RteContext *c, uint32_t id, const RteTextureDesc *d);
void rte_released(RteContext *c, uint32_t id);
/* The entry to sample (>= 0), or -1: its own texture */
int rte_touched(RteContext *c, uint32_t id, uint8_t clamp);
/* True when an image was attempted (the adapter's recorded state is then lost) */
bool rte_frame_end(RteContext *c, const RteExecutor *x);

/* The counters since the last reset, and the cache's state now */
void rte_stats(RteContext *c, RteStats *out, bool reset);

/* NC_HLE_TEXUP's and NC_HLE_TEXUP_MIB's readings (rte/config.h) */
unsigned rte_parse_factor(const char *s);
uint64_t rte_parse_budget_mib(const char *s, uint64_t fallback);
/* An emulator switch's filter name ("algo": edge-lanczos2, lanczos3, easu, easu-rcas, fsrcnn, esr,
 * xbrz): its
 * RTE_ALGO_*, or -1 for any other text; and a sharpness in AMD's stops (0..8), fallback for any
 * other text. The same reading as rte_create's settings. */
int rte_parse_algo(const char *s);
float rte_parse_sharpness_stops(const char *s, float fallback);

/* The filters' CPU references (rte/reference.h) */
void rte_edge_lanczos2(const uint8_t *src, uint32_t w, uint32_t h, unsigned f, unsigned wrap, uint8_t *dst);
void rte_lanczos3(const uint8_t *src, uint32_t w, uint32_t h, unsigned f, unsigned wrap, uint8_t *dst);

#ifdef __cplusplus
}
#endif

#endif
