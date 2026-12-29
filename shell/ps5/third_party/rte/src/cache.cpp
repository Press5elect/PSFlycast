/*
 * RTE - Runtime Texture Enhancement
 * Copyright (C) 2026 Press5elect
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Additional terms (GPL-3.0 section 7(b)): keep the attribution "RTE by Press5elect"; see NOTICE.
 * Additional terms (GPL-3.0 section 7(b)): keep the attribution "OGBox by Press5elect" for the
 * cache taken from OGBox's tex/texup.h; see NOTICE.
 */
#include "rte/cache.h"

namespace rte {

TextureCache::TextureCache(std::uint32_t entries, std::uint64_t budget) : e_(entries), budget_(budget)
{
    map_.reserve(entries);
}

int TextureCache::find(Key key) const
{
    if (!key) {
        return -1;
    }
    const auto it = map_.find(key);
    return it == map_.end() ? -1 : static_cast<int>(it->second);
}

void TextureCache::drop(std::uint32_t i)
{
    CacheEntry &x = e_[i];
    if (x.key) {
        map_.erase(x.key);
    }
    bytes_ -= x.bytes;
    x.key = 0;
    x.bytes = 0;
    x.gen++;
}

int TextureCache::room(std::uint64_t bytes, std::uint64_t now, std::vector<std::uint32_t> &evicted, unsigned max)
{
    if (bytes > budget_) {
        return -1;
    }
    unsigned n = 0;
    while (bytes_ + bytes > budget_ && n < max) {
        int lru = -1;
        for (std::uint32_t i = 0; i < e_.size(); i++) {
            if (e_[i].key && e_[i].last < now && (lru < 0 || e_[i].last < e_[static_cast<std::uint32_t>(lru)].last)) {
                lru = static_cast<int>(i);
            }
        }
        if (lru < 0) {
            return -1;
        }
        evicted.push_back(static_cast<std::uint32_t>(lru));
        n++;
        drop(static_cast<std::uint32_t>(lru));
    }
    if (bytes_ + bytes > budget_) {
        return -1;
    }
    for (std::uint32_t i = 0; i < e_.size(); i++) {
        if (!e_[i].key) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

void TextureCache::put(std::uint32_t i, Key key, std::uint64_t bytes, std::uint64_t now)
{
    CacheEntry &x = e_[i];
    x.key = key;
    x.bytes = bytes;
    x.last = now;
    bytes_ += bytes;
    map_[key] = i;
}

} // namespace rte
