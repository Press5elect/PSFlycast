/*
 * RTE - Runtime Texture Enhancement
 * Copyright (C) 2026 Press5elect
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Additional terms (GPL-3.0 section 7(b)): keep the attribution "RTE by Press5elect"; see NOTICE.
 * Additional terms (GPL-3.0 section 7(b)): keep the attribution "OGBox by Press5elect" for the
 * image making taken from OGBox's vk/draw.c (up_make, up_make_bc); see NOTICE.
 *
 * The Vulkan backend: makes the scheduler's images (rte/scheduler.h Job) on the emulator's own
 * device, recording into the emulator's own command buffer.
 *
 * Ownership. The emulator owns the instance, the device, the queue, every command buffer and the
 * destruction timeline; RTE borrows them. RTE never creates an instance, a device or a queue,
 * never submits, never waits (no fence, no vkQueueWaitIdle, no vkDeviceWaitIdle), and does not
 * load those functions. It creates on the borrowed device only its pipelines, layouts, sampler,
 * descriptor pools, query pool, FSRCNN's weights buffer (106 KB of weights and 30 KB of level
 * tables, device-local, made with the backend), and its images, views, buffers and their memory. Anything a
 * recorded command may still use goes to Host::retire, which destroys it once the GPU has
 * finished every submission recorded so far (OGBox's retire list); RTE frees nothing itself while
 * it runs. ~Backend destroys what is left at once: call it with the device idle.
 *
 * Recording. make() records one image into cb, outside any render pass: compute dispatches, the
 * copies and blits OGBox's up_make does, and the barriers between them; the image is ready for
 * any shader stage's sampled reads (SHADER_READ_ONLY_OPTIMAL) for every command after it in the
 * same queue. The first make() of a frame records one barrier first (all earlier commands'
 * writes before RTE's reads), so the game's textures may come from any earlier pass. The
 * pipeline and descriptor sets bound in cb are RTE's afterwards: the emulator binds its own again
 * (TextureScheduler::frameEnd returns true when that is needed). finishFrame() closes the frame
 * (its timestamps); call it after the scheduler's frameEnd, every frame.
 *
 * The images (as OGBox's up_make makes them; plan from rte/scaler.h, s = plan.shift):
 *  - RGBA8: level 0 the filter's at the factor; levels 1..s-1 level 0 halved by linear blits;
 *    levels s.. the game's levels texel for texel (copy_level).
 *  - BC1..BC3 (the game's own format, plan.fmt): levels 0..s-1 the filter's at factor / 2^l,
 *    encoded (bc_encode) into a buffer and copied into the level; levels s.. the game's blocks
 *    copied as they are.
 *  - 6x (not a power of two, rte/scaler.h): always RGBA8; level 0 the filter's at 6x, every other
 *    level the one above halved by linear blits; none of the game's levels.
 * The filter is plan.algo's: EdgeLanczos2, Lanczos3, Easu, EasuRcas (easu_premul into an
 * rgba16f image, then rcas with the configured sharpness), or Fsrcnn (fsrcnn into an r32f luma
 * image, at 6x x2 into one and x3 into another, then fsrcnn_merge). The first make() with Fsrcnn
 * records the weights' upload (vkCmdUpdateBuffer) into cb ahead of its passes; later frames' first
 * barrier orders their reads after it. Caps::fsrcnn false (no R32_SFLOAT storage image, too little
 * shared memory, no vkCmdUpdateBuffer): canMake refuses Fsrcnn, and the emulator's own pass
 * makes the image.
 * Esr (Real-ESRGAN's compact network, rte/reference.h esr): esr_first, 32 esr layers and esr_last
 * once at 4x (activations in a buffer of w h 256 bytes, the colour in an rgba16f image 4w x 4h),
 * then esr_merge for each level the filter makes; its weights' upload as Fsrcnn's. canMake refuses
 * a source over kEsrWholeTexels (its temporary memory; a finished network's up to kEsrMaxTexels)
 * and Caps::esr false.
 *
 * One thread (the emulator's render thread) calls everything.
 */
#ifndef RTE_VK_H
#define RTE_VK_H

#include "rte/scheduler.h"

