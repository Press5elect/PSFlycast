/*
 * RTE - Runtime Texture Enhancement
 * Copyright (C) 2026 Press5elect
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Additional terms (GPL-3.0 section 7(b)): keep the attribution "RTE by Press5elect"; see NOTICE.
 * Additional terms (GPL-3.0 section 7(b)): keep the attribution "OGBox by Press5elect" for the
 * image making taken from OGBox's vk/draw.c (up_make, up_make_bc); see NOTICE.
 *
 * The Vulkan backend (rte/vk.h). Built with VK_NO_PROTOTYPES: every function comes from the
 * emulator's getInstanceProcAddr and deviceProc, so RTE links no Vulkan loader, and the functions
 * that submit or wait are never loaded.
 *
 * A job is made in two steps: every object it needs is created first (images, views, a buffer,
 * descriptor sets); only when all exist is anything recorded, so a job that cannot be made leaves
 * no command behind, and what it created (never referenced by a command) is destroyed at once.
 * Once recorded, its temporary objects go to the host's retire list.
 */
#include "rte/vk.h"

#include "rte/reference.h"
#include "rte/shaders.h"

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <vector>

namespace rte {
namespace vk {

namespace {

#define RTE_VK_DEVICE_FUNCS(X) \
    X(vkCreateImage) X(vkDestroyImage) X(vkGetImageMemoryRequirements) X(vkAllocateMemory) X(vkFreeMemory) \
    X(vkBindImageMemory) X(vkCreateImageView) X(vkDestroyImageView) X(vkCreateBuffer) X(vkDestroyBuffer) \
    X(vkGetBufferMemoryRequirements) X(vkBindBufferMemory) X(vkCreateShaderModule) X(vkDestroyShaderModule) \
    X(vkCreateDescriptorSetLayout) X(vkDestroyDescriptorSetLayout) X(vkCreatePipelineLayout) \
    X(vkDestroyPipelineLayout) X(vkCreateComputePipelines) X(vkDestroyPipeline) X(vkCreateDescriptorPool) \
    X(vkDestroyDescriptorPool) X(vkAllocateDescriptorSets) X(vkUpdateDescriptorSets) X(vkCreateSampler) \
    X(vkDestroySampler) X(vkCreateQueryPool) X(vkDestroyQueryPool) X(vkGetQueryPoolResults) \
    X(vkCmdBindPipeline) X(vkCmdBindDescriptorSets) X(vkCmdPushConstants) X(vkCmdDispatch) \
    X(vkCmdPipelineBarrier) X(vkCmdCopyBufferToImage) X(vkCmdCopyImage) X(vkCmdBlitImage) \
    X(vkCmdResetQueryPool) X(vkCmdWriteTimestamp)

struct Fns {
#define RTE_X(n) PFN_##n n = nullptr;
    RTE_VK_DEVICE_FUNCS(RTE_X)
#undef RTE_X
};

constexpr std::uint32_t kRing = 8;          /* frames of timestamps kept */
constexpr std::uint32_t kPoolSets = 128;    /* descriptor sets a pool */

const VkImageSubresourceRange kAll = { VK_IMAGE_ASPECT_COLOR_BIT, 0, VK_REMAINING_MIP_LEVELS, 0, 1 };

VkImageSubresourceRange levels_of(std::uint32_t l0, std::uint32_t n)
{
    return { VK_IMAGE_ASPECT_COLOR_BIT, l0, n, 0, 1 };
}

std::uint32_t side(std::uint32_t v, std::uint32_t l)
{
    const std::uint32_t s = v >> l;
    return s ? s : 1u;
}

/* The filters made in one pass from the source, whose level 0 can be made in row bands */
bool banded_filter(unsigned i)
{
    return i == (unsigned)ShaderId::EdgeLanczos2 || i == (unsigned)ShaderId::Lanczos3 || i == (unsigned)ShaderId::Easu ||
           i == (unsigned)ShaderId::Xbrz;
}

ShaderId filter_of(Algo a)
{
    return a == Algo::Lanczos3 ? ShaderId::Lanczos3
           : a == Algo::Easu   ? ShaderId::Easu
           : a == Algo::EasuRcas ? ShaderId::EasuPremul
           : a == Algo::Fsrcnn   ? ShaderId::FsrcnnMerge
           : a == Algo::Esr      ? ShaderId::EsrMerge
           : a == Algo::Xbrz     ? ShaderId::Xbrz
                                 : ShaderId::EdgeLanczos2;
}

/* One job's objects, before and after recording */
struct Made {
    std::vector<Retired> temp;      /* retired once recorded, destroyed at once if not */
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
};

} // namespace

struct Backend::Impl {
    Host host;
    Fns f;
    VkPhysicalDeviceMemoryProperties mem{};
    VkSampler sampler = VK_NULL_HANDLE;
    VkDescriptorSetLayout dsl[(unsigned)ShaderId::Count] = {};
    VkPipelineLayout layout[(unsigned)ShaderId::Count] = {};
    VkPipeline pipe[(unsigned)ShaderId::Count] = {};
    VkDescriptorPool pool = VK_NULL_HANDLE;
    VkQueryPool queries = VK_NULL_HANDLE;
    std::vector<EntryImage> entries;
    float con = 0.5f;
    /* FSRCNN: its weights and level tables (rte/reference.h) in one buffer, uploaded by the first
     * command buffer that makes an image with it; vkCmdUpdateBuffer, looked up apart (optional) */
    PFN_vkCmdUpdateBuffer cmdUpdateBuffer = nullptr;
    PFN_vkCmdDispatchBase cmdDispatchBase = nullptr;   /* Esr's row bands (Caps::esrBands) */
    VkBuffer fsrBuf = VK_NULL_HANDLE;
    VkDeviceMemory fsrMem = VK_NULL_HANDLE;
    std::vector<float> fsrData;
    bool fsrUploaded = false;
    /* Real-ESRGAN: its weights (rte::esr_words), uploaded the same way */
    VkBuffer esrBuf = VK_NULL_HANDLE;
    VkDeviceMemory esrMem = VK_NULL_HANDLE;
    bool esrUploaded = false;
    /* Real-ESRGAN networks in steps (netBegin): their activations, kept between frames */
    struct EsrNet {
        VkBuffer acts = VK_NULL_HANDLE;
        VkDeviceMemory mem = VK_NULL_HANDLE;
        std::uint32_t w = 0, h = 0;
        unsigned wrap = 0;
        bool live = false;              /* the slot holds a network */
        std::uint32_t done = 0;         /* layers recorded: 0 none (netBegin with bands: the first layer
                                           in netWork's bands too), kEsrBody + 1 the body's last,
                                           kEsrBody + 2 the last one (netWork, into esr) */
        std::uint32_t row = 0;          /* netWork: the next band's first workgroup row of layer done */
        VkImage esr = VK_NULL_HANDLE;   /* netWork: the last layer's 4x colour (rgba16f) */
        VkImageView esrView = VK_NULL_HANDLE;
        VkDeviceMemory esrMem = VK_NULL_HANDLE;
    };
    std::vector<EsrNet> nets;
    /* A large image's level 0 made in row bands over frames (partOpen, partWork; make finishes it) */
    struct Part {
        bool live = false;
        VkImage image = VK_NULL_HANDLE;
        VkImageView view = VK_NULL_HANDLE;      /* every level: the entry's */
        VkImageView level0 = VK_NULL_HANDLE;    /* the filter writes it */
        VkDeviceMemory mem = VK_NULL_HANDLE;
        Plan plan;
        std::uint32_t srcW = 0, srcH = 0, wrap = 0;
        std::uint32_t row = 0;                  /* the next band's first workgroup row */
    };
    std::vector<Part> parts;
    /* the frame's state */
    bool began = false;
    std::uint64_t frame = 0;
    bool slotUsed[kRing] = {};
    /* each ring frame's images: count, level-0 texels, the filters used (bit per Algo) */
    std::uint32_t slotJobs[kRing] = {};
    std::uint64_t slotPx[kRing] = {};
    std::uint32_t slotAlgos[kRing] = {};
    std::uint64_t slotUnits[kRing] = {};    /* network layers recorded, in source texels (netStep) */
    /* the costs learnt from sums over frames (Backend::kLearnPx, kLearnUnits): by Algo, the GPU
     * time and level-0 texels of the frames that used that filter alone; and of those that only
     * stepped networks */
    double learnMs[8] = {}, learnNetMs = 0.0;
    std::uint64_t learnPx[8] = {}, learnUnits = 0;
    std::uint64_t tsMask = ~0ull;

    void log(const char *fmt, ...) const
    {
        if (!host.log) {
            return;
        }
        char line[512];
        va_list ap;
        va_start(ap, fmt);
        std::vsnprintf(line, sizeof(line), fmt, ap);
        va_end(ap);
        host.log(host.user, line);
    }

    void retire(const Retired &r) const { host.retire(host.user, &r); }

    /* destroy now: only for objects no recorded command refers to (or with the device idle) */
    void destroy(const Retired &r) const
    {
        if (r.view) {
            f.vkDestroyImageView(host.device, r.view, nullptr);
        }
        if (r.image) {
            f.vkDestroyImage(host.device, r.image, nullptr);
        }
        if (r.buffer) {
            f.vkDestroyBuffer(host.device, r.buffer, nullptr);
        }
        if (r.memory) {
            f.vkFreeMemory(host.device, r.memory, nullptr);
        }
        if (r.pool) {
            f.vkDestroyDescriptorPool(host.device, r.pool, nullptr);
        }
    }

    int memType(std::uint32_t bits, VkMemoryPropertyFlags want) const
    {
        for (std::uint32_t i = 0; i < mem.memoryTypeCount; i++) {
            if ((bits & (1u << i)) && (mem.memoryTypes[i].propertyFlags & want) == want) {
                return (int)i;
            }
        }
        return -1;
    }

