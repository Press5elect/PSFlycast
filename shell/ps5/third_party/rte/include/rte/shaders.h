/*
 * RTE - Runtime Texture Enhancement
 * Copyright (C) 2026 Press5elect
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Additional terms (GPL-3.0 section 7(b)): keep the attribution "RTE by Press5elect"; see NOTICE.
 *
 * The compute shaders, precompiled (tools/make-spirv.sh -> src/spirv/rte_spirv.inc): SPIR-V 1.3
 * for Vulkan 1.1, one entry point "main", local size 8 x 8 x 1, one descriptor set (0), one push
 * constant block (ShaderPush, 32 bytes). Nothing is compiled or loaded at run time.
 *
 * Bindings (set 0), as each shader's ShaderInfo::bindings says it uses them:
 *   0  combined image sampler  the source (unnormalised reads, texelFetch: any sampler will do)
 *   1  storage image           the result, ShaderInfo::dstFormat (rgba8, or rgba16f for easu_premul)
 *   2  combined image sampler  rcas: the original source (for a transparent texel's colour)
 *   3  storage buffer          bc_encode: the blocks' 32-bit words; fsrcnn, esr: the weights (read)
 *   4  storage buffer          esr: the activations (two planes of half pairs)
 * Dispatch: ceil(dstW / 8) x ceil(dstH / 8) x 1 (for bc_encode dstW x dstH are the blocks; for fsrcnn
 * ceil(srcW / 8) x ceil(srcH / 8): a workgroup an 8 x 8 tile of its input; for esr dstW x dstH
 * = srcW x srcH, its input's size).
 *
 * The filters (rte/reference.h holds the CPU reference each must match):
 *   edge_lanczos2  OGBox's filter                       src -> dst (w f x h f), rgba8
 *   lanczos3       separable Lanczos-3                  src -> dst, rgba8
 *   easu           FSR1 EASU, alpha-aware               src -> dst, rgba8
 *   easu_premul    the same, premultiplied              src -> tmp, rgba16f (for rcas)
 *   rcas           FSR1 RCAS on premultiplied RGBA      tmp (+ src) -> dst, rgba8; con = exp2(-stops)
 *   bc_encode      OGBox's BC1/BC2/BC3 encoder          image (srcW x srcH) -> words; mode = 1..3
 *   copy_level     the source's level mode, as it is    src level -> dst (dstW x dstH), rgba8
 *   fsrcnn         FSRCNN at f (2, 3, 4) on the luma    src (mode 0: RGBA, 1: luma) -> dst, r32f
 *   fsrcnn_merge   edge_lanczos2 with FSRCNN's luma     luma (+ src at 2) -> dst, rgba8
 *   esr_first      Real-ESRGAN layer 0                  src -> activations (mode: the planes)
 *   esr            Real-ESRGAN layers 1..32             activations -> activations (mode: layer, planes)
 *   esr_last       its last layer, x4, + the input      activations (+ src) -> 4w x 4h, rgba16f
 *   esr_merge      edge_lanczos2 with its colour        4x image (+ src at 2) -> dst, rgba8
 *   xbrz           xBRZ 1.8 (Zenju), for pixel art      src -> dst (w f x h f, 2 <= f <= 6), rgba8
 */
#ifndef RTE_SHADERS_H
#define RTE_SHADERS_H

#include <cstddef>
#include <cstdint>

namespace rte {

enum class ShaderId : unsigned {
    EdgeLanczos2,
    Lanczos3,
    Easu,
    EasuPremul,
    Rcas,
    BcEncode,
    CopyLevel,
    Fsrcnn,
    FsrcnnMerge,
    Fsrcnn16,                   /* fsrcnn in half precision (shaderFloat16): Fsrcnn's bindings and result */
    EsrFirst,                   /* Real-ESRGAN's layer 0 (esr.comp ESR_FIRST) */
    Esr,                        /* its layers 1..32 (esr.comp) */
    EsrLast,                    /* its last layer, the pixel shuffle and the input (esr.comp ESR_LAST) */
    EsrMerge,
    Xbrz,                       /* xBRZ 1.8 (xbrz.comp; its reference is xBRZ itself, in the GPU tests) */
    Count
};

/* the shaders' push constants (rte_common.glsl RtePush), std430 */
struct ShaderPush {
    std::uint32_t srcW, srcH;   /* the source's texels (bc_encode: the image's) */
    std::uint32_t f;            /* the factor (2, 4 or 6) */
    std::uint32_t wrap;         /* bit 0 wraps on x, bit 1 on y; else the edge repeats */
    std::uint32_t dstW, dstH;   /* the result's texels (bc_encode: blocks) */
    std::uint32_t mode;         /* bc_encode: 1..3 (BC1..BC3); fsrcnn: 0 RGBA input, 1 luma */
    float con;                  /* rcas: the sharpness, exp2(-stops) */
};
static_assert(sizeof(ShaderPush) == 32, "ShaderPush is the shaders' 32-byte block");

enum class StorageFormat : unsigned { None, Rgba8, Rgba16f, R32f };

enum : std::uint32_t {
    kBindSource = 1u << 0,
    kBindResult = 1u << 1,
    kBindOriginal = 1u << 2,
    kBindWords = 1u << 3,
    kBindActs = 1u << 4
};

struct ShaderInfo {
    const char *name;
    const std::uint32_t *code;  /* SPIR-V words */
    std::size_t words;
    std::uint32_t bindings;     /* kBind* */
    StorageFormat dstFormat;    /* binding 1's format */
    std::uint32_t shared;       /* bytes of shared memory a workgroup (0: none) */
};

constexpr std::uint32_t kShaderLocalSize = 8;

const ShaderInfo &shader_info(ShaderId id);

/* the glslang that compiled them (rte_spirv.inc's record) */
const char *shader_compiler();

} // namespace rte

#endif