#include <vulkan/vulkan.h>

#include <cstdint>
#include <memory>
#include <string>

namespace rte {
namespace vk {

/* Esr: the largest source of a network in steps over row bands (netWork with Caps::esrBands; its
 * activations 256 MiB), and of a network in one recording (make without a network, or netStep's
 * whole layers: 64 MiB) */
constexpr std::uint64_t kEsrMaxTexels = 1024u * 1024u;
constexpr std::uint64_t kEsrWholeTexels = 512u * 512u;

/* Handles for the emulator to destroy once the GPU has finished every submission recorded so
 * far: each that is not VK_NULL_HANDLE (a view before its image, memory after its image or
 * buffer) */
struct Retired {
    VkImageView view = VK_NULL_HANDLE;
    VkImage image = VK_NULL_HANDLE;
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkDescriptorPool pool = VK_NULL_HANDLE;
};

/* What RTE borrows */
struct Host {
    PFN_vkGetInstanceProcAddr getInstanceProcAddr = nullptr;
    VkInstance instance = VK_NULL_HANDLE;
    VkPhysicalDevice physicalDevice = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    std::uint32_t queueFamily = 0;          /* the family of the queue cb is submitted to */
    /* The device's functions; null: vkGetDeviceProcAddr. An emulator that wraps its command
     * recording (OGBox's batch wrapper) returns its wrappers for the vkCmd* names. */
    PFN_vkVoidFunction (*deviceProc)(void *user, const char *name) = nullptr;
    VkPipelineCache pipelineCache = VK_NULL_HANDLE;
    void (*retire)(void *user, const Retired *r) = nullptr;     /* required */
    void (*log)(void *user, const char *line) = nullptr;        /* optional: the boot log */
    void *user = nullptr;
    /* The emulator enabled shaderFloat16 (VkPhysicalDeviceVulkan12Features or
     * VkPhysicalDeviceShaderFloat16Int8Features) on the device and wants FSRCNN in half precision
     * (fsrcnn16.comp; Caps::fsrcnn16). False: FSRCNN in 32 bits, as before */
    bool float16 = false;
};

/* What the device offers RTE (logged once by logCaps, for the boot log) */
struct Caps {
    char deviceName[256] = {};
    std::uint32_t apiVersion = 0, driverVersion = 0, vendorId = 0, deviceId = 0;
    std::uint32_t queueCount = 0;           /* in Host::queueFamily */
    std::uint32_t timestampBits = 0;        /* 0: no timestamps on that family */
    float timestampPeriod = 0.0f;           /* ns a tick */
    std::uint32_t subgroupSize = 0;
    std::uint32_t maxImageDimension2D = 0;
    std::uint64_t minStorageBufferOffsetAlignment = 0;
    std::uint32_t maxComputeSharedMemorySize = 0;
    bool storageRgba8 = false;              /* R8G8B8A8_UNORM: storage + sampled (required) */
    bool blitRgba8 = false;                 /* R8G8B8A8_UNORM: blit source and target, linear */
    bool storageRgba16f = false;            /* R16G16B16A16_SFLOAT: storage + sampled (EasuRcas) */
    bool fsrcnn = false;                    /* Fsrcnn: R32_SFLOAT storage + sampled, its shared
                                               memory, vkCmdUpdateBuffer and its weights' buffer */
    bool bc[4] = {};                        /* [1..3]: BC1..BC3 sampled, transfer source and target */
    bool shaderFloat16 = false, shaderInt8 = false;
    bool esr = false;                       /* Esr: R16G16B16A16_SFLOAT storage + sampled, its shared
                                               memory, vkCmdUpdateBuffer and its weights' buffer */
    bool esrBands = false;                  /* vkCmdDispatchBase (Vulkan 1.1, or VK_KHR_device_group):
                                               netWork records a layer in row bands, sources up to
                                               kEsrMaxTexels (else whole layers, kEsrWholeTexels) */
    bool fsrcnn16 = false;                  /* Fsrcnn runs fsrcnn16.comp: Host::float16, shaderFloat16 and
                                               its shared memory (else fsrcnn.comp, the same result
                                               within 1 or 2 in 255) */
    bool memoryBudget = false;              /* VK_EXT_memory_budget */
    bool pushDescriptor = false;            /* VK_KHR_push_descriptor (not used: logged only) */
};

/* The game's texture a job is made from */
struct Source {
    VkImage image = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;      /* every level, as the game's draws sample it (its
                                               format and swizzle are the picture's) */
    VkFormat format = VK_FORMAT_UNDEFINED;  /* the image's format (BC: copied block for block) */
    std::uint32_t w = 0, h = 0, levels = 1;
    VkImageLayout layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;   /* its layout, kept */
};

/* A cache entry's image */
struct EntryImage {
    VkImage image = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;      /* every level, identity swizzle */
    VkDeviceMemory memory = VK_NULL_HANDLE;
    std::uint32_t shift = 0;                /* the image's level that is the game's level 0
                                               (2x, 4x; 6x: no level is, see factor) */
    std::uint32_t factor = 0;               /* level 0 is the game's level 0 times this: 2, 4, 6 */
    std::uint32_t levels = 0;               /* the image's levels */
    Format fmt = Format::RGBA8;
    std::uint64_t bytes = 0;
};

class Backend {
public:
    /* Null, with the reason in *why, when the device cannot (no storage RGBA8, a function missing)
     * or an object cannot be made */
    static std::unique_ptr<Backend> create(const Host &h, std::uint32_t entries, float sharpnessStops,
                                           std::string *why);
    ~Backend();
    Backend(const Backend &) = delete;
    Backend &operator=(const Backend &) = delete;

