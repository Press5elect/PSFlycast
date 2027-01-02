# Building PSFlyCast

The steps from an empty machine are in the README's [Building](../../README.md#building) section,
which a release's source notice points to; this page is what a developer needs beside them.

## The pins

| Part | Where | Revision (build 149) | Moved by |
| --- | --- | --- | --- |
| Flycast | `upstream` = github.com/flyinghead/flycast, branch `dev` | `fca27f0ac` | a merge commit (`Merge Flycast dev <rev> (<date>)`) |
| PS5_Vulkan | `../PS5_Vulkan`, unmodified | `7f492b4` | README's checkout line |
| PS5_Mesa | `../PS5_Mesa`, branch `psflycast-radv-27` made by the script | base `75238ae4db32` (PS5_Mesa main of 2026-11-17), gives tree `facc48aeb0b0` (revision `fa0787ccf8d0` with signed commits, another without) | `shell/ps5/mesa/BASE`; `build-radv-psflycast.sh` (`EXPECTED_TREE=`) |
| The driver patches | `shell/ps5/mesa/0001` to `0023`: PSSwanStation's `ps5/patches/PS5_Mesa` as they are; `0024` to `0026`: OGBox's | in this repository | the script requires the revision they give, and what the title relies on by subject and by commit |
| Payload SDK fork | github.com/mihawk-99/PS5_PayloadSDK, its `platform/tools/setup-sdk.sh` | `88d6e41` (SDK v0.45) | README's `sdk=` line |
| libsmb2 | `../libsmb2` | `0c773fc` (master, 29 December 2026; a guest asks for an anonymous session itself, `SMB2_SEC_NONE`; the console's arc4random as its random source, `shell/ps5/smb/config.h`) | README's checkout line; `shell/ps5/ps5.cmake` lists its files by name |
| RTE | `shell/ps5/third_party/rte`, a copy of github.com/Press5elect/rte | `d3f971b` | copied by hand, unmodified; its shaders are in the copy as SPIR-V |
| FFmpeg, mbedTLS | `../deps-src/ffmpeg-n9.1`, `../deps-src/mbedtls-3.6.8` | n9.1, v3.6.8 | README's clone lines |
| libretro-database | `../libretro-database` (the cheat files) | its master | none |

Before a build: look for newer upstream Flycast `dev` and newer parts, and say what changed
(`git fetch upstream dev`, `git log a..upstream/dev`; `git ls-remote` for the others). A pin
moves in one commit with the README's Building lines and `release/components.json`.

## The driver

- The driver is PSSwanStation's: its `ps5/patches/PS5_Mesa` (and `BASE`) copied into
  `shell/ps5/mesa` byte for byte, attribution headers and all. They are Crux2's driver patches
  0001-0004 and 0009-0017 and 0021-0024 fitted to PS5_Mesa main (Crux2 by Press5elect; two from
  PS5CEMU-HAR, GPL-3.0), PSFlyCast's 119.88 Hz and variable refresh (0011, 0012), OGBox's HDR10
  framebuffers (0014) and OGBox's 0025 and 0026 (Mesa main merged up to `05eb1dc97c0` with 20 later
  upstream fixes; the video-out open timed in the log), PS5_Mesa main's two commits of 18 December
  (0021, 0022) and Mesa main of 22 December (0023). 0024-0026 are OGBox's 0027-0029, from Cemu-PS5:
  how far the GPU is said to be, waits that end sooner, submissions on a thread of their own. Everything PSFlyCast's own 0001-0008 did is
  in it: 0001, 0002 and 0007 are 0011, 0012 and 0014 unchanged, 0003-0006 are PS5 Mesa commits in
  the base, and 0008 is 0018 plus PS5 Mesa `f5610fe2709` in the base.
