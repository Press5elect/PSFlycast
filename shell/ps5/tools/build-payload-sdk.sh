#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Press5elect
# SPDX-License-Identifier: GPL-3.0-or-later
# Additional term (GPL-3.0 section 7(b)): keep the attribution "OGBox by Press5elect"; see OGBox's NOTICE.
#
# PSFlyCast: the SDK the two payloads (sandbox-elevator.elf, notify-relay.elf) are built with. After
# OGBox's ps5/tools/build-payload-sdk.sh (OGBox by Press5elect).
#
#   PS5_PAYLOAD_SDK=<sdk> shell/ps5/tools/build-payload-sdk.sh <folder>      prints the folder
#
# A copy of the installed payload SDK with its startup code (crt1.o) built from the source of the
# same revision (PS5_PAYLOAD_SDK_FORK, default ../PS5_PayloadSDK) and
# shell/ps5/payload-sdk/crt-upstream.patch. The installed one is a release's binary, which ends a
# payload before its main() on a firmware newer than itself. The title keeps the SDK as pinned.
set -euo pipefail
src=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../../.." && pwd)
sdk=$(cd -- "${PS5_PAYLOAD_SDK:?names the installed payload SDK}" && pwd)
out=${1:?usage: build-payload-sdk.sh <folder>}
fork=${PS5_PAYLOAD_SDK_FORK:-$src/../PS5_PayloadSDK}
patch="$src/shell/ps5/payload-sdk/crt-upstream.patch"
revision=$(<"$sdk/.ps5-sdk-revision")
clang=$(readlink -f -- "${PS5_CLANG:-$(command -v clang-18 || command -v clang)}")
llvm=$(dirname -- "$clang")
stamp="$revision $("$clang" --version | head -1) $(cat -- "$patch" "${BASH_SOURCE[0]}" | sha256sum | cut -d' ' -f1)"
if [[ ! -f $out/.stamp || $(<"$out/.stamp") != "$stamp" ]]; then
	work=$(mktemp -d)
	trap 'rm -rf -- "$work"' EXIT
	git -C "$fork" archive "$revision" crt | tar -x -C "$work"
	patch -s -p1 -d "$work" < "$patch"
	: > "$work/Makefile.inc"	# it only looks for LLVM, which is named here
	make -s -C "$work/crt" crt1.o CC="$clang" LD="$llvm/ld.lld" >&2
	rm -rf -- "$out"
	mkdir -p -- "$(dirname -- "$out")"
	cp -a -- "$sdk" "$out"
	install -m 0644 "$work/crt/crt1.o" "$out/target/lib/crt1.o"
	printf '%s' "$stamp" > "$out/.stamp"
fi
(cd -- "$out" && pwd)
