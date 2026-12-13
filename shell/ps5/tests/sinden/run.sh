#!/usr/bin/env bash
# PSFlyCast - the Sinden Lightgun tracker (ps5_sinden_track.cpp) on a PC, against camera frames
# test.cpp draws with a known aim: PSSwanStation's tests/sinden (PSSwanStation by Press5elect).
#
#   shell/ps5/tests/sinden/run.sh <work folder> [mode]
#
# mode: check (the default, as run-pc-tests.sh runs it): the quick run under AddressSanitizer
#       and UndefinedBehaviorSanitizer, then the quick run optimised; full: the quick run under
#       the sanitizers, then the full run, optimised, that measures every condition (about two
#       minutes; sinden-lightgun.md's table); quick, asan: that one only.
#
# SINDEN_OUT=<folder> writes some of the frames there (PGM, and PPM with what was found drawn
# on them).
#
# SPDX-FileCopyrightText: 2026 Press5elect
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
front=$(cd "$here/../.." && pwd)
work=${1:?usage: run.sh <work folder> [check|full|quick|asan]}
mode=${2:-check}
mkdir -p "$work"
cxx=${CXX:-c++}
if [[ $mode == check || $mode == full || $mode == asan ]]; then
	"$cxx" -std=c++17 -Wall -Wextra -g -O1 -pthread -fsanitize=address,undefined -fno-sanitize-recover=all \
		-DSINDEN_SANITIZED "$here/test.cpp" "$front/ps5_sinden_track.cpp" -o "$work/sinden_asan"
	"$work/sinden_asan" quick
fi
if [[ $mode == check || $mode == full || $mode == quick ]]; then
	"$cxx" -std=c++17 -Wall -Wextra -O2 -pthread "$here/test.cpp" "$front/ps5_sinden_track.cpp" -o "$work/sinden_test"
	if [[ $mode == full ]]; then
		"$work/sinden_test"
	else
		"$work/sinden_test" quick
	fi
fi
