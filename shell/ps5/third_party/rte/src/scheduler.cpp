/*
 * RTE - Runtime Texture Enhancement
 * Copyright (C) 2026 Press5elect
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Additional terms (GPL-3.0 section 7(b)): keep the attribution "RTE by Press5elect"; see NOTICE.
 * Additional terms (GPL-3.0 section 7(b)): keep the attribution "OGBox by Press5elect" for the
 * schedule taken from OGBox's vk/draw.c (up_defined, up_stage_slot, hle_draw_texup_frame,
 * up_make); see NOTICE.
 */
#include "rte/scheduler.h"

namespace rte {

namespace {

constexpr unsigned kEvictMax = 16;  /* entries one image may evict (up_make's ev[16]) */

} // namespace

TextureScheduler::TextureScheduler(const Config &c, std::uint32_t objects)
    : cfg_(c), reg_(objects), cache_(c.entries, c.budget), fast_(c.entries, 0)
{
    ev_.reserve(kEvictMax);
}

void TextureScheduler::link(TextureState &t, std::uint32_t e)
{
    t.link = e + 1;
    t.linkGen = cache_.entry(e).gen;
    cache_.touch(e, frame_);
}

bool TextureScheduler::spread() const
{
    return cfg_.spread && (cfg_.algo == Algo::Fsrcnn || cfg_.algo == Algo::Esr);
}

void TextureScheduler::evicted(Executor &x, std::uint32_t e)
{
    fast_[e] = 0;
    x.evicted(e);
}

void TextureScheduler::defined(std::uint32_t id, Key key, const TextureDesc &d)
{
    if (!reg_.valid(id)) {
        return;
    }
    TextureState &t = reg_.at(id);
    t.live = true;
    t.desc = d;
    if (key == t.key && key) {
        return;                         /* the same texels again: the image stays */
    }
    st_.reverted += t.link != 0;
    t.key = key;
    t.defined = frame_;
    t.link = 0;
    t.failed = false;
    t.clamp = 0;
    const int e = key ? cache_.find(key) : -1;
    if (e >= 0) {
        link(t, static_cast<std::uint32_t>(e));
        st_.reused++;
    }
}

void TextureScheduler::describe(std::uint32_t id, const TextureDesc &d)
{
    if (reg_.valid(id) && reg_.at(id).live) {
        reg_.at(id).desc = d;
    }
}

void TextureScheduler::released(std::uint32_t id)
{
    if (reg_.valid(id)) {
        reg_.release(id);
    }
}

int TextureScheduler::touched(std::uint32_t id, std::uint8_t clamp)
{
    if (!reg_.valid(id)) {
        return -1;
    }
    TextureState &t = reg_.at(id);
    if (!t.live || !t.key) {
        return -1;
    }
    t.used = frame_;
    t.clamp |= clamp & 3u;
    if (!t.link) {
        return -1;
    }
    const std::uint32_t e = t.link - 1;
    const CacheEntry &c = cache_.entry(e);
    if (c.gen != t.linkGen || !c.key) {
        t.link = 0;                     /* its image went (the budget) */
        return -1;
    }
    cache_.touch(e, frame_);
    return static_cast<int>(e);
}

bool TextureScheduler::frameEnd(Executor &x)
{
    frame_++;
    if (cfg_.factor < 2) {
        return false;
    }
    const bool spreading = spread();
    unsigned made = 0;
    std::uint64_t px = 0;
    bool any = false;
    if (part_.handle) {                 /* a large image in bands: its frame's share first */
        any = partStep(x);
        made += any;
    }
    for (std::uint32_t id = 0; id < reg_.capacity() && made < cfg_.frameJobs && px < cfg_.framePx; id++) {
        TextureState &t = reg_.at(id);
        if (part_.handle && t.key == part_.key) {
            continue;                   /* (being made in bands) */
        }
        if (!t.live || !t.key || t.failed || t.used + cfg_.recentFrames < frame_ ||
            frame_ - t.defined < cfg_.stableFrames ||
            (t.link && cache_.entry(t.link - 1).gen == t.linkGen)) {
            continue;
        }
        t.link = 0;
        const int found = cache_.find(t.key);
        if (found >= 0) {
            link(t, static_cast<std::uint32_t>(found));
            st_.reused++;
            continue;
        }
        Job job;
        const Pressure pr{ cache_.budget(), cache_.bytes() };
        if (!choose(t.desc, cfg_, pr, &job.plan)) {
            t.failed = true;
            st_.failed++;
            continue;
        }
        if (spreading) {
            job.plan.algo = Algo::EdgeLanczos2;     /* (the configured filter's later, in its place) */
        }
        any = true;
        if (!x.canMake()) {
            st_.deferred++;
            break;                      /* no slot this frame */
        }
        if (spreading && job.plan.fmt == Format::RGBA8 && x.partBands()) {
            /* over the frame's budget: level 0 in bands over frames, the game's texture shown till then */
            const double known = x.nsPerPx(job.plan.algo), ns = known > 0.0 ? known : 4.0;
            if (static_cast<double>(job.plan.w) * job.plan.h * ns > static_cast<double>(cfg_.spreadMs) * 1.0e6) {
                if (part_.handle) {
                    continue;           /* one at a time: this one later */
                }
                job.id = id;
                job.key = t.key;
                job.wrap = ~static_cast<std::uint32_t>(t.clamp) & 3u;
                const std::uint32_t h = x.partOpen(job);
                if (h) {
                    part_.handle = h;
                    part_.key = t.key;
                    part_.w = t.desc.w;
                    part_.h = t.desc.h;
                    part_.wrap = job.wrap;
                    part_.plan = job.plan;
                    part_.seen = frame_;
                    st_.partBegun++;
                    made++;
                    px += static_cast<std::uint64_t>(job.plan.w) * job.plan.h;
                    continue;
                }
            }
        }
        ev_.clear();
        const int e = cache_.room(job.plan.bytes, frame_ - 1, ev_, kEvictMax);
        for (std::uint32_t i : ev_) {
            evicted(x, i);
        }
        st_.evicted += static_cast<std::uint32_t>(ev_.size());
        if (e < 0) {
            st_.deferred++;
            break;                      /* no room this frame */
        }
        job.id = id;
        job.key = t.key;
        job.entry = static_cast<std::uint32_t>(e);
        job.wrap = ~static_cast<std::uint32_t>(t.clamp) & 3u;
        if (!x.make(job)) {
            t.failed = true;
            st_.failed++;
            continue;
        }
        cache_.put(job.entry, t.key, job.plan.bytes, frame_);
        fast_[job.entry] = spreading;
        link(t, job.entry);
        made++;
        px += static_cast<std::uint64_t>(job.plan.w) * job.plan.h;
        st_.made++;
        st_.madeBlock += job.plan.fmt != Format::RGBA8;
        st_.madePx += static_cast<std::uint64_t>(job.plan.w) * job.plan.h;
    }
    if (spreading && !made) {
        any |= cfg_.algo == Algo::Esr ? esrStep(x) : upgrades(x);
    }
    return any;
}

int TextureScheduler::replace(Executor &x, std::uint32_t id, std::uint32_t old, Job &job)
{
    TextureState &t = reg_.at(id);
    const std::uint32_t oldGen = cache_.entry(old).gen;
    if (!x.canMake()) {
        return -1;
    }
    ev_.clear();
    const int e = cache_.room(job.plan.bytes, frame_ - 1, ev_, kEvictMax);
    for (std::uint32_t i : ev_) {
        evicted(x, i);
    }
    st_.evicted += static_cast<std::uint32_t>(ev_.size());
    if (e < 0) {
        return -1;
    }
    job.id = id;
    job.key = t.key;
    job.entry = static_cast<std::uint32_t>(e);
    if (!job.net) {                     /* (a network keeps the wrap it was begun with) */
        job.wrap = ~static_cast<std::uint32_t>(t.clamp) & 3u;
    }
    if (!x.make(job)) {
        return 0;
    }
    /* the old image goes (unless the room taken evicted it), its objects take this one */
    if (static_cast<std::uint32_t>(e) != old && cache_.entry(old).key == t.key && cache_.entry(old).gen == oldGen) {
        cache_.drop(old);
        evicted(x, old);
    }
    cache_.put(job.entry, t.key, job.plan.bytes, frame_);
    fast_[job.entry] = 0;
    for (std::uint32_t o = 0; o < reg_.capacity(); o++) {
        TextureState &u = reg_.at(o);
        if (u.live && u.key == t.key) {
            link(u, job.entry);
        }
    }
    st_.upgraded++;
    return 1;
}

bool TextureScheduler::upgrades(Executor &x)
{
    const double known = x.nsPerPx(cfg_.algo), ns = known > 0.0 ? known : 4.0;
    double left = static_cast<double>(cfg_.spreadMs) * 1.0e6;
    unsigned done = 0;
    for (std::uint32_t id = 0; id < reg_.capacity() && done < cfg_.frameJobs; id++) {
        TextureState &t = reg_.at(id);
        if (!t.live || !t.key || !t.link || t.used + cfg_.recentFrames < frame_) {
            continue;
        }
        const std::uint32_t e = t.link - 1;
        const CacheEntry &c = cache_.entry(e);
        if (!fast_[e] || c.gen != t.linkGen || c.key != t.key) {
            continue;
        }
        Job job;
        const Pressure pr{ cache_.budget(), cache_.bytes() };
        if (!choose(t.desc, cfg_, pr, &job.plan)) {
            fast_[e] = 0;
            continue;
        }
        const double cost = static_cast<double>(job.plan.w) * job.plan.h * ns;
        const bool big = cost > left;
        if (big && (done || frame_ - bigAt_ < 4)) {
            continue;                   /* (a smaller one may fit) */
        }
        const int r = replace(x, id, e, job);
        if (r < 0) {
            break;                      /* no room this frame */
        }
        if (r == 0) {
            fast_[e] = 0;               /* kept as it is */
            st_.upFailed++;
            continue;
        }
        done++;
        left -= cost;
        if (big) {
            bigAt_ = frame_;
            break;
        }
    }
    return done != 0;
}

void TextureScheduler::netCancel(Executor &x)
{
    x.netCancel(net_.handle);
    net_.handle = 0;
    st_.netCancelled++;
}

int TextureScheduler::owner(Key key, std::uint32_t w, std::uint32_t h) const
{
    for (std::uint32_t id = 0; id < reg_.capacity(); id++) {
        const TextureState &t = reg_.at(id);
        if (t.live && t.key == key && t.desc.w == w && t.desc.h == h) {
            return static_cast<int>(id);
        }
    }
    return -1;
}

int TextureScheduler::netOwner() const
{
    return owner(net_.key, net_.w, net_.h);
}

void TextureScheduler::partCancel(Executor &x)
{
    x.partCancel(part_.handle);
    part_.handle = 0;
    st_.partCancelled++;
}

bool TextureScheduler::partStep(Executor &x)
{
    if (cache_.find(part_.key) >= 0) {
        partCancel(x);                  /* its texels have an image already */
        return false;
    }
    const int o = owner(part_.key, part_.w, part_.h);
    if (o < 0) {
        if (frame_ - part_.seen > kNetWaitFrames) {
            partCancel(x);              /* its texels are not drawn any more */
        }
        return false;                   /* (each band reads the texture: it waits for one) */
    }
    part_.seen = frame_;
    if (!x.canMake()) {
        return false;
    }
    Job job;
    job.id = static_cast<std::uint32_t>(o);
    job.key = part_.key;
    job.plan = part_.plan;
    job.wrap = part_.wrap;
    job.part = part_.handle;
    const double known = x.nsPerPx(part_.plan.algo), ns = known > 0.0 ? known : 4.0;
    const std::uint32_t left = x.partWork(job, static_cast<std::uint64_t>(static_cast<double>(cfg_.spreadMs) * 1.0e6 / ns));
    if (left == kPartFailed) {
        partCancel(x);
        return true;
    }
    if (left) {
        return true;
    }
    ev_.clear();
    const int e = cache_.room(job.plan.bytes, frame_ - 1, ev_, kEvictMax);
    for (std::uint32_t i : ev_) {
        evicted(x, i);
    }
    st_.evicted += static_cast<std::uint32_t>(ev_.size());
    if (e < 0) {
        st_.deferred++;
        return true;                    /* no room this frame: done, it waits */
    }
    job.entry = static_cast<std::uint32_t>(e);
    if (!x.make(job)) {
        partCancel(x);
        st_.partCancelled--;
        st_.failed++;
        reg_.at(job.id).failed = true;
        return true;
    }
    part_.handle = 0;                   /* (used up by make) */
    cache_.put(job.entry, job.key, job.plan.bytes, frame_);
    fast_[job.entry] = spread();
    for (std::uint32_t id = 0; id < reg_.capacity(); id++) {
        TextureState &u = reg_.at(id);
        if (u.live && u.key == job.key) {
            link(u, job.entry);
        }
    }
    st_.made++;
    st_.madePx += static_cast<std::uint64_t>(job.plan.w) * job.plan.h;
    return true;
}

bool TextureScheduler::esrStep(Executor &x)
{
    const double known = x.nsPerNetUnit(), ns = known > 0.0 ? known : 25.0;
    const double left = static_cast<double>(cfg_.spreadMs) * 1.0e6;
    if (net_.handle) {
        /* the network goes on while its edge-filter image does (whatever became of its object) */
        const CacheEntry &c = cache_.entry(net_.entry);
        if (!fast_[net_.entry] || c.key != net_.key || c.gen != net_.gen) {
            netCancel(x);
            return false;
        }
        const int owner = netOwner();
        if (owner >= 0) {
            net_.id = static_cast<std::uint32_t>(owner);
            net_.seen = frame_;
        } else if (frame_ - net_.seen > kNetWaitFrames) {
            netCancel(x);               /* its texels are not drawn any more */
            return false;
        }
        if (net_.left) {
            const double layer = static_cast<double>(net_.w) * net_.h * ns;
            std::uint32_t n = static_cast<std::uint32_t>(left / layer);
            const bool bands = x.netBands();
            if (!n && !bands) {         /* one layer over the budget: alone, at most every 4 frames */
                if (frame_ - bigAt_ < 4) {
                    return false;
                }
                bigAt_ = frame_;
                n = 1;
            }
            if (!x.canMake()) {
                return false;           /* (the adapter's moment to record: not now) */
            }
            Job job;
            job.id = owner >= 0 ? static_cast<std::uint32_t>(owner) : kNoObject;
            job.key = net_.key;
            job.entry = net_.entry;
            job.wrap = net_.wrap;
            job.net = net_.handle;
            const std::uint32_t before = net_.left;
            net_.left = x.netWork(job, n, static_cast<std::uint64_t>(left / ns));
            st_.netTexels += static_cast<std::uint64_t>(before > net_.left ? before - net_.left : 0) * net_.w * net_.h;
            return net_.left != before || bands;
        }
        if (owner < 0) {
            return false;               /* the image waits for an object of its texels */
        }
        TextureState *t = &reg_.at(net_.id);
        Job job;                        /* the image (and the last layer, if the executor left it) */
        const Pressure pr{ cache_.budget(), cache_.bytes() };
        if (!choose(t->desc, cfg_, pr, &job.plan)) {
            fast_[net_.entry] = 0;
            netCancel(x);
            return false;
        }
        job.net = net_.handle;
        job.wrap = net_.wrap;
        const int r = replace(x, net_.id, net_.entry, job);
        if (r < 0) {
            return false;               /* no room this frame: the network waits */
        }
        if (r == 0) {
            fast_[net_.entry] = 0;      /* kept as it is */
            st_.upFailed++;
            netCancel(x);
            st_.netCancelled--;         /* (counted as could not be) */
            return false;
        }
        net_.handle = 0;                /* (used up by make) */
        st_.netTexels += static_cast<std::uint64_t>(net_.w) * net_.h;
        return true;
    }
    for (std::uint32_t id = 0; id < reg_.capacity(); id++) {
        TextureState &t = reg_.at(id);
        if (!t.live || !t.key || !t.link || t.used + cfg_.recentFrames < frame_) {
            continue;
        }
        const std::uint32_t e = t.link - 1;
        const CacheEntry &c = cache_.entry(e);
        if (!fast_[e] || c.gen != t.linkGen || c.key != t.key) {
            continue;
        }
        if (static_cast<std::uint64_t>(t.desc.w) * t.desc.h > kNetMaxTexels) {
            fast_[e] = 0;               /* the edge filter's image stays */
            continue;
        }
        if (!x.canMake()) {
            return false;
        }
        Job job;
        job.id = id;
        job.key = t.key;
        job.entry = e;
        job.wrap = ~static_cast<std::uint32_t>(t.clamp) & 3u;
        const std::uint32_t h = x.netBegin(job);
        if (!h) {
            fast_[e] = 0;
            st_.upFailed++;
            continue;
        }
        net_.handle = h;
        net_.id = id;
        net_.entry = e;
        net_.gen = c.gen;
        net_.key = t.key;
        net_.w = t.desc.w;
        net_.h = t.desc.h;
        net_.left = kNetBodyLayers + (x.netBands() ? 2u : 0u);   /* (in bands: the first and last layers too) */
        net_.wrap = job.wrap;
        net_.seen = frame_;
        st_.netBegun++;
        st_.netTexels += static_cast<std::uint64_t>(t.desc.w) * t.desc.h;
        return true;
    }
    return false;
}

} // namespace rte