    VkDeviceMemory alloc(const VkMemoryRequirements &r) const
    {
        int t = memType(r.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        if (t < 0) {
            t = memType(r.memoryTypeBits, 0);
        }
        if (t < 0) {
            return VK_NULL_HANDLE;
        }
        VkMemoryAllocateInfo ai{ VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, r.size, (std::uint32_t)t };
        VkDeviceMemory m = VK_NULL_HANDLE;
        return f.vkAllocateMemory(host.device, &ai, nullptr, &m) == VK_SUCCESS ? m : VK_NULL_HANDLE;
    }

    /* an image with its memory and a view of levels [l0, l0 + n) (n 0: no view) */
    bool image(VkFormat fmt, std::uint32_t w, std::uint32_t h, std::uint32_t levels, VkImageUsageFlags usage,
               VkImage *img, VkDeviceMemory *m, VkImageView *v) const
    {
        VkImageCreateInfo ii{ VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
        ii.imageType = VK_IMAGE_TYPE_2D;
        ii.format = fmt;
        ii.extent = { w, h, 1 };
        ii.mipLevels = levels;
        ii.arrayLayers = 1;
        ii.samples = VK_SAMPLE_COUNT_1_BIT;
        ii.tiling = VK_IMAGE_TILING_OPTIMAL;
        ii.usage = usage;
        ii.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        *img = VK_NULL_HANDLE;
        *m = VK_NULL_HANDLE;
        if (v) {
            *v = VK_NULL_HANDLE;
        }
        if (f.vkCreateImage(host.device, &ii, nullptr, img) != VK_SUCCESS) {
            *img = VK_NULL_HANDLE;
            return false;
        }
        VkMemoryRequirements r;
        f.vkGetImageMemoryRequirements(host.device, *img, &r);
        *m = alloc(r);
        if (!*m || f.vkBindImageMemory(host.device, *img, *m, 0) != VK_SUCCESS) {
            destroy(Retired{ VK_NULL_HANDLE, *img, VK_NULL_HANDLE, *m, VK_NULL_HANDLE });
            *img = VK_NULL_HANDLE;
            *m = VK_NULL_HANDLE;
            return false;
        }
        if (v && !(*v = view(*img, fmt, 0, levels))) {
            destroy(Retired{ VK_NULL_HANDLE, *img, VK_NULL_HANDLE, *m, VK_NULL_HANDLE });
            *img = VK_NULL_HANDLE;
            *m = VK_NULL_HANDLE;
            return false;
        }
        return true;
    }

    VkImageView view(VkImage img, VkFormat fmt, std::uint32_t l0, std::uint32_t n) const
    {
        VkImageViewCreateInfo vi{ VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
        vi.image = img;
        vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
        vi.format = fmt;
        vi.subresourceRange = levels_of(l0, n);
        VkImageView v = VK_NULL_HANDLE;
        return f.vkCreateImageView(host.device, &vi, nullptr, &v) == VK_SUCCESS ? v : VK_NULL_HANDLE;
    }

    /* a descriptor set for shader id; a full pool is retired and another made */
    VkDescriptorSet set(ShaderId id)
    {
        for (int attempt = 0; attempt < 2; attempt++) {
            if (!pool && !newPool()) {
                return VK_NULL_HANDLE;
            }
            VkDescriptorSetAllocateInfo ai{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
            ai.descriptorPool = pool;
            ai.descriptorSetCount = 1;
            ai.pSetLayouts = &dsl[(unsigned)id];
            VkDescriptorSet s = VK_NULL_HANDLE;
            if (f.vkAllocateDescriptorSets(host.device, &ai, &s) == VK_SUCCESS) {
                return s;
            }
            retire(Retired{ VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE, pool });
            pool = VK_NULL_HANDLE;
        }
        return VK_NULL_HANDLE;
    }

    bool newPool()
    {
        const VkDescriptorPoolSize ps[3] = { { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 2 * kPoolSets },
                                             { VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, kPoolSets },
                                             { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 2 * kPoolSets } };
        VkDescriptorPoolCreateInfo pi{ VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
        pi.maxSets = kPoolSets;
        pi.poolSizeCount = 3;
        pi.pPoolSizes = ps;
        return f.vkCreateDescriptorPool(host.device, &pi, nullptr, &pool) == VK_SUCCESS;
    }

    void write(VkDescriptorSet s, ShaderId id, VkImageView src, VkImageLayout srcLayout, VkImageView dst,
               VkImageView orig, VkBuffer buf, VkDeviceSize off, VkDeviceSize range, VkBuffer acts = VK_NULL_HANDLE) const
    {
        const std::uint32_t used = shader_info(id).bindings;
        const VkDescriptorImageInfo ii[3] = { { sampler, src, srcLayout },
                                              { VK_NULL_HANDLE, dst, VK_IMAGE_LAYOUT_GENERAL },
                                              { sampler, orig, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL } };
        const VkDescriptorBufferInfo bi{ buf, off, range }, ai{ acts, 0, VK_WHOLE_SIZE };
        VkWriteDescriptorSet w[5];
        std::uint32_t n = 0;
        for (std::uint32_t b = 0; b < 5; b++) {
            if (!(used & (1u << b))) {
                continue;
            }
            w[n] = VkWriteDescriptorSet{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
            w[n].dstSet = s;
            w[n].dstBinding = b;
            w[n].descriptorCount = 1;
            if (b >= 3) {
                w[n].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
                w[n].pBufferInfo = b == 3 ? &bi : &ai;
            } else {
                w[n].descriptorType =
                    b == 1 ? VK_DESCRIPTOR_TYPE_STORAGE_IMAGE : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
                w[n].pImageInfo = &ii[b];
            }
            n++;
        }
        f.vkUpdateDescriptorSets(host.device, n, w, 0, nullptr);
    }

    void dispatch(VkCommandBuffer cb, ShaderId id, VkDescriptorSet s, const ShaderPush &p) const
    {
        const unsigned i = (unsigned)id;
        f.vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, pipe[i]);
        f.vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_COMPUTE, layout[i], 0, 1, &s, 0, nullptr);
        f.vkCmdPushConstants(cb, layout[i], VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(p), &p);
        const std::uint32_t L = kShaderLocalSize;
        const bool tiles = id == ShaderId::Fsrcnn || id == ShaderId::Fsrcnn16 || id == ShaderId::EsrFirst ||
                           id == ShaderId::Esr || id == ShaderId::EsrLast; /* a workgroup an 8 x 8 input tile */
        const std::uint32_t gw = tiles ? p.srcW : p.dstW, gh = tiles ? p.srcH : p.dstH;
        f.vkCmdDispatch(cb, (gw + L - 1) / L, (gh + L - 1) / L, 1);
    }

    /* Workgroup rows [row, row + rows) of an Esr layer or a filter's level 0 (a pipeline made with
     * DISPATCH_BASE) */
    void dispatchRows(VkCommandBuffer cb, ShaderId id, VkDescriptorSet s, const ShaderPush &p, std::uint32_t row,
                      std::uint32_t rows) const
    {
        const unsigned i = (unsigned)id;
        f.vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, pipe[i]);
        f.vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_COMPUTE, layout[i], 0, 1, &s, 0, nullptr);
        f.vkCmdPushConstants(cb, layout[i], VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(p), &p);
        const std::uint32_t L = kShaderLocalSize;
        const bool tiles = id == ShaderId::EsrFirst || id == ShaderId::Esr || id == ShaderId::EsrLast;
        cmdDispatchBase(cb, 0, row, 0, ((tiles ? p.srcW : p.dstW) + L - 1) / L, rows, 1);
    }

    void retirePart(Part &q)
    {
        if (q.image) {
            retire(Retired{ q.level0, VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE });
            retire(Retired{ q.view, q.image, VK_NULL_HANDLE, q.mem, VK_NULL_HANDLE });
        }
        q = Part{};
    }

    void retireNet(EsrNet &q)
    {
        retire(Retired{ VK_NULL_HANDLE, VK_NULL_HANDLE, q.acts, q.mem, VK_NULL_HANDLE });
        if (q.esr) {
            retire(Retired{ q.esrView, q.esr, VK_NULL_HANDLE, q.esrMem, VK_NULL_HANDLE });
        }
        q = EsrNet{};
    }

    void barrier(VkCommandBuffer cb, VkImage img, VkImageSubresourceRange r, VkImageLayout from, VkImageLayout to,
                 VkPipelineStageFlags ss, VkAccessFlags sa, VkPipelineStageFlags ds, VkAccessFlags da) const
    {
        VkImageMemoryBarrier b{ VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER };
        b.srcAccessMask = sa;
        b.dstAccessMask = da;
        b.oldLayout = from;
        b.newLayout = to;
        b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        b.image = img;
        b.subresourceRange = r;
        f.vkCmdPipelineBarrier(cb, ss, ds, 0, 0, nullptr, 0, nullptr, 1, &b);
    }

    void memBarrier(VkCommandBuffer cb, VkPipelineStageFlags ss, VkAccessFlags sa, VkPipelineStageFlags ds,
                    VkAccessFlags da) const
    {
        VkMemoryBarrier b{ VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr, sa, da };
        f.vkCmdPipelineBarrier(cb, ss, ds, 0, 1, &b, 0, nullptr, 0, nullptr);
    }

    /* the frame's first work: its start timestamp, and every earlier write (the game's uploads and
     * draws into its textures) before RTE reads */
    void beginWork(VkCommandBuffer cb)
    {
        if (began) {
            return;
        }
        began = true;
        if (queries) {
            const std::uint32_t slot = (std::uint32_t)(frame % kRing);
            f.vkCmdResetQueryPool(cb, queries, 2 * slot, 2);
            f.vkCmdWriteTimestamp(cb, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, queries, 2 * slot);
        }
        memBarrier(cb, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_ACCESS_MEMORY_WRITE_BIT,
                   VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
                   VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_TRANSFER_READ_BIT);
    }

    /* Real-ESRGAN's weights, once: by the first command buffer that uses them (a later frame's
     * first barrier orders its reads after this write) */
    void uploadEsr(VkCommandBuffer cb)
    {
        if (esrUploaded) {
            return;
        }
        const std::vector<std::uint32_t> &w = esr_words();
        const VkDeviceSize total = w.size() * 4, chunk = 65536;
        for (VkDeviceSize o = 0; o < total; o += chunk) {
            const VkDeviceSize nb = total - o < chunk ? total - o : chunk;
            cmdUpdateBuffer(cb, esrBuf, o, nb, reinterpret_cast<const char *>(w.data()) + o);
        }
        memBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
                   VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT);
        esrUploaded = true;
    }

    /* the activations of a w x h source: two planes of 32 half pairs a texel */
    bool esrActs(std::uint32_t w, std::uint32_t h, VkBuffer *b, VkDeviceMemory *m) const
    {
        VkBufferCreateInfo bi{ VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
        bi.size = (VkDeviceSize)w * h * 32 * 4 * 2;
        bi.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
        *b = VK_NULL_HANDLE;
        *m = VK_NULL_HANDLE;
        if (f.vkCreateBuffer(host.device, &bi, nullptr, b) != VK_SUCCESS) {
            *b = VK_NULL_HANDLE;
            return false;
        }
        VkMemoryRequirements r;
        f.vkGetBufferMemoryRequirements(host.device, *b, &r);
        *m = alloc(r);
        if (!*m || f.vkBindBufferMemory(host.device, *b, *m, 0) != VK_SUCCESS) {
            destroy(Retired{ VK_NULL_HANDLE, VK_NULL_HANDLE, *b, *m, VK_NULL_HANDLE });
            *b = VK_NULL_HANDLE;
            *m = VK_NULL_HANDLE;
            return false;
        }
        return true;
    }

    /* layers [from, to) of the network (0 the first, 1..32 the body), each after the one before
     * (and the first after whatever wrote the activations before) */
    void esrLayers(VkCommandBuffer cb, VkDescriptorSet first, VkDescriptorSet body, std::uint32_t w, std::uint32_t h,
                   unsigned wrap, std::uint32_t from, std::uint32_t to)
    {
        const VkAccessFlags rw = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
        ShaderPush np{ w, h, kEsrScale, wrap & 3u, w, h, 0, 0.0f };
        for (std::uint32_t k = from; k < to; k++) {
            memBarrier(cb, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_WRITE_BIT,
                       VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, rw);
            if (k == 0) {
                np.mode = 0;            /* -> plane 0 */
                dispatch(cb, ShaderId::EsrFirst, first, np);
            } else {
                np.mode = k | ((k + 1) & 1u) << 16 | (k & 1u) << 17;
                dispatch(cb, ShaderId::Esr, body, np);
            }
        }
        slotUnits[frame % kRing] += (std::uint64_t)w * h * (to - from);
    }
};

namespace {

/* the shaders' sampled reads by any later stage */
constexpr VkPipelineStageFlags kReaders =
    VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
constexpr VkPipelineStageFlags kCS = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
constexpr VkPipelineStageFlags kXfer = VK_PIPELINE_STAGE_TRANSFER_BIT;
constexpr VkImageLayout kGen = VK_IMAGE_LAYOUT_GENERAL, kRO = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                        kTS = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, kTD = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;

unsigned bc_kind(Format f)
{
    return f == Format::BC1 ? 1u : f == Format::BC2 ? 2u : f == Format::BC3 ? 3u : 0u;
}

/* One filter pass's recording, planned before anything is recorded */
struct FilterStep {
    VkDescriptorSet a = VK_NULL_HANDLE, b = VK_NULL_HANDLE;    /* b: rcas's (EasuRcas) */
    VkImage tmp16 = VK_NULL_HANDLE;                             /* EasuRcas's rgba16f image */
    ShaderPush push{};
    /* Fsrcnn: its network passes (one, or x2 then x3 at 6x), each into an r32f luma image, then
     * fsrcnn_merge (b) from the last one */
    std::uint32_t nets = 0;
    VkImage y[2] = {};
    VkImageView yv[2] = {};
    VkDescriptorSet n[2] = {};
    ShaderPush np[2] = {};
};

} // namespace

VkFormat vk_format(Format f)
{
    switch (f) {
    case Format::BC1: return VK_FORMAT_BC1_RGBA_UNORM_BLOCK;
    case Format::BC2: return VK_FORMAT_BC2_UNORM_BLOCK;
    case Format::BC3: return VK_FORMAT_BC3_UNORM_BLOCK;
    default: return VK_FORMAT_R8G8B8A8_UNORM;
    }
}

std::unique_ptr<Backend> Backend::create(const Host &h, std::uint32_t entries, float sharpnessStops, std::string *why)
{
    const auto fail = [why](const char *m) -> std::unique_ptr<Backend> {
        if (why) {
            *why = m;
        }
        return nullptr;
    };
    if (!h.getInstanceProcAddr || !h.instance || !h.physicalDevice || !h.device || !h.retire || !entries) {
        return fail("a handle, getInstanceProcAddr or retire missing, or no entries");
    }
    std::unique_ptr<Backend> b(new Backend());
    b->d_.reset(new Impl());
    Impl &d = *b->d_;
    d.host = h;
    d.entries.resize(entries);
    d.con = std::exp2(-sharpnessStops);
    const PFN_vkGetInstanceProcAddr gipa = h.getInstanceProcAddr;
#define RTE_IFN(n) const auto n = reinterpret_cast<PFN_##n>(gipa(h.instance, #n));
    RTE_IFN(vkGetDeviceProcAddr)
    RTE_IFN(vkGetPhysicalDeviceProperties)
    RTE_IFN(vkGetPhysicalDeviceProperties2)
    RTE_IFN(vkGetPhysicalDeviceFeatures2)
    RTE_IFN(vkGetPhysicalDeviceFormatProperties)
    RTE_IFN(vkGetPhysicalDeviceMemoryProperties)
    RTE_IFN(vkGetPhysicalDeviceQueueFamilyProperties)
    RTE_IFN(vkEnumerateDeviceExtensionProperties)
#undef RTE_IFN
    if (!vkGetPhysicalDeviceProperties || !vkGetPhysicalDeviceFormatProperties || !vkGetPhysicalDeviceMemoryProperties ||
        !vkGetPhysicalDeviceQueueFamilyProperties || !vkEnumerateDeviceExtensionProperties ||
        (!h.deviceProc && !vkGetDeviceProcAddr)) {
        return fail("an instance function missing");
    }
#define RTE_X(n) \
    d.f.n = reinterpret_cast<PFN_##n>(h.deviceProc ? h.deviceProc(h.user, #n) : vkGetDeviceProcAddr(h.device, #n)); \
    if (!d.f.n) { \
        return fail("no " #n); \
    }
    RTE_VK_DEVICE_FUNCS(RTE_X)
#undef RTE_X

    /* the capabilities */
    Caps &c = b->caps_;
    VkPhysicalDeviceProperties pp;
    vkGetPhysicalDeviceProperties(h.physicalDevice, &pp);
    std::snprintf(c.deviceName, sizeof(c.deviceName), "%s", pp.deviceName);
    c.apiVersion = pp.apiVersion;
    c.driverVersion = pp.driverVersion;
    c.vendorId = pp.vendorID;
    c.deviceId = pp.deviceID;
    c.maxImageDimension2D = pp.limits.maxImageDimension2D;
    c.minStorageBufferOffsetAlignment = pp.limits.minStorageBufferOffsetAlignment;
    c.timestampPeriod = pp.limits.timestampPeriod;
    c.maxComputeSharedMemorySize = pp.limits.maxComputeSharedMemorySize;
    std::uint32_t nq = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(h.physicalDevice, &nq, nullptr);
    std::vector<VkQueueFamilyProperties> qf(nq);
    vkGetPhysicalDeviceQueueFamilyProperties(h.physicalDevice, &nq, qf.data());
    if (h.queueFamily < nq) {
        c.queueCount = qf[h.queueFamily].queueCount;
        c.timestampBits = qf[h.queueFamily].timestampValidBits;
        if (!(qf[h.queueFamily].queueFlags & VK_QUEUE_COMPUTE_BIT)) {
            return fail("the queue family has no compute");
        }
    } else {
        return fail("no such queue family");
    }
    std::uint32_t ne = 0;
    vkEnumerateDeviceExtensionProperties(h.physicalDevice, nullptr, &ne, nullptr);
    std::vector<VkExtensionProperties> ext(ne);
    vkEnumerateDeviceExtensionProperties(h.physicalDevice, nullptr, &ne, ext.data());
    bool f16ext = false;
    for (const VkExtensionProperties &e : ext) {
        c.memoryBudget |= !std::strcmp(e.extensionName, "VK_EXT_memory_budget");
        c.pushDescriptor |= !std::strcmp(e.extensionName, "VK_KHR_push_descriptor");
        f16ext |= !std::strcmp(e.extensionName, "VK_KHR_shader_float16_int8");
    }
    if (VK_API_VERSION_MINOR(pp.apiVersion) >= 1 || VK_API_VERSION_MAJOR(pp.apiVersion) > 1) {
        if (vkGetPhysicalDeviceProperties2) {
            VkPhysicalDeviceSubgroupProperties sg{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_PROPERTIES };
            VkPhysicalDeviceProperties2 p2{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &sg };
            vkGetPhysicalDeviceProperties2(h.physicalDevice, &p2);
            c.subgroupSize = sg.subgroupSize;
        }
        if (vkGetPhysicalDeviceFeatures2 && (f16ext || VK_API_VERSION_MINOR(pp.apiVersion) >= 2)) {
            VkPhysicalDeviceShaderFloat16Int8Features fi{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_FLOAT16_INT8_FEATURES };
            VkPhysicalDeviceFeatures2 f2{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &fi };
            vkGetPhysicalDeviceFeatures2(h.physicalDevice, &f2);
            c.shaderFloat16 = fi.shaderFloat16 != VK_FALSE;
            c.shaderInt8 = fi.shaderInt8 != VK_FALSE;
        }
    }
    const auto has = [&](VkFormat fmt, VkFormatFeatureFlags want) {
        VkFormatProperties fp;
        vkGetPhysicalDeviceFormatProperties(h.physicalDevice, fmt, &fp);
        return (fp.optimalTilingFeatures & want) == want;
    };
    c.storageRgba8 = has(VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT);
    c.blitRgba8 = has(VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_FEATURE_BLIT_SRC_BIT | VK_FORMAT_FEATURE_BLIT_DST_BIT |
                                                    VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT);
    c.storageRgba16f =
        has(VK_FORMAT_R16G16B16A16_SFLOAT, VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT);
    for (unsigned k = 1; k <= 3; k++) {
        c.bc[k] = has(vk_format((Format)k), VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_TRANSFER_SRC_BIT |
                                                VK_FORMAT_FEATURE_TRANSFER_DST_BIT);
    }
    if (!c.storageRgba8) {
        return fail("R8G8B8A8_UNORM is not a storage image on this device");
    }
    d.cmdUpdateBuffer = reinterpret_cast<PFN_vkCmdUpdateBuffer>(
        h.deviceProc ? h.deviceProc(h.user, "vkCmdUpdateBuffer") : vkGetDeviceProcAddr(h.device, "vkCmdUpdateBuffer"));
    c.fsrcnn = d.cmdUpdateBuffer && shader_info(ShaderId::Fsrcnn).shared <= c.maxComputeSharedMemorySize &&
               has(VK_FORMAT_R32_SFLOAT, VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT);
    c.fsrcnn16 = c.fsrcnn && h.float16 && c.shaderFloat16 &&
                 shader_info(ShaderId::Fsrcnn16).shared <= c.maxComputeSharedMemorySize;
    c.esr = d.cmdUpdateBuffer && c.storageRgba16f && shader_info(ShaderId::Esr).shared <= c.maxComputeSharedMemorySize;
    if (c.esr) {                        /* (core in 1.1; the extension's name before) */
        for (const char *name : { "vkCmdDispatchBase", "vkCmdDispatchBaseKHR" }) {
            if (!d.cmdDispatchBase) {
                d.cmdDispatchBase = reinterpret_cast<PFN_vkCmdDispatchBase>(
                    h.deviceProc ? h.deviceProc(h.user, name) : vkGetDeviceProcAddr(h.device, name));
            }
        }
        c.esrBands = d.cmdDispatchBase != nullptr;
    }
    vkGetPhysicalDeviceMemoryProperties(h.physicalDevice, &d.mem);
    if (c.timestampBits) {
        d.tsMask = c.timestampBits >= 64 ? ~0ull : (1ull << c.timestampBits) - 1;
    }

    /* the objects: the sampler, a layout and a pipeline a shader, the query pool */
    VkSamplerCreateInfo sc{ VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
    sc.magFilter = sc.minFilter = VK_FILTER_NEAREST;
    sc.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    sc.addressModeU = sc.addressModeV = sc.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sc.maxLod = VK_LOD_CLAMP_NONE;
    if (d.f.vkCreateSampler(h.device, &sc, nullptr, &d.sampler) != VK_SUCCESS) {
        return fail("vkCreateSampler");
    }
    const VkDescriptorType types[5] = { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,
                                        VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
                                        VK_DESCRIPTOR_TYPE_STORAGE_BUFFER };
    for (unsigned i = 0; i < (unsigned)ShaderId::Count; i++) {
        const ShaderInfo &si = shader_info((ShaderId)i);
        if ((i == (unsigned)ShaderId::Fsrcnn || i == (unsigned)ShaderId::FsrcnnMerge) && !c.fsrcnn) {
            continue;                   /* (Fsrcnn cannot be made here: canMake says so) */
        }
        if (i == (unsigned)ShaderId::Fsrcnn16 && !c.fsrcnn16) {
            continue;                   /* (fsrcnn.comp instead) */
        }
        if (i >= (unsigned)ShaderId::EsrFirst && i <= (unsigned)ShaderId::EsrMerge && !c.esr) {
            continue;
        }
        VkDescriptorSetLayoutBinding lb[5];
        std::uint32_t n = 0;
        for (std::uint32_t k = 0; k < 5; k++) {
            if (si.bindings & (1u << k)) {
                lb[n++] = VkDescriptorSetLayoutBinding{ k, types[k], 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr };
            }
        }
        VkDescriptorSetLayoutCreateInfo dl{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
        dl.bindingCount = n;
        dl.pBindings = lb;
        if (d.f.vkCreateDescriptorSetLayout(h.device, &dl, nullptr, &d.dsl[i]) != VK_SUCCESS) {
            return fail("vkCreateDescriptorSetLayout");
        }
        const VkPushConstantRange pr{ VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(ShaderPush) };
        VkPipelineLayoutCreateInfo pl{ VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
        pl.setLayoutCount = 1;
        pl.pSetLayouts = &d.dsl[i];
        pl.pushConstantRangeCount = 1;
        pl.pPushConstantRanges = &pr;
        if (d.f.vkCreatePipelineLayout(h.device, &pl, nullptr, &d.layout[i]) != VK_SUCCESS) {
            return fail("vkCreatePipelineLayout");
        }
        VkShaderModuleCreateInfo mi{ VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO };
        mi.codeSize = si.words * 4;
        mi.pCode = si.code;
        VkShaderModule mod = VK_NULL_HANDLE;
        if (d.f.vkCreateShaderModule(h.device, &mi, nullptr, &mod) != VK_SUCCESS) {
            return fail("vkCreateShaderModule");
        }
        VkComputePipelineCreateInfo ci{ VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO };
        ci.stage = VkPipelineShaderStageCreateInfo{ VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO };
        ci.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
        ci.stage.module = mod;
        ci.stage.pName = "main";
        ci.layout = d.layout[i];
        if (c.esrBands && (i == (unsigned)ShaderId::EsrFirst || i == (unsigned)ShaderId::Esr ||
                           i == (unsigned)ShaderId::EsrLast || banded_filter(i))) {
            ci.flags = VK_PIPELINE_CREATE_DISPATCH_BASE_BIT;
        }
        const VkResult r = d.f.vkCreateComputePipelines(h.device, h.pipelineCache, 1, &ci, nullptr, &d.pipe[i]);
        d.f.vkDestroyShaderModule(h.device, mod, nullptr);
        if (r != VK_SUCCESS) {
            d.pipe[i] = VK_NULL_HANDLE;
            return fail("vkCreateComputePipelines");
        }
    }
    if (c.fsrcnn) {                     /* the weights and the level tables, made once */
        std::size_t nw = 0;
        const float *w = fsrcnn_weights(&nw);
        d.fsrData.assign(w, w + nw);
        for (unsigned sc2 = 2; sc2 <= 4; sc2++) {
            const std::vector<float> t = fsrcnn_level_table(sc2);
            d.fsrData.insert(d.fsrData.end(), t.begin(), t.end());
        }
        if (c.fsrcnn16) {               /* fsrcnn16.comp's halves after them (its P0) */
            const std::vector<std::uint32_t> h16 = fsrcnn16_pack();
            const std::size_t at = d.fsrData.size();
            d.fsrData.resize(at + h16.size());
            std::memcpy(d.fsrData.data() + at, h16.data(), h16.size() * 4);
        }
        VkBufferCreateInfo bi{ VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
        bi.size = d.fsrData.size() * sizeof(float);
        bi.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        bool ok = d.f.vkCreateBuffer(h.device, &bi, nullptr, &d.fsrBuf) == VK_SUCCESS;
        if (ok) {
            VkMemoryRequirements r;
            d.f.vkGetBufferMemoryRequirements(h.device, d.fsrBuf, &r);
            d.fsrMem = d.alloc(r);
            ok = d.fsrMem && d.f.vkBindBufferMemory(h.device, d.fsrBuf, d.fsrMem, 0) == VK_SUCCESS;
        } else {
            d.fsrBuf = VK_NULL_HANDLE;
        }
        if (!ok) {                      /* no Fsrcnn, nothing else lost */
            d.destroy(Retired{ VK_NULL_HANDLE, VK_NULL_HANDLE, d.fsrBuf, d.fsrMem, VK_NULL_HANDLE });
            d.fsrBuf = VK_NULL_HANDLE;
            d.fsrMem = VK_NULL_HANDLE;
            d.fsrData.clear();
            c.fsrcnn = false;
        }
    }
    if (c.esr) {                        /* Real-ESRGAN's weights' buffer (2.4 MB; decoded and uploaded by the
                                           first make or netBegin with Esr: uploadEsr) */
        VkBufferCreateInfo bi{ VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
        bi.size = (VkDeviceSize)kEsrWords * 4;
        bi.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        bool ok = d.f.vkCreateBuffer(h.device, &bi, nullptr, &d.esrBuf) == VK_SUCCESS;
        if (ok) {
            VkMemoryRequirements r;
            d.f.vkGetBufferMemoryRequirements(h.device, d.esrBuf, &r);
            d.esrMem = d.alloc(r);
            ok = d.esrMem && d.f.vkBindBufferMemory(h.device, d.esrBuf, d.esrMem, 0) == VK_SUCCESS;
        }
        if (!ok) {                      /* no Esr, nothing else lost */
            d.destroy(Retired{ VK_NULL_HANDLE, VK_NULL_HANDLE, d.esrBuf, d.esrMem, VK_NULL_HANDLE });
            d.esrBuf = VK_NULL_HANDLE;
            d.esrMem = VK_NULL_HANDLE;
            c.esr = false;
        }
    }
    if (c.timestampBits) {
        VkQueryPoolCreateInfo qi{ VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO };
        qi.queryType = VK_QUERY_TYPE_TIMESTAMP;
        qi.queryCount = 2 * kRing;
        if (d.f.vkCreateQueryPool(h.device, &qi, nullptr, &d.queries) != VK_SUCCESS) {
            d.queries = VK_NULL_HANDLE;     /* no timings, nothing else lost */
        }
    }
    return b;
}

Backend::~Backend()
{
    if (!d_) {
        return;
    }
    Impl &d = *d_;
    const VkDevice dev = d.host.device;
    for (EntryImage &e : d.entries) {
        d.destroy(Retired{ e.view, e.image, VK_NULL_HANDLE, e.memory, VK_NULL_HANDLE });
    }
    if (d.pool) {
        d.f.vkDestroyDescriptorPool(dev, d.pool, nullptr);
    }
    if (d.queries) {
        d.f.vkDestroyQueryPool(dev, d.queries, nullptr);
    }
    d.destroy(Retired{ VK_NULL_HANDLE, VK_NULL_HANDLE, d.fsrBuf, d.fsrMem, VK_NULL_HANDLE });
    d.destroy(Retired{ VK_NULL_HANDLE, VK_NULL_HANDLE, d.esrBuf, d.esrMem, VK_NULL_HANDLE });
    for (const Impl::Part &q : d.parts) {
        if (q.image) {
            d.destroy(Retired{ q.level0, VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE });
            d.destroy(Retired{ q.view, q.image, VK_NULL_HANDLE, q.mem, VK_NULL_HANDLE });
        }
    }
    for (const Impl::EsrNet &q : d.nets) {
        d.destroy(Retired{ VK_NULL_HANDLE, VK_NULL_HANDLE, q.acts, q.mem, VK_NULL_HANDLE });
        if (q.esr) {
            d.destroy(Retired{ q.esrView, q.esr, VK_NULL_HANDLE, q.esrMem, VK_NULL_HANDLE });
        }
    }
    for (unsigned i = 0; i < (unsigned)ShaderId::Count; i++) {
        if (d.pipe[i]) {
            d.f.vkDestroyPipeline(dev, d.pipe[i], nullptr);
        }
        if (d.layout[i]) {
            d.f.vkDestroyPipelineLayout(dev, d.layout[i], nullptr);
        }
        if (d.dsl[i]) {
            d.f.vkDestroyDescriptorSetLayout(dev, d.dsl[i], nullptr);
        }
    }
    if (d.sampler) {
        d.f.vkDestroySampler(dev, d.sampler, nullptr);
    }
}

void Backend::logCaps() const
{
    const Caps &c = caps_;
    const Impl &d = *d_;
    d.log("rte: %s (vendor %04x, device %04x), Vulkan %u.%u.%u, driver %#x", c.deviceName, c.vendorId, c.deviceId,
          VK_API_VERSION_MAJOR(c.apiVersion), VK_API_VERSION_MINOR(c.apiVersion), VK_API_VERSION_PATCH(c.apiVersion),
          c.driverVersion);
    d.log("rte: queue family %u: %u queue(s), timestamps %u bits (%.3f ns a tick), subgroup %u", d.host.queueFamily,
          c.queueCount, c.timestampBits, (double)c.timestampPeriod, c.subgroupSize);
    d.log("rte: storage RGBA8 %s, blit RGBA8 %s, storage RGBA16F %s, BC1 %s, BC2 %s, BC3 %s", c.storageRgba8 ? "yes" : "no",
          c.blitRgba8 ? "yes" : "no", c.storageRgba16f ? "yes" : "no", c.bc[1] ? "yes" : "no", c.bc[2] ? "yes" : "no",
          c.bc[3] ? "yes" : "no");
    d.log("rte: shaderFloat16 %s, shaderInt8 %s, VK_EXT_memory_budget %s, VK_KHR_push_descriptor %s, max 2D %u, "
          "storage buffer alignment %llu",
          c.shaderFloat16 ? "yes" : "no", c.shaderInt8 ? "yes" : "no", c.memoryBudget ? "yes" : "no",
          c.pushDescriptor ? "yes" : "no", c.maxImageDimension2D, (unsigned long long)c.minStorageBufferOffsetAlignment);
    d.log("rte: compute shared memory %u bytes, FSRCNN %s%s", c.maxComputeSharedMemorySize, c.fsrcnn ? "yes" : "no",
          !c.fsrcnn ? "" : c.fsrcnn16 ? ", in half precision" : d.host.float16 ? ", in 32 bits (half precision asked, not offered)" : ", in 32 bits");
    d.log("rte: large images' level 0 in row bands over frames (spread): %s", c.esrBands ? "yes" : "no");
    d.log("rte: Real-ESRGAN %s", !c.esr ? "no" : c.esrBands ? "yes, its layers in row bands (sources up to 1024 x 1024 texels in steps)"
                                                     : "yes, whole layers (sources up to 512 x 512 texels)");
}

bool Backend::canMake(const Job &job, VkFormat sourceFormat) const
{
    const Plan &p = job.plan;
    const unsigned kind = bc_kind(p.fmt);
    if (p.factor < 2 || !p.levels || p.shift >= 16 || p.w > caps_.maxImageDimension2D ||
        p.h > caps_.maxImageDimension2D || job.entry >= d_->entries.size()) {
        return false;
    }
    if ((p.algo == Algo::EasuRcas && !caps_.storageRgba16f) || (p.algo == Algo::Fsrcnn && !caps_.fsrcnn)) {
        return false;
    }
    if (p.algo == Algo::Esr &&
        (!caps_.esr ||
         (std::uint64_t)(p.w / p.factor) * (p.h / p.factor) > (job.net && caps_.esrBands ? kEsrMaxTexels : kEsrWholeTexels) ||
         p.w % p.factor || p.h % p.factor)) {
        return false;
    }
    if (kind) {
        return plan_exact(p) && caps_.bc[kind] && sourceFormat == vk_format(p.fmt);
    }
    return (plan_exact(p) ? p.shift : p.levels) <= 1 || caps_.blitRgba8;
}

void Backend::evict(std::uint32_t e)
{
    if (e >= d_->entries.size()) {
        return;
    }
    EntryImage &x = d_->entries[e];
    if (x.image) {
        d_->retire(Retired{ x.view, x.image, VK_NULL_HANDLE, x.memory, VK_NULL_HANDLE });
        held_ -= x.bytes;
    }
    x = EntryImage{};
}

const EntryImage *Backend::entry(std::uint32_t e) const
{
    return e < d_->entries.size() && d_->entries[e].image ? &d_->entries[e] : nullptr;
}

bool Backend::make(VkCommandBuffer cb, const Job &job, const Source &src, std::uint32_t net, std::uint32_t part)
{
    Impl &d = *d_;
    const Plan &p = job.plan;
    if (!cb || !src.image || !src.view || !src.w || !src.h || !canMake(job, src.format)) {
        return false;
    }
    if (net) {                          /* a network netStep finished, for this source */
        if (p.algo != Algo::Esr || net > d.nets.size()) {
            return false;
        }
        const Impl::EsrNet &q = d.nets[net - 1];
        if ((q.done != kEsrBody + 1 && q.done != kEsrBody + 2) || q.w != src.w || q.h != src.h ||
            q.wrap != (job.wrap & 3u)) {
            return false;
        }
    }
    if (part) {                         /* level 0 partWork made, for this source */
        if (net || part > d.parts.size()) {
            return false;
        }
        const Impl::Part &q = d.parts[part - 1];
        const std::uint32_t rowsAll = (q.plan.h + kShaderLocalSize - 1) / kShaderLocalSize;
        if (!q.live || q.row < rowsAll || q.plan.w != p.w || q.plan.h != p.h || q.plan.levels != p.levels ||
            q.plan.fmt != p.fmt || q.plan.algo != p.algo || q.srcW != src.w || q.srcH != src.h) {
            return false;
        }
    }
    const bool lastDone = net && d.nets[net - 1].done == kEsrBody + 2;  /* netWork recorded the last layer */
    evict(job.entry);                   /* (the scheduler evicted it first; a stale one goes) */
    const unsigned kind = bc_kind(p.fmt);
    /* s: the levels the filter and the halvings make. 2x, 4x: the shift, the game's levels below
     * it; 6x: every level, none of the game's (rte/scaler.h) */
    const std::uint32_t n = p.levels, s = plan_exact(p) ? p.shift : n, game = n > s ? n - s : 0;
    const VkFormat fmt = vk_format(p.fmt);
    const ShaderId fsrNet = caps_.fsrcnn16 ? ShaderId::Fsrcnn16 : ShaderId::Fsrcnn;  /* FSRCNN's network pass */

    /* step 1: every object */
    Made m;
    bool ok = true;
    const auto keep = [&m](VkImageView v, VkImage i, VkBuffer b, VkDeviceMemory mm) {
        m.temp.push_back(Retired{ v, i, b, mm, VK_NULL_HANDLE });
    };
    /* (transfer source on both: the emulator may read an image back, a texture dump, the tests) */
    const VkImageUsageFlags out =
        kind ? VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT
             : VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                   VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    if (part) {                         /* (its own until made: not destroyed below if this fails) */
        m.image = d.parts[part - 1].image;
        m.memory = d.parts[part - 1].mem;
        m.view = d.parts[part - 1].view;
    } else {
        ok = d.image(fmt, p.w, p.h, n, out, &m.image, &m.memory, &m.view);
    }

    /* the filter's passes: RGBA8 level 0 at the factor; BC levels 0..s-1 at factor / 2^l, each
     * into its own RGBA8 image first */
    const std::uint32_t passes = kind ? s : 1;
    std::vector<FilterStep> steps(passes);
    std::vector<VkImage> passImg(passes, VK_NULL_HANDLE);      /* BC: the pass's RGBA8 image */
    std::vector<VkImageView> passView(passes, VK_NULL_HANDLE); /* the view the pass writes */
    std::vector<VkDescriptorSet> encSet(passes, VK_NULL_HANDLE);
    std::vector<VkDeviceSize> encOff(passes, 0), encSize(passes, 0);
    VkBuffer words = VK_NULL_HANDLE;
    const ShaderId filt = filter_of(p.algo);
    /* Real-ESRGAN: the network once, at 4x (its activations, two planes of half pairs, then its
     * colour in an rgba16f image 4 w x 4 h), and esr_merge for each pass at factor / 2^l */
    VkImage esrImg = VK_NULL_HANDLE;
    VkImageView esrView = VK_NULL_HANDLE;
    VkDescriptorSet esrSet[3] = {};
    VkBuffer acts = VK_NULL_HANDLE;
    if (ok && p.algo == Algo::Esr) {
        VkDeviceMemory mm = VK_NULL_HANDLE;
        if (net) {                      /* (retired once recorded, below) */
            acts = d.nets[net - 1].acts;
        } else {
            ok = d.esrActs(src.w, src.h, &acts, &mm);
            if (ok) {
                keep(VK_NULL_HANDLE, VK_NULL_HANDLE, acts, mm);
            }
        }
        if (ok && lastDone) {           /* (the network's own, retired with it below) */
            esrImg = d.nets[net - 1].esr;
            esrView = d.nets[net - 1].esrView;
        } else if (ok) {
            ok = d.image(VK_FORMAT_R16G16B16A16_SFLOAT, src.w * kEsrScale, src.h * kEsrScale, 1,
                         VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, &esrImg, &mm, &esrView);
            if (ok) {
                keep(esrView, esrImg, VK_NULL_HANDLE, mm);
            }
        }
        const ShaderId ids[3] = { ShaderId::EsrFirst, ShaderId::Esr, ShaderId::EsrLast };
        for (int k = lastDone ? 3 : net ? 2 : 0; ok && k < 3; k++) {
            ok = (esrSet[k] = d.set(ids[k])) != VK_NULL_HANDLE;
            if (ok) {
                d.write(esrSet[k], ids[k], src.view, src.layout, k == 2 ? esrView : VK_NULL_HANDLE, VK_NULL_HANDLE,
                        d.esrBuf, 0, VK_WHOLE_SIZE, acts);
            }
        }
    }
    for (std::uint32_t l = 0; ok && l < passes; l++) {
        const std::uint32_t lw = side(p.w, l), lh = side(p.h, l);
        FilterStep &st = steps[l];
        st.push = ShaderPush{ src.w, src.h, p.factor >> l, job.wrap & 3u, lw, lh, 0, d.con };
        if (kind) {
            VkDeviceMemory mm;
            ok = d.image(VK_FORMAT_R8G8B8A8_UNORM, lw, lh, 1, VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                         &passImg[l], &mm, &passView[l]);
            if (ok) {
                keep(passView[l], passImg[l], VK_NULL_HANDLE, mm);
            }
        } else {
            ok = (passView[l] = d.view(m.image, fmt, 0, 1)) != VK_NULL_HANDLE;
            if (ok) {
                keep(passView[l], VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE);
            }
        }
        VkImageView tmpView = VK_NULL_HANDLE;
        if (ok && p.algo == Algo::EasuRcas) {
            VkDeviceMemory mm;
            ok = d.image(VK_FORMAT_R16G16B16A16_SFLOAT, lw, lh, 1, VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                         &st.tmp16, &mm, &tmpView);
            if (ok) {
                keep(tmpView, st.tmp16, VK_NULL_HANDLE, mm);
            }
        }
        if (ok && p.algo == Algo::Fsrcnn) {
            /* the network's passes: 6x is x2 then x3 on its result; 2x, 4x their own model. The
             * first reads the texture (its premultiplied luma), the second the first's luma */
            const std::uint32_t ff = p.factor >> l;
            st.nets = ff == 6 ? 2 : 1;
            std::uint32_t iw = src.w, ih = src.h;
            for (std::uint32_t k = 0; ok && k < st.nets; k++) {
                const std::uint32_t mk = ff == 6 ? 2 + k : ff;
                const std::uint32_t ow = k + 1 == st.nets ? lw : iw * mk, oh = k + 1 == st.nets ? lh : ih * mk;
                VkDeviceMemory mm;
                ok = d.image(VK_FORMAT_R32_SFLOAT, ow, oh, 1, VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                             &st.y[k], &mm, &st.yv[k]);
                if (ok) {
                    keep(st.yv[k], st.y[k], VK_NULL_HANDLE, mm);
                    ok = (st.n[k] = d.set(fsrNet)) != VK_NULL_HANDLE;
                }
                if (ok) {
                    st.np[k] = ShaderPush{ iw, ih, mk, job.wrap & 3u, ow, oh, k ? 1u : 0u, 0.0f };
                    d.write(st.n[k], fsrNet, k ? st.yv[k - 1] : src.view, k ? kGen : src.layout, st.yv[k],
                            VK_NULL_HANDLE, d.fsrBuf, 0, VK_WHOLE_SIZE);
                }
                iw = ow;
                ih = oh;
            }
        }
        if (part) {
            continue;                   /* (level 0 is made) */
        }
        if (ok) {
            ok = (st.a = d.set(filt)) != VK_NULL_HANDLE;
        }
        if (ok && p.algo == Algo::EasuRcas) {
            ok = (st.b = d.set(ShaderId::Rcas)) != VK_NULL_HANDLE;
        }
        if (ok) {
            if (p.algo == Algo::EasuRcas) {
                d.write(st.a, filt, src.view, src.layout, tmpView, VK_NULL_HANDLE, VK_NULL_HANDLE, 0, 0);
                d.write(st.b, ShaderId::Rcas, tmpView, kGen, passView[l], src.view, VK_NULL_HANDLE, 0, 0);
            } else if (p.algo == Algo::Fsrcnn) {
                d.write(st.a, filt, st.yv[st.nets - 1], kGen, passView[l], src.view, VK_NULL_HANDLE, 0, 0);
            } else if (p.algo == Algo::Esr) {
                d.write(st.a, filt, esrView, kGen, passView[l], src.view, VK_NULL_HANDLE, 0, 0);
            } else {
                d.write(st.a, filt, src.view, src.layout, passView[l], VK_NULL_HANDLE, VK_NULL_HANDLE, 0, 0);
            }
        }
    }
    if (ok && kind && s) {              /* the blocks' buffer, a level's words at an aligned offset */
        const VkDeviceSize align = caps_.minStorageBufferOffsetAlignment > 16 ? caps_.minStorageBufferOffsetAlignment : 16;
        VkDeviceSize size = 0;
        for (std::uint32_t l = 0; l < s; l++) {
            encOff[l] = (size + align - 1) / align * align;
            encSize[l] = bc_words(kind, side(p.w, l), side(p.h, l)) * 4;
            size = encOff[l] + encSize[l];
        }
        VkBufferCreateInfo bi{ VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
        bi.size = size;
        bi.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
        VkDeviceMemory mm = VK_NULL_HANDLE;
        ok = d.f.vkCreateBuffer(d.host.device, &bi, nullptr, &words) == VK_SUCCESS;
        if (ok) {
            VkMemoryRequirements r;
            d.f.vkGetBufferMemoryRequirements(d.host.device, words, &r);
            mm = d.alloc(r);
            ok = mm && d.f.vkBindBufferMemory(d.host.device, words, mm, 0) == VK_SUCCESS;
        } else {
            words = VK_NULL_HANDLE;
        }
        if (words || mm) {
            keep(VK_NULL_HANDLE, VK_NULL_HANDLE, words, mm);
        }
        for (std::uint32_t l = 0; ok && l < s; l++) {
            ok = (encSet[l] = d.set(ShaderId::BcEncode)) != VK_NULL_HANDLE;
            if (ok) {
                d.write(encSet[l], ShaderId::BcEncode, passView[l], kGen, VK_NULL_HANDLE, VK_NULL_HANDLE, words,
                        encOff[l], encSize[l]);
            }
        }
    }
    /* RGBA8: the game's levels by copy_level, each into its own level's view */
    std::vector<VkDescriptorSet> copySet(kind ? 0 : game, VK_NULL_HANDLE);
    for (std::uint32_t j = 0; ok && !kind && j < game; j++) {
        const VkImageView v = d.view(m.image, fmt, s + j, 1);
        ok = v != VK_NULL_HANDLE;
        if (ok) {
            keep(v, VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE);
            ok = (copySet[j] = d.set(ShaderId::CopyLevel)) != VK_NULL_HANDLE;
        }
        if (ok) {
            d.write(copySet[j], ShaderId::CopyLevel, src.view, src.layout, v, VK_NULL_HANDLE, VK_NULL_HANDLE, 0, 0);
        }
    }
    if (!ok) {                          /* nothing recorded: everything goes at once */
        for (const Retired &r : m.temp) {
            d.destroy(r);
        }
        if (!part) {
            d.destroy(Retired{ m.view, m.image, VK_NULL_HANDLE, m.memory, VK_NULL_HANDLE });
        }
        return false;                   /* (the sets stay in the pool until it is retired) */
    }

    /* step 2: the recording */
    d.beginWork(cb);
    if (p.algo == Algo::Fsrcnn && !d.fsrUploaded) {
        /* the weights, once: by the first command buffer that uses them (a later one's frame barrier
         * above orders its reads after this write) */
        const VkDeviceSize total = d.fsrData.size() * sizeof(float), chunk = 65536;
        for (VkDeviceSize o = 0; o < total; o += chunk) {
            const VkDeviceSize nb = total - o < chunk ? total - o : chunk;
            d.cmdUpdateBuffer(cb, d.fsrBuf, o, nb, reinterpret_cast<const char *>(d.fsrData.data()) + o);
        }
        d.memBarrier(cb, kXfer, VK_ACCESS_TRANSFER_WRITE_BIT, kCS, VK_ACCESS_SHADER_READ_BIT);
        d.fsrUploaded = true;
    }
    if (p.algo == Algo::Esr) {          /* the network: 34 layers, each after the one before */
        d.uploadEsr(cb);
        if (!lastDone) {
            d.barrier(cb, esrImg, kAll, VK_IMAGE_LAYOUT_UNDEFINED, kGen, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, 0, kCS,
                      VK_ACCESS_SHADER_WRITE_BIT);
            if (!net) {
                d.esrLayers(cb, esrSet[0], esrSet[1], src.w, src.h, job.wrap, 0, kEsrBody + 1);
            }
            d.memBarrier(cb, kCS, VK_ACCESS_SHADER_WRITE_BIT, kCS,
                         VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT);
            const ShaderPush np{ src.w, src.h, kEsrScale, job.wrap & 3u, src.w, src.h, 0, 0.0f };  /* (plane 0) */
            d.dispatch(cb, ShaderId::EsrLast, esrSet[2], np);
        }
        d.barrier(cb, esrImg, kAll, kGen, kGen, kCS, VK_ACCESS_SHADER_WRITE_BIT, kCS, VK_ACCESS_SHADER_READ_BIT);
    }
    const VkImageLayout outFirst = kind ? kTD : kGen;
    if (part) {                         /* level 0 written in earlier frames' bands; the rest new */
        d.barrier(cb, m.image, levels_of(0, 1), kGen, kGen, kCS, VK_ACCESS_SHADER_WRITE_BIT, kCS | kXfer,
                  VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_TRANSFER_READ_BIT);
        if (n > 1) {
            d.barrier(cb, m.image, levels_of(1, n - 1), VK_IMAGE_LAYOUT_UNDEFINED, kGen,
                      VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, 0, kCS, VK_ACCESS_SHADER_WRITE_BIT);
        }
    } else {
        d.barrier(cb, m.image, kAll, VK_IMAGE_LAYOUT_UNDEFINED, outFirst, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, 0,
                  kind ? kXfer : kCS, kind ? VK_ACCESS_TRANSFER_WRITE_BIT : VK_ACCESS_SHADER_WRITE_BIT);
    }
    for (std::uint32_t l = 0; !part && l < passes; l++) {
        const FilterStep &st = steps[l];
        if (kind) {
            d.barrier(cb, passImg[l], kAll, VK_IMAGE_LAYOUT_UNDEFINED, kGen, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, 0, kCS,
                      VK_ACCESS_SHADER_WRITE_BIT);
        }
        if (p.algo == Algo::EasuRcas) {
            d.barrier(cb, st.tmp16, kAll, VK_IMAGE_LAYOUT_UNDEFINED, kGen, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, 0, kCS,
                      VK_ACCESS_SHADER_WRITE_BIT);
            d.dispatch(cb, filt, st.a, st.push);
            d.barrier(cb, st.tmp16, kAll, kGen, kGen, kCS, VK_ACCESS_SHADER_WRITE_BIT, kCS, VK_ACCESS_SHADER_READ_BIT);
            d.dispatch(cb, ShaderId::Rcas, st.b, st.push);
        } else if (p.algo == Algo::Fsrcnn) {
            for (std::uint32_t k = 0; k < st.nets; k++) {
                d.barrier(cb, st.y[k], kAll, VK_IMAGE_LAYOUT_UNDEFINED, kGen, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, 0, kCS,
                          VK_ACCESS_SHADER_WRITE_BIT);
                d.dispatch(cb, fsrNet, st.n[k], st.np[k]);
                d.barrier(cb, st.y[k], kAll, kGen, kGen, kCS, VK_ACCESS_SHADER_WRITE_BIT, kCS, VK_ACCESS_SHADER_READ_BIT);
            }
            d.dispatch(cb, filt, st.a, st.push);
        } else {
            d.dispatch(cb, filt, st.a, st.push);
        }
    }
    if (kind) {
        if (s) {
            for (std::uint32_t l = 0; l < s; l++) {
                d.barrier(cb, passImg[l], kAll, kGen, kGen, kCS, VK_ACCESS_SHADER_WRITE_BIT, kCS,
                          VK_ACCESS_SHADER_READ_BIT);
                const std::uint32_t lw = side(p.w, l), lh = side(p.h, l);
                const ShaderPush ep{ lw, lh, 1, 0, (lw + 3) / 4, (lh + 3) / 4, kind, 0.0f };
                d.dispatch(cb, ShaderId::BcEncode, encSet[l], ep);
            }
            d.memBarrier(cb, kCS, VK_ACCESS_SHADER_WRITE_BIT, kXfer, VK_ACCESS_TRANSFER_READ_BIT);
            for (std::uint32_t l = 0; l < s; l++) {
                VkBufferImageCopy c{};
                c.bufferOffset = encOff[l];
                c.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, l, 0, 1 };
                c.imageExtent = { side(p.w, l), side(p.h, l), 1 };
                d.f.vkCmdCopyBufferToImage(cb, words, m.image, kTD, 1, &c);
            }
        }
        if (game) {                     /* the game's blocks as they are */
            d.barrier(cb, src.image, levels_of(0, game), src.layout, kTS, kReaders, 0, kXfer,
                      VK_ACCESS_TRANSFER_READ_BIT);
            std::vector<VkImageCopy> r(game);
            for (std::uint32_t j = 0; j < game; j++) {
                r[j] = VkImageCopy{};
                r[j].srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, j, 0, 1 };
                r[j].dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, s + j, 0, 1 };
                r[j].extent = { side(src.w, j), side(src.h, j), 1 };
            }
            d.f.vkCmdCopyImage(cb, src.image, kTS, m.image, kTD, game, r.data());
            d.barrier(cb, src.image, levels_of(0, game), kTS, src.layout, kXfer, 0, kReaders, VK_ACCESS_SHADER_READ_BIT);
        }
        d.barrier(cb, m.image, kAll, kTD, kRO, kXfer, VK_ACCESS_TRANSFER_WRITE_BIT, kReaders, VK_ACCESS_SHADER_READ_BIT);
    } else {
        for (std::uint32_t j = 0; j < game; j++) {
            const ShaderPush cp{ side(src.w, j), side(src.h, j), 1, 0, side(p.w, s + j), side(p.h, s + j), j, 0.0f };
            d.dispatch(cb, ShaderId::CopyLevel, copySet[j], cp);
        }
        if (s > 1) {                    /* levels 1..s-1: level 0 halved, and halved again (OGBox's blits) */
            d.barrier(cb, m.image, levels_of(0, 1), kGen, kTS, kCS, VK_ACCESS_SHADER_WRITE_BIT, kXfer,
                      VK_ACCESS_TRANSFER_READ_BIT);
            d.barrier(cb, m.image, levels_of(1, s - 1), kGen, kTD, kCS, 0, kXfer, VK_ACCESS_TRANSFER_WRITE_BIT);
            for (std::uint32_t l = 1; l < s; l++) {
                VkImageBlit r{};
                r.srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, l - 1, 0, 1 };
                r.srcOffsets[1] = { (std::int32_t)side(p.w, l - 1), (std::int32_t)side(p.h, l - 1), 1 };
                r.dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, l, 0, 1 };
                r.dstOffsets[1] = { (std::int32_t)side(p.w, l), (std::int32_t)side(p.h, l), 1 };
                d.f.vkCmdBlitImage(cb, m.image, kTS, m.image, kTD, 1, &r, VK_FILTER_LINEAR);
                d.barrier(cb, m.image, levels_of(l, 1), kTD, kTS, kXfer, VK_ACCESS_TRANSFER_WRITE_BIT, kXfer,
                          VK_ACCESS_TRANSFER_READ_BIT);
            }
            d.barrier(cb, m.image, levels_of(0, s), kTS, kRO, kXfer, VK_ACCESS_TRANSFER_WRITE_BIT, kReaders,
                      VK_ACCESS_SHADER_READ_BIT);
        } else {
            d.barrier(cb, m.image, levels_of(0, 1), kGen, kRO, kCS, VK_ACCESS_SHADER_WRITE_BIT, kReaders,
                      VK_ACCESS_SHADER_READ_BIT);
        }
        if (s < n) {
            d.barrier(cb, m.image, levels_of(s, n - s), kGen, kRO, kCS, VK_ACCESS_SHADER_WRITE_BIT, kReaders,
                      VK_ACCESS_SHADER_READ_BIT);
        }
    }
    for (const Retired &r : m.temp) {
        d.retire(r);
    }
    if (net) {                          /* the network's activations (and colour image), used up */
        d.retireNet(d.nets[net - 1]);
    }
    if (part) {                         /* its image is the entry's now; its level-0 view goes */
        d.retire(Retired{ d.parts[part - 1].level0, VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE });
        d.parts[part - 1] = Impl::Part{};
    }
    EntryImage &e = d.entries[job.entry];
    e.image = m.image;
    e.view = m.view;
    e.memory = m.memory;
    e.shift = p.shift;
    e.factor = p.factor;
    e.levels = n;
    e.fmt = p.fmt;
    e.bytes = p.bytes;
    held_ += p.bytes;
    {
        const std::uint32_t slot = (std::uint32_t)(d.frame % kRing);
        d.slotJobs[slot]++;
        d.slotPx[slot] += part ? 0 : (std::uint64_t)p.w * p.h;   /* (a part's counted by its bands) */
        d.slotAlgos[slot] |= 1u << ((unsigned)p.algo & 7u);
    }
    return true;
}

std::uint32_t Backend::partOpen(const Job &job, const Source &src)
{
    Impl &d = *d_;
    const Plan &p = job.plan;
    if (!caps_.esrBands || bc_kind(p.fmt) || !banded_filter((unsigned)filter_of(p.algo)) || !src.view || !src.w ||
        !src.h || !canMake(job, src.format)) {
        return 0;
    }
    std::uint32_t id = 0;
    while (id < d.parts.size() && d.parts[id].live) {
        id++;
    }
    if (id == d.parts.size()) {
        d.parts.emplace_back();
    }
    Impl::Part q;
    const VkFormat fmt = vk_format(p.fmt);
    const VkImageUsageFlags out = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT |
                                  VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    if (!d.image(fmt, p.w, p.h, p.levels, out, &q.image, &q.mem, &q.view)) {
        return 0;
    }
    if (!(q.level0 = d.view(q.image, fmt, 0, 1))) {
        d.destroy(Retired{ q.view, q.image, VK_NULL_HANDLE, q.mem, VK_NULL_HANDLE });
        return 0;
    }
    q.live = true;
    q.plan = p;
    q.srcW = src.w;
    q.srcH = src.h;
    q.wrap = job.wrap & 3u;
    d.parts[id] = q;
    return id + 1;
}

std::uint32_t Backend::partWork(VkCommandBuffer cb, std::uint32_t part, const Source &src, std::uint64_t texels)
{
    Impl &d = *d_;
    if (!part || part > d.parts.size() || !d.parts[part - 1].live) {
        return kPartFailed;
    }
    Impl::Part &q = d.parts[part - 1];
    const Plan &p = q.plan;
    const std::uint32_t L = kShaderLocalSize, rowsAll = (p.h + L - 1) / L;
    if (q.row >= rowsAll) {
        return 0;
    }
    if (!cb || !src.view || src.w != q.srcW || src.h != q.srcH) {
        return kPartFailed;
    }
    const ShaderId filt = filter_of(p.algo);
    const VkDescriptorSet s = d.set(filt);  /* (this recording's: a pool may go) */
    if (!s) {
        return rowsAll - q.row;
    }
    d.write(s, filt, src.view, src.layout, q.level0, VK_NULL_HANDLE, VK_NULL_HANDLE, 0, 0);
    const std::uint64_t perRow = (std::uint64_t)p.w * L, fit = texels / perRow;
    const std::uint32_t rows = (std::uint32_t)(fit < 1 ? 1 : fit < rowsAll - q.row ? fit : rowsAll - q.row);
    d.beginWork(cb);
    if (q.row == 0) {
        d.barrier(cb, q.image, kAll, VK_IMAGE_LAYOUT_UNDEFINED, kGen, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, 0, kCS,
                  VK_ACCESS_SHADER_WRITE_BIT);
    } else {                            /* after the earlier frames' bands (other rows, the same image) */
        d.barrier(cb, q.image, levels_of(0, 1), kGen, kGen, kCS, VK_ACCESS_SHADER_WRITE_BIT, kCS,
                  VK_ACCESS_SHADER_WRITE_BIT);
    }
    const ShaderPush sp{ src.w, src.h, p.factor, q.wrap, p.w, p.h, 0, d.con };
    d.dispatchRows(cb, filt, s, sp, q.row, rows);
    const std::uint32_t end = q.row + rows;
    const std::uint64_t px = (std::uint64_t)p.w * ((std::uint64_t)end * L < p.h ? end * L - q.row * L : p.h - q.row * L);
    q.row = end;
    const std::uint32_t slot = (std::uint32_t)(d.frame % kRing);
    d.slotPx[slot] += px;               /* (the filter's cost learnt from its bands too) */
    d.slotAlgos[slot] |= 1u << ((unsigned)p.algo & 7u);
    return rowsAll - q.row;
}

void Backend::partCancel(std::uint32_t part)
{
    Impl &d = *d_;
    if (part && part <= d.parts.size() && d.parts[part - 1].live) {
        d.retirePart(d.parts[part - 1]);
    }
}

std::uint32_t Backend::netBegin(VkCommandBuffer cb, const Source &src, unsigned wrap)
{
    return cb ? netOpen(src, wrap, cb) : 0;
}

std::uint32_t Backend::netOpen(const Source &src, unsigned wrap, VkCommandBuffer cb)
{
    Impl &d = *d_;
    if ((!cb && !caps_.esrBands) || !caps_.esr || !src.view || !src.w || !src.h ||
        (std::uint64_t)src.w * src.h > (caps_.esrBands ? kEsrMaxTexels : kEsrWholeTexels)) {
        return 0;
    }
    std::uint32_t id = 0;
    while (id < d.nets.size() && d.nets[id].live) {
        id++;
    }
    if (id == d.nets.size()) {
        d.nets.emplace_back();
    }
    Impl::EsrNet q;
    if (!d.esrActs(src.w, src.h, &q.acts, &q.mem)) {
        return 0;
    }
    q.w = src.w;
    q.h = src.h;
    q.wrap = wrap & 3u;
    q.live = true;
    if (!cb) {                          /* netOpen: every layer in netWork's bands, the first too (it
                                           reads the source then): nothing recorded here */
        d.nets[id] = q;
        return id + 1;
    }
    const VkDescriptorSet s = d.set(ShaderId::EsrFirst);
    if (!s) {
        d.destroy(Retired{ VK_NULL_HANDLE, VK_NULL_HANDLE, q.acts, q.mem, VK_NULL_HANDLE });
        return 0;
    }
    d.write(s, ShaderId::EsrFirst, src.view, src.layout, VK_NULL_HANDLE, VK_NULL_HANDLE, d.esrBuf, 0, VK_WHOLE_SIZE,
            q.acts);
    d.beginWork(cb);
    d.uploadEsr(cb);
    d.esrLayers(cb, s, VK_NULL_HANDLE, q.w, q.h, q.wrap, 0, 1);
    q.done = 1;
    d.nets[id] = q;
    return id + 1;
}

std::uint32_t Backend::netStep(VkCommandBuffer cb, std::uint32_t net, std::uint32_t layers)
{
    Impl &d = *d_;
    if (!net || net > d.nets.size() || !d.nets[net - 1].live) {
        return 0;
    }
    Impl::EsrNet &q = d.nets[net - 1];
    const std::uint32_t end = kEsrBody + 1, to = layers < end - q.done ? q.done + layers : end;
    if (cb && to > q.done) {
        const VkDescriptorSet s = d.set(ShaderId::Esr);
        if (s) {
            d.write(s, ShaderId::Esr, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_GENERAL, VK_NULL_HANDLE, VK_NULL_HANDLE,
                    d.esrBuf, 0, VK_WHOLE_SIZE, q.acts);
            d.beginWork(cb);
            d.esrLayers(cb, VK_NULL_HANDLE, s, q.w, q.h, q.wrap, q.done, to);
            q.done = to;
        }
    }
    return end - q.done;
}

std::uint32_t Backend::netWork(VkCommandBuffer cb, std::uint32_t net, std::uint64_t texels, const Source *src)
{
    Impl &d = *d_;
    if (!net || net > d.nets.size() || !d.nets[net - 1].live) {
        return 0;
    }
    Impl::EsrNet &q = d.nets[net - 1];
    if (!caps_.esrBands) {
        const std::uint64_t layer = (std::uint64_t)q.w * q.h, n = texels / layer;
        return netStep(cb, net, n ? (std::uint32_t)(n < kEsrBody + 1 ? n : kEsrBody + 1) : 1u);
    }
    const std::uint32_t end = kEsrBody + 2, L = kShaderLocalSize, rowsAll = (q.h + L - 1) / L;
    const std::uint64_t perRow = (std::uint64_t)q.w * L;
    if (!cb || q.done >= end) {
        return end - q.done;
    }
    const VkAccessFlags rw = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
    VkDescriptorSet first = VK_NULL_HANDLE, body = VK_NULL_HANDLE, lastSet = VK_NULL_HANDLE;  /* (this
                                                                     recording's: a pool may go) */
    std::uint64_t budget = texels, units = 0;
    bool began = false;
    while (q.done < end) {
        const bool last = q.done == kEsrBody + 1, head = q.done == 0;
        if (head && !first) {           /* the first layer reads the texture: its source now */
            if (!src || !src->view || src->w != q.w || src->h != q.h) {
                break;
            }
            first = d.set(ShaderId::EsrFirst);
            if (!first) {
                break;
            }
            d.write(first, ShaderId::EsrFirst, src->view, src->layout, VK_NULL_HANDLE, VK_NULL_HANDLE, d.esrBuf, 0,
                    VK_WHOLE_SIZE, q.acts);
        } else if (last && !lastSet) {         /* the last layer reads the texture (its residual): its source now */
            if (!src || !src->view || src->w != q.w || src->h != q.h) {
                break;
            }
            VkDeviceMemory mm = VK_NULL_HANDLE;
            if (!q.esr) {
                if (!d.image(VK_FORMAT_R16G16B16A16_SFLOAT, q.w * kEsrScale, q.h * kEsrScale, 1,
                             VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, &q.esr, &mm, &q.esrView)) {
                    break;
                }
                q.esrMem = mm;
            }
            lastSet = d.set(ShaderId::EsrLast);
            if (!lastSet) {
                break;
            }
            d.write(lastSet, ShaderId::EsrLast, src->view, src->layout, q.esrView, VK_NULL_HANDLE, d.esrBuf, 0,
                    VK_WHOLE_SIZE, q.acts);
        } else if (!head && !last && !body) {
            body = d.set(ShaderId::Esr);
            if (!body) {
                break;
            }
            d.write(body, ShaderId::Esr, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_GENERAL, VK_NULL_HANDLE, VK_NULL_HANDLE,
                    d.esrBuf, 0, VK_WHOLE_SIZE, q.acts);
        }
        std::uint64_t fit = budget / perRow;
        if (!fit && !began) {
            fit = 1;                    /* at least one band */
        }
        if (!fit) {
            break;
        }
        const std::uint32_t rows = (std::uint32_t)(fit < rowsAll - q.row ? fit : rowsAll - q.row);
        if (!began) {
            d.beginWork(cb);
            d.uploadEsr(cb);
            began = true;
        }
        if (q.row == 0) {               /* a layer's first band: after the layer before (whole) */
            d.memBarrier(cb, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_WRITE_BIT,
                         VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, rw);
            if (last) {
                d.barrier(cb, q.esr, VkImageSubresourceRange{ VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
                          VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, 0,
                          VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_WRITE_BIT);
            }
        }
        ShaderPush np{ q.w, q.h, kEsrScale, q.wrap & 3u, q.w, q.h, 0, 0.0f };
        if (head) {
            np.mode = 0;                /* -> plane 0 */
            d.dispatchRows(cb, ShaderId::EsrFirst, first, np, q.row, rows);
        } else if (last) {
            np.mode = 0;                /* (reads plane 0: the body's last layer, 32, wrote it) */
            d.dispatchRows(cb, ShaderId::EsrLast, lastSet, np, q.row, rows);
        } else {
            const std::uint32_t k = q.done;
            np.mode = k | ((k + 1) & 1u) << 16 | (k & 1u) << 17;
            d.dispatchRows(cb, ShaderId::Esr, body, np, q.row, rows);
        }
        const std::uint64_t used = (std::uint64_t)rows * perRow;
        units += used;
        budget = budget > used ? budget - used : 0;
        q.row += rows;
        if (q.row >= rowsAll) {
            q.row = 0;
            q.done++;
        }
    }
    if (q.done == end) {                /* the colour, for make's passes to read */
        d.memBarrier(cb, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_WRITE_BIT,
                     VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT);
    }
    d.slotUnits[d.frame % kRing] += units;
    return end - q.done;
}

void Backend::netCancel(std::uint32_t net)
{
    Impl &d = *d_;
    if (!net || net > d.nets.size() || !d.nets[net - 1].live) {
        return;
    }
    d.retireNet(d.nets[net - 1]);
}

void Backend::finishFrame(VkCommandBuffer cb)
{
    Impl &d = *d_;
    const std::uint32_t slot = (std::uint32_t)(d.frame % kRing);
    if (d.began && d.queries && cb) {
        d.f.vkCmdWriteTimestamp(cb, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, d.queries, 2 * slot + 1);
        d.slotUsed[slot] = true;
    }
    d.began = false;
    d.frame++;
    /* the oldest frame in the ring, if it measured anything and the GPU has finished it (no wait) */
    const std::uint32_t old = (std::uint32_t)(d.frame % kRing);
    if (d.queries && d.slotUsed[old]) {
        std::uint64_t t[2];
        if (d.f.vkGetQueryPoolResults(d.host.device, d.queries, 2 * old, 2, sizeof(t), t, sizeof(t[0]),
                                      VK_QUERY_RESULT_64_BIT) == VK_SUCCESS) {
            const std::uint64_t ticks = ((t[1] & d.tsMask) - (t[0] & d.tsMask)) & d.tsMask;
            gpuMs_ = (double)ticks * (double)caps_.timestampPeriod * 1.0e-6;
            stats_.frames++;
            stats_.msSum += gpuMs_;
            stats_.msMax = gpuMs_ > stats_.msMax ? gpuMs_ : stats_.msMax;
            stats_.jobs += d.slotJobs[old];
            stats_.px += d.slotPx[old];
            const std::uint32_t a = d.slotAlgos[old];
            /* A frame's timestamps take in more than RTE's work (a console log: an Esr layer's cost
             * read 13-20 ns a texel from steps of millions of texels, up to 1900 from steps of a few
             * thousand; the edge filter's 0.2 to 38 ns a texel frame by frame), and steps in bands
             * are small: each cost is learnt from the sums of many frames' time and work, once they
             * hold kLearnPx texels (a filter's) or kLearnUnits layer texels (a network's) */
            const auto learn = [](double &m, double ms, std::uint64_t n) {
                const double ns = ms * 1.0e6 / (double)n;
                m = m < 0.0 ? ns : 0.75 * m + 0.25 * ns;
            };
            if (d.slotPx[old] && a && !(a & (a - 1))) {     /* one filter alone: its cost a texel */
                unsigned k = 0;
                while (!(a >> k & 1u)) {
                    k++;
                }
                d.learnMs[k] += gpuMs_;
                d.learnPx[k] += d.slotPx[old];
                if (d.learnPx[k] >= kLearnPx) {
                    learn(stats_.nsPerPx[k], d.learnMs[k], d.learnPx[k]);
                    d.learnMs[k] = 0.0;
                    d.learnPx[k] = 0;
                }
            }
            stats_.netUnits += d.slotUnits[old];
            if (!a && d.slotUnits[old]) {   /* network steps alone: a layer's cost a source texel */
                d.learnNetMs += gpuMs_;
                d.learnUnits += d.slotUnits[old];
                if (d.learnUnits >= kLearnUnits) {
                    learn(stats_.nsPerNetUnit, d.learnNetMs, d.learnUnits);
                    d.learnNetMs = 0.0;
                    d.learnUnits = 0;
                }
            }
        }
        d.slotUsed[old] = false;        /* (its next frame resets it before writing) */
    }
    d.slotJobs[old] = 0;                /* the ring slot this frame starts on */
    d.slotPx[old] = 0;
    d.slotAlgos[old] = 0;
    d.slotUnits[old] = 0;
}

Backend::GpuStats Backend::gpuStats(bool reset)
{
    const GpuStats s = stats_;
    if (reset) {
        stats_.frames = 0;
        stats_.msSum = stats_.msMax = 0.0;
        stats_.jobs = stats_.px = stats_.netUnits = 0;  /* (the costs a texel stay learnt) */
    }
    return s;
}

bool BackendExecutor::canMake()
{
    return !h_.canMake || h_.canMake(h_.user);
}

void BackendExecutor::evicted(std::uint32_t entry)
{
    if (h_.evicted) {
        h_.evicted(h_.user, entry);
    }
    b_.evict(entry);
}

bool BackendExecutor::make(const Job &job)
{
    Source src;
    if (!h_.source || !h_.source(h_.user, job.id, &src) || !b_.make(cb_, job, src, job.net, job.part)) {
        return false;
    }
    if (h_.made) {
        h_.made(h_.user, job.entry, *b_.entry(job.entry));
    }
    return true;
}

static_assert(kNetMaxTexels == kEsrMaxTexels && kNetBodyLayers == kEsrBody, "the scheduler's Esr limits");

double BackendExecutor::nsPerPx(Algo a)
{
    const unsigned k = static_cast<unsigned>(a);
    return k < 8 ? b_.gpuStats(false).nsPerPx[k] : -1.0;
}

double BackendExecutor::nsPerNetUnit()
{
    return b_.gpuStats(false).nsPerNetUnit;
}

std::uint32_t BackendExecutor::netBegin(const Job &job)
{
    Source src;
    if (!h_.source || !h_.source(h_.user, job.id, &src)) {
        return 0;
    }
    if (b_.caps().esrBands) {
        return b_.netOpen(src, job.wrap & 3u);  /* the first layer in netWork's bands too */
    }
    return b_.netBegin(cb_, src, job.wrap & 3u);
}

std::uint32_t BackendExecutor::netStep(std::uint32_t net, std::uint32_t layers)
{
    return b_.netStep(cb_, net, layers);
}

std::uint32_t BackendExecutor::netWork(const Job &job, std::uint32_t layers, std::uint64_t texels)
{
    if (!b_.caps().esrBands) {
        return b_.netStep(cb_, job.net, layers ? layers : 1);
    }
    Source src;
    const bool have = job.id != kNoObject && h_.source && h_.source(h_.user, job.id, &src);
    return b_.netWork(cb_, job.net, texels, have ? &src : nullptr);
}

bool BackendExecutor::partBands()
{
    return b_.caps().esrBands;
}

std::uint32_t BackendExecutor::partOpen(const Job &job)
{
    Source src;
    if (!h_.source || !h_.source(h_.user, job.id, &src)) {
        return 0;
    }
    return b_.partOpen(job, src);
}

std::uint32_t BackendExecutor::partWork(const Job &job, std::uint64_t texels)
{
    Source src;
    if (job.id == kNoObject || !h_.source || !h_.source(h_.user, job.id, &src)) {
        return kPartFailed;
    }
    return b_.partWork(cb_, job.part, src, texels);
}

void BackendExecutor::partCancel(std::uint32_t part)
{
    b_.partCancel(part);
}

bool BackendExecutor::netBands()
{
    return b_.caps().esrBands;
}

void BackendExecutor::netCancel(std::uint32_t net)
{
    b_.netCancel(net);
}

} // namespace vk
} // namespace rte
