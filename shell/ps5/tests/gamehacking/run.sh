#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Press5elect
# SPDX-License-Identifier: GPL-3.0-or-later
# PSFlyCast - what is read of GameHacking.org's pages (ps5_gamehacking_logic.h) on a PC, under
# ASan and UBSan, from made-up pages in the shapes the site's have.
#
#   shell/ps5/tests/gamehacking/run.sh <work folder>
set -euo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
front=$(cd "$here/../.." && pwd)
work=${1:?usage: run.sh <work folder>}
mkdir -p "$work"
flags=(-g -O1 -Wall -Wextra -Werror -std=c++20 -fsanitize=address,undefined -fno-sanitize-recover=undefined -I "$front")
"${CXX:-clang++}" "${flags[@]}" "$here/gamehacking_test.cpp" -o "$work/gamehacking_test"
"$work/gamehacking_test"
