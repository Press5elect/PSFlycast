#!/usr/bin/env bash
# PSFlyCast - the Sinden Lightgun's aim on a PC (ps5_sinden_map.h, and the screen as drawn through
# the tracker to the game's 640 x 480): test.cpp, under AddressSanitizer and
# UndefinedBehaviorSanitizer, then optimised.
#
#   shell/ps5/tests/sinden-aim/run.sh <work folder>
#
# SPDX-FileCopyrightText: 2026 Press5elect
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
front=$(cd "$here/../.." && pwd)
work=${1:?usage: run.sh <work folder>}
mkdir -p "$work"
cxx=${CXX:-c++}
"$cxx" -std=c++17 -Wall -Wextra -g -O1 -pthread -fsanitize=address,undefined -fno-sanitize-recover=all \
	"$here/test.cpp" "$front/ps5_sinden_track.cpp" -o "$work/sinden_aim_asan"
"$work/sinden_aim_asan"
"$cxx" -std=c++17 -Wall -Wextra -O2 -pthread "$here/test.cpp" "$front/ps5_sinden_track.cpp" -o "$work/sinden_aim_test"
"$work/sinden_aim_test"
