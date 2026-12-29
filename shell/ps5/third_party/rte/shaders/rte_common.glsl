/*
 * RTE - Runtime Texture Enhancement
 * Copyright (C) 2026 Press5elect
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Additional terms (GPL-3.0 section 7(b)): keep the attribution "RTE by Press5elect"; see NOTICE.
 *
 * What every RTE compute shader shares: the push constants (rte/shaders.h RtePush, 32 bytes) and
 * the source's addressing. One invocation per output texel (8 x 8 a workgroup), or per 4 x 4 block
 * for the block encoder.
 *
 * Bindings, set 0:
 *   0  sampler2D  the source (texelFetch only: the sampler's filter is never used)
 *   1  image2D    the output (rgba8, or rgba16f for EASU's premultiplied result)
 *   2  sampler2D  a second input (RCAS: EASU's premultiplied result)
 *   3  buffer     the block encoder's output words
 */
layout(push_constant) uniform RtePush {
    uint srcW, srcH;    /* the source's level 0 */
    uint f;             /* this pass's factor: the output is f times the source */
    uint wrap;          /* bit 0: wrap on x, bit 1: on y (else the edge texel repeats) */
    uint dstW, dstH;    /* the output's size */
    uint mode;          /* the block encoder: its kind (1..3: BC1..BC3) */
    float con;          /* RCAS: exp2(-stops) */
} p;

/* A source texel's address: wrapped or clamped as p.wrap says. The taps reach at most 2 texels
 * past an edge, so q + 4 sz is never negative (GLSL's % is undefined for negative operands). */
ivec2 rte_addr(ivec2 q)
{
    ivec2 sz = ivec2(int(p.srcW), int(p.srcH));
    q.x = (p.wrap & 1u) != 0u ? (q.x + 4 * sz.x) % sz.x : clamp(q.x, 0, sz.x - 1);
    q.y = (p.wrap & 2u) != 0u ? (q.y + 4 * sz.y) % sz.y : clamp(q.y, 0, sz.y - 1);
    return q;
}
