/*
 * RTE - Runtime Texture Enhancement
 * Copyright (C) 2026 Press5elect
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Additional terms (GPL-3.0 section 7(b)): keep the attribution "RTE by Press5elect"; see NOTICE.
 * Additional terms (GPL-3.0 section 7(b)): keep the attribution "OGBox by Press5elect" for the
 * edge-directed filter taken from OGBox's tex/texup.h and the block encoder from its tex/texbc.h;
 * see NOTICE. EASU and RCAS: AMD's FSR1 (MIT), see licenses/FidelityFX-FSR-LICENSE.txt.
 *
 * The filters' CPU references: what each GPU shader must give (the shaders' host tests compare
 * against these). RGBA8 in and out, bytes R, G, B, A; w x h -> (w f) x (h f); wrap: bit 0 wraps
 * on x, bit 1 on y, else the edge texel repeats. An output texel's source position is
 * (o + 0.5) / f - 0.5, as in OGBox.
 *
 * edge_lanczos2: OGBox's filter (tex/texup.h hle_texup_ref), arithmetic for arithmetic, so it
 * gives the same bytes (the parity test checks this against hakuX's own header). Edge-directed
 * Lanczos-2 on premultiplied colour, de-ringed to the middle four texels' range; a texel that
 * comes out transparent keeps its nearest source texel's colour.
 *
 * lanczos3: separable Lanczos-3 (6 x 6 taps) on premultiplied colour, weights normalised, each
 * component clamped to [0, 1], unpremultiplied the same way. Not de-ringed: it overshoots at
 * hard edges, as Lanczos-3 does; it is the plain filter the adaptive choices are compared with.
 *
 * easu: AMD's FSR1 EASU (FsrEasuF, MIT; licenses/FidelityFX-FSR-LICENSE.txt) as RTE runs it on a
 * texture: the twelve taps premultiplied RGBA, direction and lobes from the premultiplied luma,
 * all four components clamped to the four nearest taps' range, then unpremultiplied as above.
 * easu_rcas: the same EASU kept premultiplied and rounded to half floats (the GPU's rgba16f
 * temporary), then RCAS (FsrRcasF, OGBox's guarded limiters) on premultiplied RGBA, one lobe for
 * all four components (the most limiting of the four; not AMD's alpha pass-through, which darkens
 * a cut-out's edge), sharpness con = exp2(-stops), the resolve an exact division
 * (not AMD's approximate reciprocal, which darkens flat areas by a byte), then unpremultiplied. These two
 * follow the shaders' arithmetic; a GPU's rounding (fused multiply-adds, its sin, its rcp) moves
 * a byte by a little, and the GPU test allows a measured tolerance.
 *
 * bc_encode / bc_decode: OGBox's block encoder and decoder (tex/texbc.h, integer arithmetic, so
 * the GPU's words equal these bit for bit): kind 1..3 (BC1..BC3), w x h RGBA8 -> blocks row by
 * row, 2 words a BC1 block, 4 a BC2 or BC3 block; a block reaching past the image repeats its last
 * row or column. bc_decode gives a w x h image back.
 *
 * fsrcnn: FSRCNN (Dong, Loy and Tang, 2016), the trained models of Saafke/FSRCNN_Tensorflow
 * (Apache-2.0, licenses/FSRCNN_Tensorflow-LICENSE.txt; the sub-pixel variant, 8,272 shared weights
 * and 56 s^2 + 1 for the last layer), on the premultiplied luma Y = 0.299 R a + 0.587 G a +
 * 0.114 B a: 2x, 3x and 4x by their own models, 6x by x2 and then x3 on its result. The network
 * sees the source R = 6 texels past each edge as the source's addressing gives them (wrapped or
 * repeated; the models were trained with zeros there, so texels within 6 of an edge differ from
 * OpenCV's run of them). Then fsrcnn_merge: edge_lanczos2's premultiplied result for colour and
 * alpha, its luma replaced by the network's (the difference added to R, G and B alike, each kept
 * within [0, alpha]), unpremultiplied as edge_lanczos2 does.
 * The level correction (RTE's, not FSRCNN's): these models do not give a flat field back exactly
 * (measured: up to 2.7 levels of 255 off at x3 and 3.3 at x4, darks darker and whites off, and in
 * a premultiplied texel at half alpha twice that). The network's response to a flat level is
 * worked out exactly (every layer of a flat input is flat: fsrcnn_flat), and its error at the
 * input texel's level, for each of the scale^2 sub-texels, is taken off the output. A solid colour
 * then comes out as it went in; elsewhere the same bias is taken off.
 */
