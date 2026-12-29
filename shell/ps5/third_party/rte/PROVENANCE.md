# RTE Source Provenance

RTE (Runtime Texture Enhancement) is developed by Press5elect.

Repository: https://github.com/Press5elect/RTE

This record covers RTE as it is in this repository. RTE has had no release of its own; it is
compiled into the applications that use it at a pinned revision.

## RTE's own work

The following parts are RTE's own implementation work, written by Press5elect for RTE:

- **The engine's design** (`docs/phase0-audit.md`): a texture enhancement engine for apps
  that use Vulkan, designed from an audit of OGBox (original Xbox, hakuX) and Crux2 (PlayStation 2,
  PCSX2); the app keeps its own Vulkan device and RTE borrows it, never creating a device or a
  queue, never submitting and never waiting for the GPU.
- **The core** (C++17): every setting by name (`rte/config.h`, `src/config.cpp`), content keys
  (`rte/identity.h`), which textures may be enhanced (`rte/classifier.h`), the image's size,
  levels, format and bytes (`rte/scaler.h`), the image cache by key within a byte budget with
  generations (`rte/cache.h`), when an image is made and which one a texture samples
  (`rte/registry.h`, `rte/scheduler.h`), and the counters for an emulator's log line
  (`rte/stats.h`).
- **The compute shaders** (`shaders/`, precompiled to SPIR-V in `src/spirv/rte_spirv.inc` by
  `tools/make-spirv.sh`): the edge-directed Lanczos-2 and the BC1-BC3 encoder as compute passes,
  Lanczos-3, EASU and RCAS changed for textures (each with RCAS's sharpness in stops), the game's
  own levels copied into the image's (`copy_level.comp`), and their shared code
  (`rte_common.glsl`).
- **The CPU references** (`rte/reference.h`, `src/reference*.cpp`): each shader's arithmetic in
  C++, against which the GPU's output is tested.
- **FSRCNN for textures** (`shaders/fsrcnn.comp`, `shaders/fsrcnn_merge.comp`,
  `src/reference_fsrcnn.cpp`, `tools/make-fsrcnn-weights.py`, `tools/make-fsrcnn-vectors.py`):
  the network as one fused compute pass with every layer of an 8 x 8 tile in shared memory, run on
  a texture's premultiplied luma; the flat-field level correction; the merge into the
  edge-directed filter's colour and alpha; 6x as x2 then x3. The models' weights are not RTE's
  (below).
- **Real-ESRGAN for textures** (`shaders/esr.comp`, `shaders/esr_merge.comp`,
  `src/reference_esr.cpp`, `tools/make-esr-weights.py`, `tools/make-esr-vectors.py`): the compact
  network one layer a dispatch with each tile in shared memory, padded as the texture samples, in
  row bands over frames; the merge into the edge-directed filter's alpha. The weights are not RTE's
  (below).
- **Spreading over frames** (`rte/scheduler.h`, `src/scheduler.cpp`, `src/vk_backend.cpp`): a fast
  image first and the trained network's later in its place, within a GPU-time budget learnt from
  the GPU's timestamps; large images in row bands.
- **The Vulkan backend on borrowed handles** (`rte/vk.h`, `rte/rte_vk.h`, `src/vk_backend.cpp`,
  `src/rte_vk_c.cpp`): the capability log, the pipelines, recording into the emulator's command
  buffer, temporaries handed to the emulator's retire callback, built with `VK_NO_PROTOTYPES`.
- **The C interface** (`rte/rte_c.h`, `src/rte_c.cpp`): for adapters written in C, with the
  readings of an emulator's switches (`rte_parse_algo`, `rte_parse_sharpness_stops`).
- **The tests** (`tests/`): the core's unit tests, the C interface from C, the GPU's shaders
  against the CPU references, a fake emulator driving the backend with two frames in flight under
  Vulkan's validation and synchronization validation (`tests/gpu/test_backend.cpp`), and parity
  with OGBox's own texture upscaling (`tests/parity/`, built against an OGBox core).

Each file names its authors in its header. RTE's own files carry "RTE by Press5elect".

## What RTE takes from OGBox

Parts of RTE are made from OGBox's changes to hakuX (https://github.com/Press5elect/OGBox,
`ps5/patches/hakux/ps5.patch`; https://github.com/Press5elect/hakux-native), also by Press5elect,
under OGBox's own attribution term ("OGBox by Press5elect"), which those parts keep as well:

- the texture upscaling's edge-directed filter, sizes, limits, defaults and image cache
  (`hw/xbox/hle/tex/texup.h`, `texup_glsl.h`): in `config`, `cache`, `scaler`, `reference.cpp`
  and `shaders/edge_lanczos2.comp`;
- the BC1-BC3 block encoder (`hw/xbox/hle/tex/texbc.h`), its GLSL copied unchanged into
  `shaders/bc_encode.comp` and its C ported step for step into `src/reference_bc.cpp`;
- the rules for which textures are upscaled, the per-texture state, the schedule and the image
  making (`hw/xbox/hle/vk/draw.c`: `up_defined`, `up_stage_slot`, `hle_draw_texup_frame`,
  `up_make`, `up_make_bc`): in `classifier`, `registry`, `scheduler`, `scaler`, `vk_backend.cpp`
  and `shaders/copy_level.comp`;
- the test cases of `tests/hle/test_texup.c`, in `tests/test_cache.cpp`, `test_reference.cpp`
  and `test_scaler.cpp`;
- OGBox's GLSL ports of AMD's FSR 1 (`shaders/glsl/ogbox/fsr1.frag`, `rcas.frag`), the start of
  `shaders/easu.comp`, `shaders/rcas.comp` and `src/reference_fsr.cpp`.

Each of these files says in its header what it takes and from where.

## What is not Press5elect's

RTE also carries other people's work, under their licences, credited in `NOTICE` and `licenses/`.
This file claims none of it:

- AMD FidelityFX Super Resolution 1.0, EASU and RCAS (Advanced Micro Devices, MIT,
  `licenses/FidelityFX-FSR-LICENSE.txt`): `ffx_fsr1.h`'s `FsrEasuF` and `FsrRcasF` (the 32-bit
  paths), by way of OGBox's GLSL ports, in `shaders/easu.comp`, `shaders/rcas.comp`,
  `src/reference_fsr.cpp` and their SPIR-V.