- `build-radv-psflycast.sh` makes branch `psflycast-radv-27` of `../PS5_Mesa` from `BASE` with
  `git -c user.name=Claude -c user.email=noreply@anthropic.com am --committer-date-is-author-date`,
  checks the result is the base plus one commit per patch, with the tree `EXPECTED_TREE` (`facc48aeb0b0`;
  the revision was `fa0787ccf8d0`, and is another where `commit.gpgsign` differs: the same source), the subjects and
  PS5 Mesa commits the title relies on, and builds it with PS5_Vulkan's `tools/build-radv.sh`.
  `PSFLYCAST_RADV_REMAKE=1` makes the branch again. A full build is 679 steps.
  `CRUX2_MESA_PATCHES` is not read any more.
- The two largest patches (0008, 61 MB, and 0019, 11 MB) are kept as `.patch.xz` (27 MB and
  1.2 MB) to stay under GitHub's 50 MB warning; unpacked they are PSSwanStation's bytes. The script
  unpacks them to a temporary folder and gives `git am` every patch as a file (the same patches as
  one stream give other commits).
- When PSSwanStation moves its driver, its folder is copied in again (the large ones compressed with
  `xz -9e -T1`) and `EXPECTED_TREE` follows. A patch
  only PSFlyCast needs goes after them as the next `shell/ps5/mesa/00NN` (`git format-patch`), and
  `EXPECTED_TREE` becomes the tree the set then gives. A patch from PS5_Mesa's own history keeps
  its author; one written here needs Mesa's `Generated-by: LLM` trailer.
- `RADV_PS5_STREAM_ZERO` (0015) and `RADV_PS5_TOP_DOWN` (0017) are off unless set; the title sets
  neither. 0016's `wsi_videoout_take_wait_stats(uint64_t *values, int count)` gives and resets the
  acquire wait counts: acquires, acquires that waited, then the count and nanoseconds of waits for a
  vblank, for the GPU's frame, for a full queue and for images all held (10 values); it returns how
  many it wrote.
- PS5_Vulkan stays unmodified: the script passes it the Mesa revision and, for Mesa 27, runs a copy
  of its `build-radv.sh` with `amd-options` for `amd-use-llvm`. The driver is still compiled with
  PS5_Vulkan's own SDK, `b83202b`; between it and `88d6e41` (which PSSwanStation's PS5_Vulkan patch
  pins, and the title uses) the headers the driver includes only gained declarations.
