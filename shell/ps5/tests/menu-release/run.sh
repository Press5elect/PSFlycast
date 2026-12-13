#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Press5elect
# SPDX-License-Identifier: GPL-2.0-or-later
# PSFlyCast - the press that closes the menu over a game does not reach the game (the release
# gate, ps5_release_gate.h, after OGBox's), on a PC, under ASan and UBSan.
#
#   shell/ps5/tests/menu-release/run.sh <work folder>
set -euo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
front=$(cd "$here/../.." && pwd)
work=${1:?usage: run.sh <work folder>}
mkdir -p "$work"
flags=(-g -O1 -Wall -Wextra -Werror -std=c++20 -fsanitize=address,undefined -fno-sanitize-recover=undefined -I "$front")
"${CXX:-clang++}" "${flags[@]}" "$here/menu_release_test.cpp" -o "$work/menu_release_test"
"$work/menu_release_test"
