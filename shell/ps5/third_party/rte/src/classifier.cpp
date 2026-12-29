/*
 * RTE - Runtime Texture Enhancement
 * Copyright (C) 2026 Press5elect
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Additional terms (GPL-3.0 section 7(b)): keep the attribution "RTE by Press5elect"; see NOTICE.
 * Additional terms (GPL-3.0 section 7(b)): keep the attribution "OGBox by Press5elect" for the
 * rules taken from OGBox's tex/texup.h and vk/draw.c; see NOTICE.
 */
#include "rte/classifier.h"

namespace rte {

bool size_ok(std::uint32_t w, std::uint32_t h, const Config &c)
{
    return w >= c.minSide && h >= c.minSide && w <= c.maxSide / 2 && h <= c.maxSide / 2;
}

Verdict classify(const TextureDesc &d, const Config &c)
{
    if (c.factor < 2) {
        return Verdict::Off;
    }
    if (!d.ready) {
        return Verdict::NotReady;
    }
    if (d.replacement) {
        return Verdict::Replacement;
    }
    if (d.depth > 1 || d.faces != 1) {
        return Verdict::Shape;
    }
    if (d.nonColour) {
        return Verdict::NonColour;
    }
    if (d.cls != TexClass::Unknown && d.cls != TexClass::Colour) {
        return Verdict::Class;
    }
    if (!size_ok(d.w, d.h, c) || d.levels == 0) {
        return Verdict::Size;
    }
    return Verdict::Eligible;
}

const char *verdict_name(Verdict v)
{
    switch (v) {
    case Verdict::Eligible: return "eligible";
    case Verdict::Off: return "off";
    case Verdict::NotReady: return "no image";
    case Verdict::Replacement: return "texture pack's";
    case Verdict::Shape: return "volume or cube";
    case Verdict::NonColour: return "not colour";
    case Verdict::Class: return "data, text or pixel art";
    case Verdict::Size: return "size";
    }
    return "?";
}

} // namespace rte
