#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Press5elect
# Copyright 2026 Press5elect
# SPDX-License-Identifier: GPL-2.0-or-later
#
# PSFlyCast: build the RADV archive PSFlyCast links.
#
#   shell/ps5/build-radv-psflycast.sh
#   PSFLYCAST_RADV_REMAKE=1 shell/ps5/build-radv-psflycast.sh   (make the branch again first)
#
# The driver is PS5 Mesa (github.com/mihawk-99/PS5_Mesa) at the revision shell/ps5/mesa/BASE
# names (75238ae4db32, PS5_Mesa main of 2026-11-17) with every patch of shell/ps5/mesa, in
# order, applied with `git am --committer-date-is-author-date` as Claude <noreply@anthropic.com>,
# so that the branch's source is the very tree EXPECTED_TREE below (its revision is fa0787ccf8d0
# where the commits are made as here, another where they are signed; the source is the same). The patches up to 0023 are PSSwanStation's
# ps5/patches/PS5_Mesa as they are (github.com/Press5elect/PSSwanStation, by Press5elect), the
# driver PSSwanStation builds (3b4757e8c1e9), then OGBox's:
#   0001-0010  Crux2's ps5/patches/mesa-27 0001-0004, 0009-0014 (Crux2 by Press5elect; two from
#              PS5CEMU-HAR): breadcrumbs, the threaded recorder, the 120 Hz settle, timed waits,
#              the GPU waits' spin and sleep at run time, the output queue depth
#              (wsi_videoout_set_queue_depth), the merge of Mesa main (27.0-devel), the shader
#              cache index without MAP_FIXED, the GFX10.1 hardware workarounds;
#   0011, 0012 PSFlyCast's 119.88 Hz on a VRR display (PS5_VIDEOOUT_59HZ) and variable refresh on
#              request (PS5_VIDEOOUT_VRR), Crux2's 0015 and 0016;
#   0013       variable refresh found while the title runs: the driver calls the title's weak
#              ps5_title_videoout_vrr_unpeg (shell/ps5/ps5_videoout.cpp), Crux2's 0017;
#   0014       OGBox's HDR10 framebuffers on request (wsi_videoout_set_hdr10, for ps5_hdr.cpp);
#   0015-0018  Crux2's 0021-0024: new buffers zeroed with non-temporal stores, only with
#              RADV_PS5_STREAM_ZERO=1; the acquire wait statistics
#              (wsi_videoout_take_wait_stats); direct memory from the top of the pool, only
#              with RADV_PS5_TOP_DOWN=1; what the GPU is done with given back before a buffer
#              is made (0024's first half: its wait after a failed allocation is PS5 Mesa's
#              f5610fe2709, in the base);
#   0019       OGBox's 0025 (OGBox by Press5elect): Mesa main merged up to 05eb1dc97c0
#              (2026-11-20) and 20 later upstream fixes, up to afec8ff3038;
#   0020       OGBox's 0026: the video-out open and the 119.88 Hz configure timed in the log;
#   0021, 0022 PS5_Mesa main's two commits of 2026-12-18, fitted: GC 10.1.3's NGG and compute
#              geometry shader faults, and a pipeline whose shader upload failed is neither used
#              nor cached;
#   0023       Mesa main 7f2a03c1b5e (2026-12-22), the folders RADV is built from;
#   0024-0026  OGBox's 0027-0029, from Cemu-PS5 (both by Press5elect), fitted: the number of the last
#              finished submission can't run ahead of the GPU (no wait waited after that), a wait for
#              the GPU ends soon after it, and submissions are handed to the console by a thread of
#              their own (RADV_PS5_SUBMIT_THREAD=0: in place).
# The title sets neither RADV_PS5_STREAM_ZERO nor RADV_PS5_TOP_DOWN.
# The four PS5 Mesa commits PSFlyCast carried before (53cc83ff82b and 249fe49d2d8, a large buffer
# backed by several direct-memory ranges; 7bd4aac55d8, a cached pipeline that lost a stage is a
# miss; 0f86253f674, the mesh scratch ring at 128 MiB) and f5610fe2709 (a freed buffer's memory
# kept until the GPU has run what was submitted before, and an allocation that fails waits for it
# and tries again) are in the base; the script checks that they are.
# A patch only PSFlyCast needs goes after them as the next shell/ps5/mesa/00NN, and EXPECTED_TREE
# becomes the tree the set then gives.
#
# Everything it applies is in this repository, so the driver's source is PS5_Mesa at the base
# and this repository at its tag. The result is branch psflycast-radv-27 of ../PS5_Mesa.
# Nothing is pushed.
#
# The build is PS5_Vulkan's tools/build-radv.sh release, at the branch's head. Its result is
# moved to PS5_Vulkan's .deps/native/radv-psflycast, which shell/ps5/build.sh and ps5-link.sh
# link when it is there. PS5_Vulkan's own release archive (.deps/native/radv-release) is put
# back as it was.
#
# With the branch already there with EXPECTED_TREE it is built as it is; PSFLYCAST_RADV_REMAKE=1 (or no
# branch yet) makes it again from the base.
#
# Environment: PS5_VULKAN_DIR and PS5_MESA_FORK name other places; JOBS is passed on to the
# build (when build-radv.sh reads it).
set -euo pipefail
src=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)
vulkan=$(cd -- "${PS5_VULKAN_DIR:-$src/../PS5_Vulkan}" && pwd)
mesa=$(cd -- "${PS5_MESA_FORK:-$src/../PS5_Mesa}" && pwd)
own="$src/shell/ps5/mesa"
pin=$(<"$own/BASE")
EXPECTED_TREE=facc48aeb0b0df49afa6587a305c6bb05a0529bf
branch=psflycast-radv-27
# Settings of the user's own that would change how the patches are read are left out. Whether
# the commits are signed (commit.gpgsign) changes the revision but not the tree, so the tree is
# what is checked below.
who=(-c user.name=Claude -c user.email=noreply@anthropic.com -c am.messageid=false -c am.keepcr=false
	-c am.threeWay=false)
