/*
 * RTE - Runtime Texture Enhancement
 * Copyright (C) 2026 Press5elect
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Additional terms (GPL-3.0 section 7(b)): keep the attribution "RTE by Press5elect"; see NOTICE.
 * Additional terms (GPL-3.0 section 7(b)): keep the attribution "OGBox by Press5elect" for the
 * cache taken from OGBox's tex/texup.h; see NOTICE.
 *
 * TextureCache: the enhanced images by content key, within a byte budget, the least recently
 * sampled out first. It is OGBox's image cache (tex/texup.h HleTexupCache: hle_texup_find, _drop,
 * _room, _put) with the same choices in the same order (the evicted entry is the one with the
 * oldest last use, the lowest index among equals; a new entry takes the lowest free index), so an
 * adapter keeping its GPU images in an array beside it (OGBox's g_up.img) indexes both alike. The
 * lookup by key is a hash map instead of a scan.
 *
 * Each entry has a generation that changes when the entry goes: a texture's link to an image
 * (entry, generation) fails safely once the image is evicted, and a job recorded against an entry
 * that has since gone is known stale.
 *
 * Not thread-safe: one thread (the emulator's render thread) owns it.
 */
#ifndef RTE_CACHE_H
#define RTE_CACHE_H

#include "rte/types.h"

#include <cstdint>
#include <unordered_map>
#include <vector>

namespace rte {

struct CacheEntry {
    Key key = 0;                /* 0: free */
    std::uint64_t bytes = 0;
    std::uint64_t last = 0;     /* the frame it was last sampled in */
    std::uint32_t gen = 0;      /* changes when the entry goes */
};

class TextureCache {
public:
    TextureCache(std::uint32_t entries, std::uint64_t budget);

    /* The entry holding key, or -1 */
    int find(Key key) const;

    /* Entry i goes (its generation changes) */
    void drop(std::uint32_t i);

    /* Room for bytes more at frame now: the least recently sampled entries not sampled this frame
     * (last < now) go, their indices appended to evicted (at most max of them; reaching max ends
     * the evicting). Returns the free entry's index, or -1 when there is no room (the budget held
     * by entries sampled this frame, or bytes over the whole budget). As hle_texup_room, entries
     * evicted before a -1 stay evicted. */
    int room(std::uint64_t bytes, std::uint64_t now, std::vector<std::uint32_t> &evicted, unsigned max);

    /* Entry i (from room) holds key now */
    void put(std::uint32_t i, Key key, std::uint64_t bytes, std::uint64_t now);

    /* Entry i sampled at frame now */
    void touch(std::uint32_t i, std::uint64_t now) { e_[i].last = now; }

    const CacheEntry &entry(std::uint32_t i) const { return e_[i]; }
    std::uint32_t size() const { return static_cast<std::uint32_t>(e_.size()); }
    std::uint32_t count() const { return static_cast<std::uint32_t>(map_.size()); }
    std::uint64_t bytes() const { return bytes_; }
    std::uint64_t budget() const { return budget_; }
    void setBudget(std::uint64_t b) { budget_ = b; }

private:
    std::vector<CacheEntry> e_;
    std::unordered_map<Key, std::uint32_t> map_;
    std::uint64_t bytes_ = 0, budget_ = 0;
};

} // namespace rte

#endif