    const Caps &caps() const { return caps_; }
    void logCaps() const;

    /* Whether job could be made from a source of that format (its plan's format and filter) */
    bool canMake(const Job &job, VkFormat sourceFormat) const;
    /* Record job's image into cb (see the top): false, nothing recorded, when it cannot be made.
     * net: an Esr network netStep has finished for this source and wrap (0: the whole network in
     * this recording); used up once made */
    bool make(VkCommandBuffer cb, const Job &job, const Source &src, std::uint32_t net = 0, std::uint32_t part = 0);
    /* A large image's level 0 in row bands over frames (Caps::esrBands: vkCmdDispatchBase; RGBA8
     * images of the one-pass filters: EdgeLanczos2, Lanczos3, Easu, Xbrz): partOpen makes the
     * image (0: not one of those, or no memory) and records nothing; partWork records about
     * `texels` more of level 0 from src (the source partOpen had), at least one band of 8 rows,
     * and returns the rows of workgroups left (0: ready for make(job, src, 0, part), which then
     * records the other levels and takes the image as the entry's; kPartFailed: another source);
     * partCancel lets it go. */
    std::uint32_t partOpen(const Job &job, const Source &src);
    std::uint32_t partWork(VkCommandBuffer cb, std::uint32_t part, const Source &src, std::uint64_t texels);
    void partCancel(std::uint32_t part);
    /* Esr in steps, for an application that spreads its work over frames: netBegin records the
     * network's first layer from src (0: Caps::esr false, the source over kEsrMaxTexels, or no
     * memory) and keeps its activations (256 bytes a source texel) until make or netCancel;
     * netStep records up to `layers` more of its 32 body layers and returns how many are left
     * (0: ready for make(job, src, net) with the same source and wrap, which records the last
     * layer and the image). The texture may change between frames: the application checks that
     * it is the same before make, or cancels. */
    std::uint32_t netBegin(VkCommandBuffer cb, const Source &src, unsigned wrap);
    std::uint32_t netStep(VkCommandBuffer cb, std::uint32_t net, std::uint32_t layers);
    /* The same in row bands of 8 texels (Caps::esrBands): records layers, and the last one into the
     * network's own 4x colour image when src is given (its residual; the source netBegin had),
     * until about `texels` layer texels are recorded, at least one band; returns the layers left,
     * the last included and a partly recorded one counted (0: ready for make, which then records
     * only the image's passes). Without Caps::esrBands: netStep's whole layers, max(1, texels /
     * (w h)) of them, the last left to make. A source over kEsrWholeTexels is begun only with
     * Caps::esrBands. netOpen (Caps::esrBands only) is netBegin without the first layer: netWork
     * then records it too, in bands from src (it reads the texture; a 1024 x 1024 source's first
     * layer is too much for one frame); netWork waits, recording nothing, for a src
     * for the first and last layers. (cb: netBegin's, recording the first layer whole.) */
    std::uint32_t netOpen(const Source &src, unsigned wrap, VkCommandBuffer cb = VK_NULL_HANDLE);
    std::uint32_t netWork(VkCommandBuffer cb, std::uint32_t net, std::uint64_t texels, const Source *src);
    void netCancel(std::uint32_t net);
    /* The entry's image goes (TextureScheduler's eviction): retired */
    void evict(std::uint32_t entry);
    const EntryImage *entry(std::uint32_t e) const;
    /* After the scheduler's frameEnd, every frame */
    void finishFrame(VkCommandBuffer cb);

