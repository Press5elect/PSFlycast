/*
 * RTE - Runtime Texture Enhancement
 * Copyright (C) 2026 Press5elect
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Additional terms (GPL-3.0 section 7(b)): keep the attribution "RTE by Press5elect"; see NOTICE.
 * Additional terms (GPL-3.0 section 7(b)): keep the attribution "OGBox by Press5elect" for the
 * schedule taken from OGBox's vk/draw.c (up_defined, up_stage_slot, hle_draw_texup_frame,
 * up_make); see NOTICE.
 *
 * TextureScheduler: when a texture's enhanced image is made, and which image a texture samples.
 *
 * The emulator's render thread drives it (one thread; nothing here is locked):
 *  - defined(id, key, desc) each time the emulator (re)defines an object's texels. Other texels
 *    than its image's unlink it at once (it samples its own) and its wait starts over; texels
 *    whose key the cache holds link it to that image at once.
 *  - touched(id, clamp) when a sampler that may read the enhanced image (the adapter's rule)
 *    reads it: it marks the object wanted and returns the cache entry to sample, or -1 (its own).
 *  - frameEnd(executor) once a frame, outside any render pass: the frame count moves on and the
 *    objects due (texels the same for stableFrames, sampled within recentFrames, no live image)
 *    get their images, within frameJobs images and framePx texels a frame. The executor makes
 *    each image on the GPU, recording into the emulator's command buffer: the emulator's later
 *    commands in the same submission see it, so nothing waits.
 *
 * Staleness: an object linked to (entry, generation) samples its own texture once that entry is
 * evicted (the generation moved), and a redefinition unlinks it; a job is made and linked within
 * one frameEnd, so no job outlives the state it was planned from.
 *
 * Spread (Config::spread with Fsrcnn or Esr; OGBox's up_upgrades and up_esr): new images
 * are made by EdgeLanczos2, and in a frame that makes no new image the configured filter redoes
 * one or more of them that were sampled lately, within Config::spreadMs of GPU time by the
 * executor's learnt cost (nsPerPx, nsPerNetUnit; 4 ns a texel and 25 ns a layer and source texel
 * until learnt), one job over that budget at most every 4 frames. The new image goes in a new
 * entry; the edge filter's entry is then dropped (Executor::evicted) and every object of those
 * texels linked to the new one. Esr runs one network at a time: netBegin (its first layer, or in bands nothing), netWork
 * (its layers, as many as fit, in row bands where the executor can) in later frames, and make with
 * the finished network. A network belongs to its edge-filter image (the cache entry), not to the
 * object it began from: an emulator's object may go and come back (PCSX2's hash cache lets an
 * unused texture go after 30 frames) while the network goes on; it is let go when that image
 * goes, or when no object of its texels is live for kNetWaitFrames. An upgrade that cannot be
 * made leaves the edge filter's image. A first image over the budget is made in row bands where the
 * executor can (partBands, partOpen, partWork, then make with job.part), one at a time, waiting
 * for an object of its texels like a network; its objects sample nothing (the game's texture) till
 * then.
 */
#ifndef RTE_SCHEDULER_H
#define RTE_SCHEDULER_H

#include "rte/cache.h"
#include "rte/config.h"
#include "rte/registry.h"
#include "rte/scaler.h"
#include "rte/stats.h"

#include <cstdint>
#include <vector>

namespace rte {

/* One image to make */
struct Job {
    std::uint32_t id = 0;       /* the adapter's object */
    Key key = 0;
    Plan plan;
    std::uint32_t entry = 0;    /* the cache entry it goes in (the adapter's image array index) */
    std::uint32_t wrap = 0;     /* bits 0, 1: the filter wraps on x, y (no sampler clamped it) */
    std::uint32_t net = 0;      /* Esr spread: the network netStep finished for this source (0: none) */
    std::uint32_t part = 0;     /* spread: level 0 partWork made in bands for this source (0: none) */
};

/* Esr: the largest source a network is begun for (= vk::kEsrMaxTexels: its activations, 256 MiB;
 * the executor refuses what it cannot run), and its body's layers (rte/reference.h kEsrBody) */
constexpr std::uint64_t kNetMaxTexels = 1024u * 1024u;
constexpr std::uint32_t kNetBodyLayers = 32;
/* Job::id when no object of the job's texels is live */
constexpr std::uint32_t kNoObject = 0xFFFFFFFFu;
/* Esr: frames a network waits for an object of its texels before it is let go (and a large
 * image's level 0 in bands, Executor::partOpen) */
constexpr std::uint64_t kNetWaitFrames = 600;
/* Executor::partWork: the image cannot be made from this source */
constexpr std::uint32_t kPartFailed = 0xFFFFFFFFu;

/* The adapter's GPU side, called from frameEnd */
class Executor {
public:
    virtual ~Executor() = default;
    /* Whether another image can be made now (OGBox: bindless slots left); false ends the frame's
     * making. Asked before each image and each Esr network step: the adapter may end its own render
     * pass here, before RTE's first command of the frame */
    virtual bool canMake() = 0;
    /* The image of entry went (the budget): free it once no submission samples it */
    virtual void evicted(std::uint32_t entry) = 0;
    /* Record job's image: true made, false not (the object is not tried again until redefined) */
    virtual bool make(const Job &job) = 0;

