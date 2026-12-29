/*
 * RTE - Runtime Texture Enhancement
 * Copyright (C) 2026 Press5elect
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Additional terms (GPL-3.0 section 7(b)): keep the attribution "RTE by Press5elect"; see NOTICE.
 * Additional terms (GPL-3.0 section 7(b)): keep the attribution "OGBox by Press5elect" for the
 * rules taken from OGBox's tex/texup.h and vk/draw.c; see NOTICE.
 *
 * TextureClassifier: whether a texture, as its adapter describes it, may be enhanced at all.
 * These are the texture-level rules OGBox's upscaling applies (tex/texup.h hle_texup_size_ok,
 * vk/draw.c hle_draw_texup_frame's tests); the draw-level rules (which sampler stage may read the
 * enhanced image: NV2A combiner modes, colour keys, GS region clamps...) stay in each adapter.
 */
#ifndef RTE_CLASSIFIER_H
#define RTE_CLASSIFIER_H

#include "rte/config.h"
#include "rte/types.h"

namespace rte {

enum class Verdict : std::uint8_t {
    Eligible = 0,
    Off,            /* the config's factor is 0 */
    NotReady,       /* no GPU image */
    Replacement,    /* a texture pack's: packs win */
    Shape,          /* a volume or a cube */
    NonColour,      /* signed, linear-addressed or otherwise not colour */
    Class,          /* Data, Text or PixelArt */
    Size,           /* a side under minSide or over maxSide / 2 */
};

/* hle_texup_size_ok: both sides at least minSide and at most maxSide / 2 */
bool size_ok(std::uint32_t w, std::uint32_t h, const Config &c);

Verdict classify(const TextureDesc &d, const Config &c);

const char *verdict_name(Verdict v);

} // namespace rte

#endif
