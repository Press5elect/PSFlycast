/*
 * RTE - Runtime Texture Enhancement
 * Copyright (C) 2026 Press5elect
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Additional terms (GPL-3.0 section 7(b)): keep the attribution "RTE by Press5elect"; see NOTICE.
 * Additional terms (GPL-3.0 section 7(b)): keep the attribution "OGBox by Press5elect" for the
 * edge-directed filter taken from OGBox's tex/texup.h; see NOTICE.
 *
 * The references' shared pieces (not part of the library's interface).
 */
#ifndef RTE_REFERENCE_INTERNAL_H
#define RTE_REFERENCE_INTERNAL_H

#include <cstdint>

namespace rte {

/* edge_lanczos2's arithmetic for one output texel: r, its premultiplied result (de-ringed to the
 * middle four texels' range), and cn, the nearest source texel's colour */
void edge_lanczos2_texel(const std::uint8_t *src, std::uint32_t w, std::uint32_t h, unsigned f, unsigned wrap,
                         std::uint32_t ox, std::uint32_t oy, float r[4], float cn[4]);

/* the texel's bytes from r and cn, as edge_lanczos2 writes them */
void edge_lanczos2_store(const float r[4], const float cn[4], std::uint8_t *q);

} // namespace rte

#endif