# The patches in order; the two largest are kept compressed (.patch.xz) to stay under GitHub's
# 50 MB warning: each is the same bytes as PSSwanStation's once unpacked. git am is given them as
# files (read from one stream, they give other commits).
patches=("$own"/0*.patch "$own"/0*.patch.xz)
mapfile -t patches < <(printf '%s\n' "${patches[@]}" | grep -v '\*' | sort)

[[ -n ${CRUX2_MESA_PATCHES:-} ]] &&
	echo "build-radv-psflycast: CRUX2_MESA_PATCHES is not read any more (the patches are in shell/ps5/mesa)" >&2
[[ $pin =~ ^[0-9a-f]{40}$ ]] && (( ${#patches[@]} > 0 )) ||
	{ echo "build-radv-psflycast: no base revision or no patches in $own" >&2; exit 1; }

# The branch is made in the fork's working tree: that must hold no change of its own.
if [[ -n $(git -C "$mesa" status --porcelain --untracked-files=no) ]]; then
	echo "build-radv-psflycast: $mesa has uncommitted changes; commit or stash them first" >&2
	exit 1
fi

make_branch() {
	echo "==> PS5 Mesa ${pin:0:12} with ${#patches[@]} patches from shell/ps5/mesa"
	git -C "$mesa" cat-file -e "$pin^{commit}" 2>/dev/null || git -C "$mesa" fetch --quiet origin
	git -C "$mesa" checkout --quiet -B "$branch" "$pin"
	local unpacked p
	command -v xz > /dev/null || { echo "build-radv-psflycast: xz is needed for shell/ps5/mesa/*.patch.xz" >&2; exit 1; }
	unpacked=$(mktemp -d)
	trap 'rm -rf -- "$unpacked"' EXIT
	local files=()
	for p in "${patches[@]}"; do
		case $p in
			*.xz) xz -dc -- "$p" > "$unpacked/$(basename "${p%.xz}")"; files+=("$unpacked/$(basename "${p%.xz}")") ;;
			*) files+=("$p") ;;
		esac
	done
	if ! git -C "$mesa" "${who[@]}" am --quiet --whitespace=nowarn --committer-date-is-author-date "${files[@]}"; then
		rm -rf -- "$unpacked"
		git -C "$mesa" am --abort || true
		echo "build-radv-psflycast: a patch of shell/ps5/mesa did not apply on ${pin:0:12}" >&2
		exit 1
	fi
	rm -rf -- "$unpacked"
	trap - EXIT
}

if [[ ${PSFLYCAST_RADV_REMAKE:-0} == 1 ]] || ! git -C "$mesa" rev-parse --verify --quiet "refs/heads/$branch" > /dev/null; then
	make_branch
fi

# The branch must be the base plus exactly these patches: the tree they give, one commit each.
if [[ $(git -C "$mesa" rev-parse "$branch^{tree}") != "$EXPECTED_TREE" ||
	$(git -C "$mesa" rev-list --count "$pin..$branch") != "${#patches[@]}" ]] ||
	! git -C "$mesa" merge-base --is-ancestor "$pin" "$branch"; then
	echo "build-radv-psflycast: $branch (tree $(git -C "$mesa" rev-parse --short=12 "$branch^{tree}")) is not the base" \
		"plus the ${#patches[@]} patches (tree ${EXPECTED_TREE:0:12})" >&2
	echo "  (PSFLYCAST_RADV_REMAKE=1 makes it again from shell/ps5/mesa)" >&2
	exit 1
fi
# What PSFlyCast relies on, by subject (the patches) and by commit (PS5 Mesa's own, in the base):
# its display changes, the run-time variable refresh, HDR10, the queue depth, the GPU waits, the
# acquire wait statistics and the buffer-memory fixes. A new EXPECTED_TREE must still hold them.
subjects=$(git -C "$mesa" log --format=%s "$pin..$branch")
for wanted in "119.88 Hz on a VRR display" "leave its fixed rate" "variable refresh found while the title runs" \
	"HDR10 framebuffers on request" "0011-wsi-videoout-a-title-sets-how-far-it-may-run-ahead" "spin and sleep chosen at run time" \
	"acquire wait statistics" "what the GPU is done with given back before a buffer is made" \
	"0012-mesa-27.0-devel" "0014-radv-ps5-gfx101-hardware-workarounds" "0025-mesa-main-2026-11-20" "fix GC 10.1.3 NGG/compute-GS faults" "Mesa main 7f2a03c1b5e" \
	"can't run ahead of the GPU" "ends soon after the GPU does" "AGC is called from a thread of its own"; do
	grep -qF -- "$wanted" <<< "$subjects" ||
		{ echo "build-radv-psflycast: $branch lacks \"$wanted\"" >&2; exit 1; }
done
for commit in 53cc83ff82b 249fe49d2d8 7bd4aac55d8 0f86253f674 f5610fe2709; do
	git -C "$mesa" merge-base --is-ancestor "$commit" "$branch" ||
		{ echo "build-radv-psflycast: $branch lacks PS5 Mesa $commit" >&2; exit 1; }
done
revision=$(git -C "$mesa" rev-parse "$branch")
echo "==> building $branch at ${revision:0:11}"

# PS5_Vulkan's release archive is held aside while its build script builds ours in its place.
native="$vulkan/.deps/native"
hold=""
if [[ -d "$native/radv-release" ]]; then
	hold=$(mktemp -d "$native/.radv-release-hold.XXXXXX")
	mv "$native/radv-release" "$hold/"
fi
restore() {
	if [[ -n "$hold" && -d "$hold/radv-release" ]]; then
		rm -rf "$native/radv-release"
		mv "$hold/radv-release" "$native/"
		rmdir "$hold"
	fi
}
# Mesa 27 (patch 0012) replaced meson's amd-use-llvm with the amd-options array, which PS5_Vulkan's
# build-radv.sh at f410e67 still passes (meson refuses the old name). PS5_Vulkan stays as published:
# a copy of its script beside it, with the option named the new way, builds when the tree asks.
builder="$vulkan/tools/build-radv.sh"
copy=""
if git -C "$mesa" show "$branch:meson.options" 2>/dev/null | grep -q "'amd-options'" &&
	grep -q -- '-Damd-use-llvm=false' "$builder"; then
	copy="$vulkan/tools/.build-radv-psflycast.sh"
	sed 's/-Damd-use-llvm=false/-Damd-options=/' "$builder" > "$copy"
	builder="$copy"
	echo "==> PS5_Vulkan's build-radv.sh with amd-options in place of amd-use-llvm (Mesa 27)"
fi
restore_all() { [[ -n $copy ]] && rm -f -- "$copy"; restore; }
trap restore_all EXIT
(cd "$vulkan" && PS5_MESA_FORK="$mesa" PS5_MESA_REVISION="$revision" JOBS="${JOBS:-}" bash "$builder" release)
rm -rf "$native/radv-psflycast"
mv "$native/radv-release" "$native/radv-psflycast"
{
	echo
	echo "PSFlyCast: PS5 Mesa $pin, branch $branch at $revision (tree $(git -C "$mesa" rev-parse "$branch^{tree}")),"
	echo "with the patches of PSFlyCast's shell/ps5/mesa (PSSwanStation's ps5/patches/PS5_Mesa), applied with"
	echo "git am --committer-date-is-author-date:"
	for patch in "${patches[@]}"; do echo "  $(basename "$patch")"; done
} >> "$native/radv-psflycast/PROVENANCE.txt"
echo "==> $native/radv-psflycast (Mesa $branch ${revision:0:11}); shell/ps5/build.sh links it"
