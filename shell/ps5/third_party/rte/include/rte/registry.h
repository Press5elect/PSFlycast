/*
 * RTE - Runtime Texture Enhancement
 * Copyright (C) 2026 Press5elect
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Additional terms (GPL-3.0 section 7(b)): keep the attribution "RTE by Press5elect"; see NOTICE.
 * Additional terms (GPL-3.0 section 7(b)): keep the attribution "OGBox by Press5elect" for the
 * per-texture state taken from OGBox's vk/draw.c (HleVkTex's ukey, udef, uused, up, ugen, ufail,
 * uclamp); see NOTICE.
 *
 * TextureRegistry: what RTE knows of each of the emulator's texture objects, by the adapter's own
 * index for it (OGBox: the texture's place in its table, g_dr.tex), so the frame's scan visits
 * the objects in the emulator's order.
 */
#ifndef RTE_REGISTRY_H
#define RTE_REGISTRY_H

#include "rte/types.h"

#include <cstdint>
#include <vector>

namespace rte {

struct TextureState {
    bool live = false;
    Key key = 0;                    /* its texels' key; 0: never enhanced */
    TextureDesc desc;
    std::uint64_t defined = 0;      /* the frame its texels were (re)defined in */
    std::uint64_t used = 0;         /* the frame an eligible sampler last read it */
    bool failed = false;            /* not enhanced (plan or image failed) until redefined */
    std::uint32_t link = 0;         /* the cache entry + 1 of its image, while linkGen is its gen */
    std::uint32_t linkGen = 0;
    std::uint8_t clamp = 0;         /* bits 0, 1: some sampler read it not wrapping on x, y */
};

class TextureRegistry {
public:
    explicit TextureRegistry(std::uint32_t capacity) : t_(capacity) {}

    std::uint32_t capacity() const { return static_cast<std::uint32_t>(t_.size()); }
    bool valid(std::uint32_t id) const { return id < t_.size(); }
    TextureState &at(std::uint32_t id) { return t_[id]; }
    const TextureState &at(std::uint32_t id) const { return t_[id]; }

    /* The object's state forgotten (the emulator freed or remade it) */
    void release(std::uint32_t id) { t_[id] = TextureState{}; }

private:
    std::vector<TextureState> t_;
};

} // namespace rte

#endif