    /* Spread (optional: the defaults make no upgrade's cost known and begin no network) */
    /* A filter's learnt GPU time a level-0 output texel, ns; < 0 not known */
    virtual double nsPerPx(Algo) { return -1.0; }
    /* An Esr layer's learnt GPU time a source texel, ns; < 0 not known */
    virtual double nsPerNetUnit() { return -1.0; }
    /* Record an Esr network's first layer from job.id's texture (job.wrap): its handle, 0 none */
    virtual std::uint32_t netBegin(const Job &) { return 0; }
    /* Record up to layers more of its body: the layers left (0: ready for make with job.net) */
    virtual std::uint32_t netStep(std::uint32_t, std::uint32_t) { return 0; }
    /* Record about texels more layer texels of job.net (or `layers` whole layers): the layers left.
     * job.id: an object of its texels (kNoObject: none live now; the last layer, which reads the
     * texture, waits for one). The default: netStep's whole layers */
    virtual std::uint32_t netWork(const Job &job, std::uint32_t layers, std::uint64_t)
    {
        return netStep(job.net, layers ? layers : 1);
    }
    /* Whether netWork records part of a layer (at least one band, any budget) */
    virtual bool netBands() { return false; }
    virtual void netCancel(std::uint32_t) {}
    /* Spread: a first image over the frame's budget made in bands (the default: whole). partOpen:
     * its image for job (job.id's texture), nothing recorded; its handle, 0 none (then whole).
     * partWork: about texels more of level 0 from job.id's texture (job.part): the rows left (0:
     * ready for make with job.part), kPartFailed it cannot be. partCancel lets it go */
    virtual bool partBands() { return false; }
    virtual std::uint32_t partOpen(const Job &) { return 0; }
    virtual std::uint32_t partWork(const Job &, std::uint64_t) { return kPartFailed; }
    virtual void partCancel(std::uint32_t) {}
};

class TextureScheduler {
public:
    TextureScheduler(const Config &c, std::uint32_t objects);

    const Config &config() const { return cfg_; }
    std::uint64_t frame() const { return frame_; }

    void defined(std::uint32_t id, Key key, const TextureDesc &d);
    /* The object's description changed without new texels (OGBox: its sign or replacement state) */
    void describe(std::uint32_t id, const TextureDesc &d);
    void released(std::uint32_t id);
    int touched(std::uint32_t id, std::uint8_t clamp);

    /* The frame's end: true when an image was attempted (the adapter's recorded state, e.g. the
     * bound pipeline, is then lost) */
    bool frameEnd(Executor &x);

    const TextureState &state(std::uint32_t id) const { return reg_.at(id); }
    const TextureCache &cache() const { return cache_; }
    const Stats &stats() const { return st_; }
    void resetStats() { st_ = Stats{}; }

private:
    void link(TextureState &t, std::uint32_t e);
    bool spread() const;
    /* An upgrade's image for object id (linked to entry old) made in a new entry: 1 made, 0 not (the
     * old image stays), -1 no room or slot this frame */
    int replace(Executor &x, std::uint32_t id, std::uint32_t old, Job &job);
    void evicted(Executor &x, std::uint32_t e);
    bool upgrades(Executor &x);
    bool esrStep(Executor &x);
    int netOwner() const;               /* a live object of the network's texels and size, -1 none */
    int owner(Key key, std::uint32_t w, std::uint32_t h) const;
    void netCancel(Executor &x);
    bool partStep(Executor &x);         /* the image in bands: a band, or the image once done */
    void partCancel(Executor &x);

    Config cfg_;
    TextureRegistry reg_;
    TextureCache cache_;
    std::uint64_t frame_ = 0;
    Stats st_;
    std::vector<std::uint32_t> ev_;
    std::vector<std::uint8_t> fast_;    /* by entry: the image is the edge filter's, to be upgraded */
    std::uint64_t bigAt_ = 0;           /* the frame of the last job over the spread budget */
    struct Net {
        std::uint32_t handle = 0;       /* the executor's network (0: none in flight) */
        std::uint32_t id = 0, entry = 0, gen = 0, w = 0, h = 0, left = 0, wrap = 0;
        std::uint64_t seen = 0;         /* the last frame an object of its texels was live */
        Key key = 0;
    } net_;
    struct Part {
        std::uint32_t handle = 0;       /* the executor's image in bands (0: none) */
        std::uint32_t w = 0, h = 0, wrap = 0;
        std::uint64_t seen = 0;
        Key key = 0;
        Plan plan;
    } part_;
};

} // namespace rte

#endif