    /* The GPU time of the latest measured frame's images, ms; < 0 none measured yet */
    double gpuMs() const { return gpuMs_; }
    /* The measured frames' totals since the last take (reset: start again), and each filter's GPU
     * time per output texel (level 0's), learnt from the frames that used that filter alone */
    struct GpuStats {
        std::uint32_t frames = 0;           /* frames measured */
        double msSum = 0.0, msMax = 0.0;
        std::uint64_t jobs = 0, px = 0;     /* their images, and those images' level-0 texels */
        double nsPerPx[8] = { -1, -1, -1, -1, -1, -1, -1, -1 };   /* by Algo; < 0 not learnt yet */
        std::uint64_t netUnits = 0;         /* Esr network layers recorded, in source texels */
        double nsPerNetUnit = -1;           /* one layer's GPU time a source texel, learnt from frames
                                               with network steps alone; < 0 not learnt yet */
    };
    GpuStats gpuStats(bool reset);
    /* The work a cost is learnt from: the sums of measured frames' time and texels, once they hold
     * this many (a filter's level-0 texels; a network's layer texels) */
    static constexpr std::uint64_t kLearnPx = 1024u * 1024u, kLearnUnits = 1024u * 1024u;
    std::uint64_t bytesHeld() const { return held_; }

    struct Impl;

private:
    Backend() = default;
    std::unique_ptr<Impl> d_;
    Caps caps_;
    double gpuMs_ = -1.0;
    GpuStats stats_;
    std::uint64_t held_ = 0;
};

/* An Executor (rte/scheduler.h) that makes the scheduler's jobs with a Backend: the adapter
 * gives each job's source and is told of each image made or evicted (OGBox: its bindless slot) */
class BackendExecutor : public Executor {
public:
    struct Hooks {
        bool (*source)(void *user, std::uint32_t id, Source *out) = nullptr;   /* required */
        bool (*canMake)(void *user) = nullptr;                                 /* optional */
        void (*made)(void *user, std::uint32_t entry, const EntryImage &img) = nullptr;
        void (*evicted)(void *user, std::uint32_t entry) = nullptr;            /* before retiring */
        void *user = nullptr;
    };
    BackendExecutor(Backend &b, VkCommandBuffer cb, const Hooks &h) : b_(b), cb_(cb), h_(h) {}
    bool canMake() override;
    void evicted(std::uint32_t entry) override;
    bool make(const Job &job) override;
    /* Spread: the backend's learnt costs (gpuStats), and Esr's network from the source hook */
    double nsPerPx(Algo a) override;
    double nsPerNetUnit() override;
    std::uint32_t netBegin(const Job &job) override;
    std::uint32_t netStep(std::uint32_t net, std::uint32_t layers) override;
    std::uint32_t netWork(const Job &job, std::uint32_t layers, std::uint64_t texels) override;
    bool netBands() override;
    void netCancel(std::uint32_t net) override;
    bool partBands() override;
    std::uint32_t partOpen(const Job &job) override;
    std::uint32_t partWork(const Job &job, std::uint64_t texels) override;
    void partCancel(std::uint32_t part) override;

private:
    Backend &b_;
    VkCommandBuffer cb_;
    Hooks h_;
};

/* The Vulkan format of an image of f (RGBA8 or the BC format) */
VkFormat vk_format(Format f);

} // namespace vk
} // namespace rte

#endif