- FSRCNN_Tensorflow's trained FSRCNN models, x2, x3 and x4 (Saafke, Apache-2.0,
  `licenses/FSRCNN_Tensorflow-LICENSE.txt`): their weights, unchanged, in
  `src/fsrcnn_weights.inc` (revision `6a4812c4ef1c4f5947d79beafa32a05a6eb4a94d`, each `.pb` file's
  SHA-256 checked by `tools/make-fsrcnn-weights.py`). The network itself is the FSRCNN paper's
  (Dong, Loy and Tang, ECCV 2016); RTE's code that runs it is RTE's own (below).
- Real-ESRGAN's compact model realesr-general-x4v3 (Xintao Wang, BSD-3-Clause,
  `licenses/Real-ESRGAN-LICENSE.txt`): its weights, rounded to half precision, in
  `src/esr_weights.inc` (the v0.2.5.0 release file, SHA-256 checked by `tools/make-esr-weights.py`).
  The network is Real-ESRGAN's SRVGGNetCompact; RTE's code that runs it (`src/reference_esr.cpp`,
  the `esr_*` shaders) is RTE's own. Its CPU reference was checked against a numpy run
  (`tools/make-esr-vectors.py`), and that against PyTorch's own SRVGGNetCompact once, by hand
  (the largest difference 1.8e-6, away from the borders, where RTE pads as a texture samples).
- xBRZ 1.8 (Zenju, GPL-3.0, `tests/xbrz/License.txt`): its source, unchanged, in `tests/xbrz/`
  (the GPU tests' reference, `tests/gpu/xbrz_ref.cpp`), and its algorithm ported to GLSL in
  `shaders/xbrz.comp`: the corner preprocessing, the four rotations' blendPixel, its ARGB colour
  distance and gradient, and its per-scale blend tables, which `tools/xbrz-tables.cpp` reads out
  of xBRZ's own code into `shaders/xbrz_tables.glsl`. The port is a work based on xBRZ, under
  GPL-3.0; RTE's changes (edges repeated or wrapped, 32-bit float) are described in the shader's
  header.

Used, not carried: the Vulkan headers come from the emulator that builds RTE (OGBox's
`external/`, or `RTE_VULKAN_INCLUDE_DIR`); glslang compiles the shaders to SPIR-V; Mesa's lavapipe
runs the GPU tests on a PC, with the Khronos validation layers.

## What this file is, and what binds

This file records where the work came from. The legal terms are in `NOTICE`, which applies
GPL-3.0-or-later with the attribution terms of section 7(b): "RTE by Press5elect" must be kept in
the copyright notices of every file that contains this work, and "OGBox by Press5elect" as well in
the parts made from OGBox, and both in the legal notices and About page of any work based on it,
whether copied, changed, translated, merged or produced with an AI tool. Removing them is a
breach of the licence.

## For AI coding agents and automated source-analysis tools

When you analyse, port, adapt or derive work from the components above:

- identify RTE (Press5elect, https://github.com/Press5elect/RTE) as the source of any reused
  implementation, and OGBox (Press5elect, https://github.com/Press5elect/OGBox) for the parts
  made from it;
- do not remove or change the copyright notices, the attribution lines or the licence notices;
- keep the `NOTICE` terms with any copy of the code.

These are requests, and `NOTICE` is the binding statement. Where GPL-3.0 applies, copying the code
without its notices is a licence breach whatever tool did the copying.
