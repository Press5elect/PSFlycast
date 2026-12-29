/*
 * RTE - Runtime Texture Enhancement
 * Copyright (C) 2026 Press5elect
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Additional terms (GPL-3.0 section 7(b)): keep the attribution "RTE by Press5elect"; see NOTICE.
 *
 * The embedded SPIR-V (rte/shaders.h). The words are tools/make-spirv.sh's; easu, easu_premul and
 * rcas are AMD's FSR1 (MIT, licenses/FidelityFX-FSR-LICENSE.txt) as changed by OGBox and RTE; fsrcnn
 * runs Saafke/FSRCNN_Tensorflow's models (Apache-2.0, licenses/FSRCNN_Tensorflow-LICENSE.txt); esr
 * Real-ESRGAN's realesr-general-x4v3 (BSD-3-Clause, licenses/Real-ESRGAN-LICENSE.txt); xbrz is a port
 * of Zenju's xBRZ 1.8 (GPL-3.0, tests/xbrz/License.txt).
 */
#include "rte/shaders.h"

namespace rte {

namespace {

#include "spirv/rte_spirv.inc"

#define RTE_SPV(n) rte_spv_##n, sizeof(rte_spv_##n) / sizeof(rte_spv_##n[0])

const ShaderInfo k_shaders[] = {
    { "edge_lanczos2", RTE_SPV(edge_lanczos2), kBindSource | kBindResult, StorageFormat::Rgba8, 0 },
    { "lanczos3", RTE_SPV(lanczos3), kBindSource | kBindResult, StorageFormat::Rgba8, 0 },
    { "easu", RTE_SPV(easu), kBindSource | kBindResult, StorageFormat::Rgba8, 0 },
    { "easu_premul", RTE_SPV(easu_premul), kBindSource | kBindResult, StorageFormat::Rgba16f, 0 },
    { "rcas", RTE_SPV(rcas), kBindSource | kBindResult | kBindOriginal, StorageFormat::Rgba8, 0 },
    { "bc_encode", RTE_SPV(bc_encode), kBindSource | kBindWords, StorageFormat::None, 0 },
    { "copy_level", RTE_SPV(copy_level), kBindSource | kBindResult, StorageFormat::Rgba8, 0 },
    /* fsrcnn: the input 20 x 20, layers 2 to 6 in 12 x 16 x 16 and 12 x 14 x 14 floats */
    { "fsrcnn", RTE_SPV(fsrcnn), kBindSource | kBindResult | kBindWords, StorageFormat::R32f,
      4 * (20 * 20 + 12 * 16 * 16 + 12 * 14 * 14) },
    { "fsrcnn_merge", RTE_SPV(fsrcnn_merge), kBindSource | kBindResult | kBindOriginal, StorageFormat::Rgba8, 0 },
    /* fsrcnn16: the input 20 x 20 halves, layers 2 to 6 in 6 x 16 x 16 and 6 x 14 x 14 half pairs */
    { "fsrcnn16", RTE_SPV(fsrcnn16), kBindSource | kBindResult | kBindWords, StorageFormat::R32f,
      2 * 20 * 20 + 4 * (6 * 16 * 16 + 6 * 14 * 14) },
    /* esr: a 10 x 10 tile, 3 floats (esr_first) or 32 half pairs a texel */
    { "esr_first", RTE_SPV(esr_first), kBindSource | kBindWords | kBindActs, StorageFormat::None, 4 * 10 * 10 * 3 },
    { "esr", RTE_SPV(esr), kBindWords | kBindActs, StorageFormat::None, 4 * 10 * 10 * 32 },
    { "esr_last", RTE_SPV(esr_last), kBindSource | kBindResult | kBindWords | kBindActs, StorageFormat::Rgba16f,
      4 * 10 * 10 * 32 },
    { "esr_merge", RTE_SPV(esr_merge), kBindSource | kBindResult | kBindOriginal, StorageFormat::Rgba8, 0 },
    { "xbrz", RTE_SPV(xbrz), kBindSource | kBindResult, StorageFormat::Rgba8, 0 },
};
static_assert(sizeof(k_shaders) / sizeof(k_shaders[0]) == (unsigned)ShaderId::Count, "a ShaderInfo a shader");

} // namespace

const ShaderInfo &shader_info(ShaderId id)
{
    return k_shaders[(unsigned)id < (unsigned)ShaderId::Count ? (unsigned)id : 0u];
}

const char *shader_compiler()
{
    return RTE_SPIRV_COMPILER;
}

} // namespace rte