- `release/components.json` records the driver's tree (`git -C ../PS5_Mesa rev-parse
  psflycast-radv-27^{tree}`) and the patches in its `where`.

## The machine

Ubuntu 24.04 with the README's packages. Also needed, not in the README's list: `rsync` (the
driver build), `meson` and `mako` from pip, and the title's submodules (`git submodule update
--init --recursive`). For the PC tests: `mesa-vulkan-drivers`, `libvulkan-dev`,
`vulkan-validationlayers` and `glslang-tools` ([testing.md](testing.md)). PS5_Vulkan's `make`
stops at its own sample's link; the host tool and `libc.prx` are made before that.

## What each version was built with

v1.4.9 (test build 149) has the parts of v1.4.8. Flycast's `dev` is at `68f21fbe2` on 2 January (sound chip, ARM7 and GD-ROM accuracy, Vulkan texture uploads): not taken, so that the test build differs by its one fix.

v1.4.8 (build 148; test builds 141 to 147) has the parts of v1.4.7, RTE, and libsmb2 `0c773fc` (29 December): nothing newer on 29 December in Flycast's `dev` or the driver.

v1.4.7 is made with Flycast `dev` at `fca27f0ac` (27 December), libsmb2 `0419ccc` (26 December), the driver with `shell/ps5/mesa` 0024-0026 (`fa0787ccf8d0`, tree `facc48aeb0b0`), and the two
payloads' startup code from upstream's payload SDK `ca939c8` (27 December): the installed SDK's
`crt1.o` is the v0.45 release's, which knows firmware up to 14.10 and ends a payload before its
`main()` on any other. The rest is as v1.4.6. Mesa main had nothing for this driver since `7f2a03c1b5e`
(20 commits to 28 December: GFX12, Intel, tools).
v1.4.6 (and builds 133 to 136) is made with Flycast `dev` at `5676821ea` (25 December; build 132 with `7cff2a08d`), the driver with
`shell/ps5/mesa` 0021-0023 (`3b4757e8c1e9`, tree `e9a88ad3468a`), the payload SDK fork at `88d6e41`,
libsmb2 `994bc15` (23 December) and FFmpeg n9.1; PS5_Vulkan `7f492b4`, the driver's SDK `b83202b` and
mbedTLS v3.6.8 as before.
v1.4.5 is made with Flycast `dev` at `2790586` (13 December) and libsmb2 `6923153` (14 December);
the driver, PS5_Vulkan and the payload SDK fork as v1.4.4.
The build after 118 is made with PS5_Mesa `75238ae4db32` and `shell/ps5/mesa` 0001-0020, the
revision `c9a92597421d` (tree `cb09c3343ae2`) PSSwanStation builds, in place of PS5_Mesa `1ba9874`
with Crux2's patches at `08c3507` and `shell/ps5/mesa` 0001-0008 (`7ae71744c6d`, tree
`e68172b1ae2c`); PS5_Vulkan `7f492b4` and the driver's SDK `b83202b` as before.
v1.3.9 is made with Flycast `dev` at `63e7d91`, PS5_Vulkan `7f492b4` (its changes since
`f410e67` are its Windows-game broker and a test; nothing a title links), two more PS5
Mesa commits, `7bd4aac55d8` and `0f86253f674` (`shell/ps5/mesa/0005` and `0006`), OGBox's
HDR10 framebuffers on request (`0007`, OGBox's `ps5/patches/mesa-27/0019`), the
payload SDK fork at `3345cde` and libsmb2 `177a9de`.
v1.3.8 and v1.3.7 are made as v1.3.6 is, with two more driver commits, PS5 Mesa `53cc83ff82b`
and `249fe49d2d8` (`shell/ps5/mesa/0003` and `0004`; the first had one conflict with
Crux2's patches, resolved by hand and said in its message), and the payload SDK fork
at `e105cf6`. PS5 Mesa's `f5610fe2709` (a freed buffer's memory kept until the GPU has
run what was submitted before it) is not applied: Crux2's patches already keep a freed
buffer's memory that way, and `f5610fe2709` also covers sparse ranges and a retry after a
failed allocation, which this title does not use.
v1.3.6 and v1.3.5 are made with PS5_Vulkan `f410e67` as published, PS5_Mesa `1ba9874`
plus Crux2's driver patches at `08c3507` (Mesa 27.0-devel of 2026-10-31), the
payload SDK fork at `b5efad5` and libsmb2 `7e4ff97`; the driver is compiled
with the SDK at `b83202b`. `build-radv-psflycast.sh` runs PS5_Vulkan's
`build-radv.sh` with Mesa 27's `amd-options` in place of its older
`amd-use-llvm`. v1.3.3 and v1.3.4 had Crux2's patches at `2afe8e5`.
v1.2.0 is made with PS5_Vulkan `f410e67` (with one line changed in
`tools/build-radv.sh`: the Mesa revision), PS5_Mesa `1ba9874` plus the two
patches in `shell/ps5/mesa`, the payload SDK fork at `b5efad5` and libsmb2
`7e4ff97`; RADV's archive is compiled with the SDK at `b83202b`. v1.1.0 and its two candidates are made with PS5_Vulkan `5b5e4fc`, PS5_Mesa `7b59ef2` plus the
two patches, the payload SDK fork at `b5efad5` and libsmb2 `7e4ff97`; RADV's
archive is compiled with the SDK at `b83202b`. (PS5_Mesa's two commits after
`7b59ef2` change its OpenGL-on-Vulkan driver, which is not in the title:
RADV is as it was.) v1.0.0 to v1.0.2 were made with PS5_Vulkan
`3f3ee69`, PS5_Mesa `0b2d6d1` plus the patches (one up to v1.0.1, two from
v1.0.2), and the payload SDK fork at `cd3b239`. (Those two repositories'
histories were rewritten by their author on 2026-10-05 and every commit got
a new id: the same trees are now `504adad` and `a9ca6bd`.) `BUILD.txt` in
the title's folder names what a build was made from.