#ifndef RTE_REFERENCE_H
#define RTE_REFERENCE_H

#include <cstddef>
#include <cstdint>
#include <vector>

namespace rte {

/* OGBox's Lanczos-2 kernel (hle_texup_lanczos2) */
float lanczos2(float r);

/* Lanczos-3 kernel */
float lanczos3(float x);

void edge_lanczos2(const std::uint8_t *src, std::uint32_t w, std::uint32_t h, unsigned f, unsigned wrap,
                   std::uint8_t *dst);

void lanczos3_scale(const std::uint8_t *src, std::uint32_t w, std::uint32_t h, unsigned f, unsigned wrap,
                    std::uint8_t *dst);

void easu(const std::uint8_t *src, std::uint32_t w, std::uint32_t h, unsigned f, unsigned wrap,
          std::uint8_t *dst);

void easu_rcas(const std::uint8_t *src, std::uint32_t w, std::uint32_t h, unsigned f, unsigned wrap, float con,
               std::uint8_t *dst);

/* IEEE half precision, round to nearest even, and back */
std::uint16_t half_from_float(float v);
float half_to_float(std::uint16_t h);

/* the number of 32-bit words of a w x h image's blocks of kind (1..3) */
std::size_t bc_words(unsigned kind, std::uint32_t w, std::uint32_t h);

void bc_encode(unsigned kind, const std::uint8_t *src, std::uint32_t w, std::uint32_t h, std::uint32_t *words);

void bc_decode(unsigned kind, const std::uint32_t *words, std::uint32_t w, std::uint32_t h, std::uint8_t *dst);

/* FSRCNN's weights: the x2, x3 and x4 models one after another (tools/make-fsrcnn-weights.py) */
constexpr std::size_t kFsrcnnShared = 8272;    /* the weights before the last layer's */
constexpr unsigned kFsrcnnReach = 6;           /* the texels an output looks past its own */
std::size_t fsrcnn_floats(unsigned scale);     /* one model's floats (scale 2, 3 or 4) */
std::size_t fsrcnn_offset(unsigned scale);     /* where its model starts */
const float *fsrcnn_weights(std::size_t *count);

/* the network on a w x h luma image -> (w scale) x (h scale), unclamped; level: RTE's flat-field
 * level correction (above) */
void fsrcnn_luma(const float *y, std::uint32_t w, std::uint32_t h, unsigned scale, unsigned wrap, float *out,
                 bool level);

/* the network's output for a flat input v: its scale^2 sub-texels */
void fsrcnn_flat(unsigned scale, float v, float *out);

/* the level correction's table: at levels k / kFsrcnnLevels (k 0..kFsrcnnLevels), each sub-texel's
 * error fsrcnn_flat - level, sub-texel fastest; and its value at v, linearly between levels */
constexpr unsigned kFsrcnnLevels = 256;
std::vector<float> fsrcnn_level_table(unsigned scale);

/* fsrcnn16.comp's weights: each model's (x2, x3, x4) as 32-bit words of two IEEE halves (round to
 * nearest even), a word an output channel pair (the even channel low): layer 1's weights by pair
 * then tap, its biases and slopes; layer 2's by pair then input; layers 3 to 6 by pair, input,
 * tap, then biases and slopes; layer 7 as layer 2; layer 8's weights by pair then input (an odd
 * last channel paired with 0). Its bias stays in fsrcnn.comp's 32 bits. 4136 + 56 ceil(s^2 / 2)
 * words a model, x2 first (half_from_float). */
std::vector<std::uint32_t> fsrcnn16_pack();
float fsrcnn_level_error(const float *table, unsigned scale, float v, unsigned phase);

/* the premultiplied luma of an RGBA8 image, the network's input */
void fsrcnn_premul_luma(const std::uint8_t *src, std::uint32_t w, std::uint32_t h, float *y);

/* edge_lanczos2 at f with the luma ysr ((w f) x (h f)) in place of its own */
void fsrcnn_merge(const std::uint8_t *src, std::uint32_t w, std::uint32_t h, unsigned f, unsigned wrap,
                  const float *ysr, std::uint8_t *dst);

/* the whole filter, f 2, 3, 4 or 6 */
void fsrcnn(const std::uint8_t *src, std::uint32_t w, std::uint32_t h, unsigned f, unsigned wrap, std::uint8_t *dst);

/* esr: Real-ESRGAN's compact network, realesr-general-x4v3 (xinntao/Real-ESRGAN, BSD-3-Clause,
 * licenses/Real-ESRGAN-LICENSE.txt), on the premultiplied RGB: 3x3 conv 3->64 and PReLU, 32 x
 * (3x3 conv 64->64 and PReLU), 3x3 conv 64->48, pixel shuffle to 4x, plus the input each texel
 * repeated 4 x 4. Each layer is padded as the texture samples: wrapping on an axis that wraps, the
 * edge repeated on one that clamps. The weights are half precision (tools/make-esr-weights.py), the
 * arithmetic 32 bits. Then esr_merge: the network's colour, resampled to the factor (4x as it is,
 * 2x each 2 x 2 averaged, 6x Catmull-Rom at 1.5x), within [0, alpha] of edge_lanczos2's
 * premultiplied result, whose alpha it keeps. tests/esr_vectors.h (numpy) checks esr_net. */
constexpr unsigned kEsrFeat = 64, kEsrBody = 32, kEsrScale = 4;
constexpr std::uint32_t kEsrL0Words = 9 * 3 * 32 + 64;           /* W, B, A pairs */
constexpr std::uint32_t kEsrLayerWords = 9 * 64 * 32 + 64;
constexpr std::uint32_t kEsrLastAt = kEsrL0Words + kEsrBody * kEsrLayerWords;
constexpr std::uint32_t kEsrWords = kEsrLastAt + 9 * 64 * 24 + 24;
/* the embedded words (half pairs, esr_weights.inc decoded once) */
const std::vector<std::uint32_t> &esr_words();
/* premultiplied RGB (w x h x 3) of an RGBA8 image */
void esr_premul_rgb(const std::uint8_t *src, std::uint32_t w, std::uint32_t h, float *rgb);
/* the network: rgb w x h x 3 -> out (4 w) x (4 h) x 3, not clamped */
void esr_net(const float *rgb, std::uint32_t w, std::uint32_t h, unsigned wrap, float *out);
/* the network's colour at the output texel (ox, oy) of factor f (2, 4 or 6), from net
 * ((4 w) x (4 h) x 3) */
void esr_sample(const float *net, std::uint32_t w, std::uint32_t h, unsigned f, unsigned wrap, std::uint32_t ox,
                std::uint32_t oy, float rgb[3]);
void esr_merge(const std::uint8_t *src, std::uint32_t w, std::uint32_t h, unsigned f, unsigned wrap,
               const float *net, std::uint8_t *dst);
/* the whole filter, f 2, 4 or 6 */
void esr(const std::uint8_t *src, std::uint32_t w, std::uint32_t h, unsigned f, unsigned wrap, std::uint8_t *dst);

} // namespace rte

#endif
