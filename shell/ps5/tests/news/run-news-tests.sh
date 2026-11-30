#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Press5elect
# SPDX-License-Identifier: GPL-3.0-or-later
# PSFlyCast - "What's new" (ps5_news.cpp) on a PC, under ASan and UBSan, with the real README.
#
#   shell/ps5/tests/news/run-news-tests.sh <work folder>
set -euo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
front=$(cd "$here/../.." && pwd)
work=${1:?usage: run-news-tests.sh <work folder>}
mkdir -p "$work"
flags=(-g -O1 -Wall -Wextra -Werror -std=c++20 -fsanitize=address,undefined -fno-sanitize-recover=undefined -I "$front")
"${CXX:-clang++}" "${flags[@]}" "$here/news_test.cpp" "$front/ps5_news.cpp" -o "$work/news_test"
"$work/news_test" "$front/README.md"
