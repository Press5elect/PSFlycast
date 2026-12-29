/*
 * RTE - Runtime Texture Enhancement
 * Copyright (C) 2026 Press5elect
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Additional terms (GPL-3.0 section 7(b)): keep the attribution "RTE by Press5elect"; see NOTICE.
 *
 * The Vulkan backend's C interface (rte/vk.h is the reference for what each call does), for
 * adapters written in C (OGBox's renderer). The emulator keeps its device, queue and command
 * buffers: RTE records into cb, never submits, never waits, and hands everything a recorded
 * command may still use to retire.
 */
#ifndef RTE_RTE_VK_H
#define RTE_RTE_VK_H

#include "rte/rte_c.h"

#include <stddef.h>
#include <vulkan/vulkan.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct RteVk RteVk;

/* Handles to destroy once the GPU has finished every submission recorded so far: each that is
 * not VK_NULL_HANDLE, a view before its image, memory after its image or buffer */
typedef struct RteVkRetired {
    VkImageView view;
    VkImage image;
    VkBuffer buffer;
    VkDeviceMemory memory;
    VkDescriptorPool pool;
} RteVkRetired;

typedef struct RteVkHost {
    PFN_vkGetInstanceProcAddr get_instance_proc_addr;
    VkInstance instance;
    VkPhysicalDevice physical_device;
    VkDevice device;
    uint32_t queue_family;
    /* the device's functions (an emulator's wrappers); NULL: vkGetDeviceProcAddr */
    PFN_vkVoidFunction (*device_proc)(void *user, const char *name);
    VkPipelineCache pipeline_cache;
    void (*retire)(void *user, const RteVkRetired *r);  /* required */
    void (*log)(void *user, const char *line);          /* optional */
    void *user;
    /* nonzero: shaderFloat16 is enabled on the device and FSRCNN runs in half precision (rte/vk.h
     * Host::float16); 0: in 32 bits */
    uint32_t float16;
} RteVkHost;

typedef struct RteVkSource {
    VkImage image;
    VkImageView view;       /* every level, as the game's draws sample it */
    VkFormat format;
    uint32_t w, h, levels;
    VkImageLayout layout;   /* kept */
} RteVkSource;

/* NULL when the device cannot (why: the reason, if why_len) */
RteVk *rte_vk_create(const RteVkHost *h, uint32_t entries, float sharpness_stops, char *why, size_t why_len);
/* With the device idle */
void rte_vk_destroy(RteVk *v);
/* The capabilities, one line each through RteVkHost::log (for the boot log) */
void rte_vk_log_caps(const RteVk *v);

/* Record job's image into cb (outside any render pass): false, nothing recorded, when it cannot */
bool rte_vk_make(RteVk *v, VkCommandBuffer cb, const RteJob *job, const RteVkSource *src);
/* Real-ESRGAN (RTE_ALGO_ESR) spread over frames (rte/vk.h Backend::netBegin): begin records its
 * first layer (0: it cannot), step up to `layers` more and returns how many are left; once none
 * are, rte_vk_make_net makes the job's image from it (the same source and wrap) and uses it up;
 * cancel lets it go */
uint32_t rte_vk_net_begin(RteVk *v, VkCommandBuffer cb, const RteVkSource *src, unsigned wrap);
uint32_t rte_vk_net_step(RteVk *v, VkCommandBuffer cb, uint32_t net, uint32_t layers);
void rte_vk_net_cancel(RteVk *v, uint32_t net);
bool rte_vk_make_net(RteVk *v, VkCommandBuffer cb, const RteJob *job, const RteVkSource *src, uint32_t net);
/* The entry's image goes (retired) */
void rte_vk_evict(RteVk *v, uint32_t entry);
/* The entry's image, view and shift; false: none. A 6x image (the job's plan.factor 6) has no
 * level of the game's size: its size and levels are the plan's w, h and levels */
bool rte_vk_entry(const RteVk *v, uint32_t entry, VkImage *image, VkImageView *view, uint32_t *shift);
/* After rte_frame_end, every frame (the frame's timestamps) */
void rte_vk_finish_frame(RteVk *v, VkCommandBuffer cb);
/* The latest measured frame's GPU time for RTE's images, ms; < 0 none yet */
double rte_vk_gpu_ms(const RteVk *v);
/* The measured frames since the last call with reset (rte/vk.h Backend::gpuStats): their count,
 * GPU time (sum and the longest), images and level-0 texels; each filter's GPU time per output
 * texel, learnt from frames that used it alone (ns_per_px[RTE_ALGO_*], < 0 not yet) */
typedef struct RteVkGpuStats {
    uint32_t frames;
    double ms_sum, ms_max;
    uint64_t jobs, px;
    double ns_per_px[8];
    uint64_t net_units;         /* Esr network layers recorded, in source texels */
    double ns_per_net_unit;     /* one layer's GPU time a source texel; < 0 not learnt yet */
} RteVkGpuStats;
void rte_vk_gpu_stats(RteVk *v, RteVkGpuStats *out, int reset);

#ifdef __cplusplus
}
#endif

#endif
