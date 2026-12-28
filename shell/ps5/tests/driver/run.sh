#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Press5elect
# SPDX-License-Identifier: GPL-3.0-or-later
# Additional term (GPL-3.0 section 7(b)): keep the attribution "Cemu-PS5 by Press5elect"; see Cemu-PS5's NOTICE.
#
# PSFlyCast: how far the graphics driver says the GPU is, while another thread submits (after
# Cemu-PS5's ps5/tests/driver/run-queue-poll-test.sh, by Press5elect). Runs the function as it stands
# in ../PS5_Mesa's branch psflycast-radv-27 (PS5_MESA_FORK), which build-radv-psflycast.sh makes;
# NOT RUN without it.
#   shell/ps5/tests/driver/run.sh <work folder>
set -euo pipefail
here=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
root=$(cd -- "$here/../../../.." && pwd)
work=${1:?usage: run.sh <work folder>}
mesa=${PS5_MESA_FORK:-$root/../PS5_Mesa}
tree=$(sed -n 's/^EXPECTED_TREE=//p' "$root/shell/ps5/build-radv-psflycast.sh")
if [[ $(git -C "$mesa" rev-parse --verify --quiet 'psflycast-radv-27^{tree}' 2>/dev/null) != "$tree" ]]; then
	echo "driver: NOT RUN ($mesa has no branch psflycast-radv-27 at the tree $tree)"
	exit 0
fi
mkdir -p "$work"
git -C "$mesa" show psflycast-radv-27:src/amd/vulkan/winsys/ps5/radv_ps5_winsys.c |
	awk '/^uint64_t$/ { held = $0; next }
		held != "" { on = /^radv_ps5_queue_poll\(/; if (on) print held; held = "" }
		on { print } on && /^}/ { exit }' > "$work/poll.c"
grep -q '^radv_ps5_queue_poll' "$work/poll.c"
${CC:-cc} -std=gnu11 -O2 -Wall -Wextra -I"$work" "$here/queue_poll_test.c" -o "$work/queue_poll_test" -lpthread
"$work/queue_poll_test"
