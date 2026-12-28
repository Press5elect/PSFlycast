#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Press5elect
# SPDX-License-Identifier: GPL-3.0-or-later
# Additional term (GPL-3.0 section 7(b)): keep the attribution "Cemu-PS5 by Press5elect"; see Cemu-PS5's NOTICE.
#
# PSFlyCast: the payloads' startup code (crt1.o of shell/ps5/tools/build-payload-sdk.sh), run here for
# each firmware version (after Cemu-PS5, by Press5elect). Needs PS5_PAYLOAD_SDK and ../PS5_PayloadSDK
# (PS5_PAYLOAD_SDK_FORK), else NOT RUN. CRT1 names another crt1.o to try.
#   shell/ps5/tests/payloads/run.sh <work folder>
set -euo pipefail
here=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
root=$(cd -- "$here/../../../.." && pwd)
work=${1:?usage: run.sh <work folder>}
mkdir -p "$work"
crt1=${CRT1:-}
if [[ -z $crt1 ]]; then
	if [[ ! -f ${PS5_PAYLOAD_SDK:-}/.ps5-sdk-revision || ! -d ${PS5_PAYLOAD_SDK_FORK:-$root/../PS5_PayloadSDK} ]]; then
		echo "payloads: NOT RUN (needs PS5_PAYLOAD_SDK and the payload SDK's source)"
		exit 0
	fi
	crt1=$(bash "$here/../../tools/build-payload-sdk.sh" "$work/payload-sdk")/target/lib/crt1.o
fi
objcopy --weaken-symbol=__crt_syscall --redefine-sym _start=payload_start "$crt1" "$work/crt1.o"
${CC:-cc} -std=gnu11 -O1 -g -Wall -Wextra -no-pie "$here/helper_firmware_test.c" "$work/crt1.o" -o "$work/helper_firmware_test"
"$work/helper_firmware_test"
