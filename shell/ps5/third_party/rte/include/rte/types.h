/*
 * RTE - Runtime Texture Enhancement
 * Copyright (C) 2026 Press5elect
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Additional terms (GPL-3.0 section 7(b)): keep the attribution "RTE by Press5elect"; see NOTICE.
 *
 * The types every part of RTE shares. Nothing here knows an emulator: the adapters translate
 * their own texture objects into a TextureDesc and a content Key.
 */
#ifndef RTE_TYPES_H
#define RTE_TYPES_H

#include <cstdint>

namespace rte {

/* A texture's content key: the adapter's hash of its texels (and palette, format, size), never 0.
 * Two objects with the same key share one enhanced image. */
using Key = std::uint64_t;

/* An image's storage. The BC values are OGBox's tex/texbc.h kinds (HLE_TEXBC_BC1..3). */
enum class Format : std::uint8_t {
    RGBA8 = 0,
    BC1 = 1,
    BC2 = 2,
    BC3 = 3,
};

/* What a texture holds, as far as the adapter knows it. Only Colour and Unknown are enhanced:
 * Data (normal maps, lookups, masks), Text and PixelArt keep their own texels. */
enum class TexClass : std::uint8_t {
    Unknown = 0,
    Colour,
    Data,
    Text,
    PixelArt,
};

/* The upscaling filters that exist (each has a CPU reference in rte/reference.h; xBRZ's is xBRZ
 * itself, in the GPU tests). */
enum class Algo : std::uint8_t {
    EdgeLanczos2 = 0, /* OGBox's edge-directed Lanczos-2 (tex/texup.h), the default */
    Lanczos3 = 1,     /* plain separable Lanczos-3, premultiplied alpha */
    Easu = 2,         /* AMD FSR1 EASU for textures (alpha-aware) */
    EasuRcas = 3,     /* EASU, then AMD FSR1 RCAS on premultiplied RGBA (Config::sharpnessStops) */
    Fsrcnn = 4,       /* FSRCNN on the luma, EdgeLanczos2 for colour and alpha (rte/reference.h fsrcnn) */
    Esr = 5,          /* Real-ESRGAN's compact network for colour, EdgeLanczos2's alpha (rte/reference.h esr) */
    Xbrz = 6,         /* Zenju's xBRZ 1.8 with alpha, 2x to 6x: pixel art, fonts, menus (shaders/xbrz.comp) */
};

/* A texture as the adapter describes it */
struct TextureDesc {
    std::uint32_t w = 0, h = 0;      /* level 0's size in texels */
    std::uint32_t depth = 1;         /* > 1: a volume (not enhanced) */
    std::uint32_t levels = 1;        /* its mip levels */
    std::uint32_t faces = 1;         /* 6: a cube (not enhanced) */
    Format fmt = Format::RGBA8;      /* how the emulator stores it on the GPU */
    TexClass cls = TexClass::Unknown;
    bool replacement = false;        /* a texture pack's file: never enhanced again */
    bool nonColour = false;          /* signed or linear-addressed texels, or another non-colour
                                        reading the adapter knows of */
    bool ready = true;               /* false: it has no GPU image (yet) */
};

} // namespace rte

#endif
