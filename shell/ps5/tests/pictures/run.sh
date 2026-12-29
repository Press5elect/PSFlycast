#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Press5elect
# SPDX-License-Identifier: GPL-2.0-or-later
# PSFlyCast - the interface's picture files (ps5_pictures.cpp) on a PC: under ASan and UBSan, under
# TSan, then optimised with the time the drawing thread waits, before and now.
#
#   shell/ps5/tests/pictures/run.sh <work folder>
set -euo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
front=$(cd "$here/../.." && pwd)
root=$(cd "$front/../.." && pwd)
work=${1:?usage: run.sh <work folder>}
build() {
	local name=$1
	shift
	mkdir -p "$work/$name"
	"${CXX:-clang++}" -std=c++20 -g -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers "$@" \
		-I "$front" -I "$root/core" -isystem "$root/core/deps" -isystem "$root/core/deps/imgui" \
		-isystem "$root/core/deps/stb" -isystem "$root/core/deps/nowide/include" \
		"$here/pictures_test.cpp" "$front/ps5_pictures.cpp" -lpthread -o "$work/$name/pictures_test"
}
build asan -O1 -fsanitize=address,undefined -fno-sanitize-recover=undefined &
build tsan -O2 -fsanitize=thread &
build fast -O2 &
for job in $(jobs -p); do wait "$job"; done
for name in asan tsan; do
	"$work/$name/pictures_test" "$work/$name" > "$work/$name.log" 2>&1 &
done
failed=0
for job in $(jobs -p); do wait "$job" || failed=1; done
for name in asan tsan; do
	echo "-- $name"
	cat "$work/$name.log"
done
echo "-- fast"
"$work/fast/pictures_test" "$work/fast" timed || failed=1
exit $failed
