#!/usr/bin/env bash
# PSFlyCast - the crash report (ps5_diag.cpp's signal handler) on a PC, under UBSan (ASan is left
# out: it has a SIGSEGV handler and an allocator of its own, and the test replaces malloc).
# Modelled on PSSwanStation's tests/crash (Press5elect).
#
#   shell/ps5/tests/crash/run.sh <work folder>
#
# Each case is one crash of crash_test (crash_test.cpp says what each does); each must end by
# its signal within 20 s (a hang is a failure), with exactly one report in flycast-boot.log:
#   eight        8 threads fault at once, 5 times over: one report, naming one of the 8 threads
#   nested-segv  a second SIGSEGV inside the handler, on the thread writing the report (after
#                the report, and before its first line): the end, at once, no second report
#   nested-ill   the same with SIGILL, which the handler takes and ends at once (owner == self)
#   in-malloc    a fault inside malloc, its lock held: the report is whole all the same
#   memory       the log kept in memory: the crash writes it to the file, the report after it
#   terminate    an uncaught exception: its type and message, then the report of SIGABRT
#   stuck        the report blocks for ever and a second thread faults: it waits 10 s, then ends it
#   slow         the report writes slowly for 14 s and a second thread faults: it waits while the
#                report gets on, so the report is whole
# No case may allocate after its fault (status 42).
#
# Copyright 2026 Press5elect and the PSFlyCast contributors
# SPDX-License-Identifier: GPL-2.0-or-later
set -uo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
front=$(cd "$here/../.." && pwd)
work=${1:?usage: run.sh <work folder>}
mkdir -p "$work"
flags=(-g -O1 -Wall -Wextra -Werror -std=c++20 -pthread -fsanitize=undefined -fno-sanitize-recover=undefined)
# The title's code is where the report looks for return addresses (ps5-title.ld's symbols).
"${CXX:-clang++}" "${flags[@]}" -I "$front" -I "$here/host" "$here/crash_test.cpp" "$front/ps5_diag.cpp" \
	-Wl,--defsym=__ps5_text_start=__executable_start -Wl,--defsym=__ps5_text_end=etext -ldl \
	-o "$work/crash_test" || exit 1

checks=0
failures=0
check() { # what, condition result (0 passes)
	checks=$((checks + 1))
	if [[ $2 != 0 ]]; then
		echo "FAILED: $1"
		failures=$((failures + 1))
	fi
}
# One crash: the case, the signal it must end with, the number of the run, and how many reports
# it leaves (1 unless said).
crash() {
	local what=$1 signal=$2 run=$3 want=${4:-1} log
	rm -rf "$work/log"
	mkdir -p "$work/log"
	# In a subshell whose errors are not shown: bash's own "Segmentation fault" line is expected.
	(CRASH_TEST_NESTED=${nested:-} CRASH_TEST_WHERE=${where:-} timeout 20 "$work/crash_test" "$what" "$work/log" \
		> "$work/out.txt" 2>&1; exit $?) 2>/dev/null
	status=$?
	log=$work/log/flycast-boot.log
	reports=$(grep -c '^=== CRASH' "$log" 2>/dev/null)
	ends=$(grep -c '^=== end of crash report ===' "$log" 2>/dev/null)
	check "$what $run: ended by signal $signal within 20 s (exit $status: $(tail -1 "$work/out.txt"))" \
		$([[ $status == $((128 + signal)) ]]; echo $?)
	check "$what $run: $want report(s) (found ${reports:-0})" $([[ ${reports:-0} == "$want" ]]; echo $?)
	[[ $want == 0 ]] && return
	check "$what $run: the report is about signal ${first:-$signal}" \
		$(grep -q "^=== CRASH: signal ${first:-$signal} " "$log"; echo $?)
	check "$what $run: the last step before it" $(grep -q '^last step: ' "$log"; echo $?)
}

# Eight threads at once, five times over.
for run in 1 2 3 4 5; do
	crash eight 11 "$run"
	check "eight $run: the report names the thread (one of worker-0..7)" \
		$(grep -Eq '^thread: worker-[0-7]$' "$work/log/flycast-boot.log"; echo $?)
	check "eight $run: the report is whole" $([[ $ends == 1 ]]; echo $?)
	check "eight $run: rip is found in the title's code" $(grep -Eq '^rip: 0x[0-9a-f]+ = eboot\+0x' "$work/log/flycast-boot.log"; echo $?)
	check "eight $run: the stack's return addresses" $(grep -Eq '^stack \(eboot offsets\): [0-9a-f]' "$work/log/flycast-boot.log"; echo $?)
done

# A second fault inside the handler, on the thread writing the report: once the report is written
# (where the console's notification is sent), and before its first line.
nested=segv where=late crash nested-segv 11 late
check "nested-segv late: the report is whole, and not written again" $([[ $ends == 1 ]]; echo $?)
nested=ill where=late first=11 crash nested-ill 4 late
check "nested-ill late: the report is whole, and not written again" $([[ $ends == 1 ]]; echo $?)
nested=segv where=early crash nested-segv 11 early 0
nested=ill where=early crash nested-ill 4 early 0

# A fault inside malloc, its lock held.
crash in-malloc 11 1
check "in-malloc: the report is whole" $([[ $ends == 1 ]]; echo $?)
check "in-malloc: it names the thread" $(grep -q '^thread: allocator$' "$work/log/flycast-boot.log"; echo $?)

# The log kept in memory, written by the crash.
crash memory 11 1
log=$work/log/flycast-boot.log
check "memory: the file says why it was written" \
	$(grep -q '^\[log: kept in memory until now; written because of a crash\]' "$log"; echo $?)
check "memory: the lines kept in memory come first" \
	$(awk '!a && /before the log is open/ { a = NR } !b && /the crash test: memory/ { b = NR } !c && /^=== CRASH/ { c = NR } END { exit !(a && b && c && a < b && b < c) }' "$log"; echo $?)
check "memory: the report is whole" $([[ $ends == 1 ]]; echo $?)

# A report that blocks (its log on a drive or a share gone): the second thread's wait ends.
nested=hang where=late crash stuck 11 1
check "stuck: the report is the first thread's" $(grep -q '^thread: first$' "$work/log/flycast-boot.log"; echo $?)

# A report written slowly (a slow share or USB drive), longer than 10 s: the second thread waits
# while it gets on, so the report is whole.
crash slow 11 1
check "slow: the report is the first thread's" $(grep -q '^thread: first$' "$work/log/flycast-boot.log"; echo $?)
check "slow: the report is whole" $([[ $ends == 1 ]]; echo $?)

# An exception nobody catches.
crash terminate 6 1
check "terminate: the exception's type and message" \
	$(grep -q 'terminate: uncaught exception std::runtime_error: nobody catches this' "$work/log/flycast-boot.log"; echo $?)
check "terminate: the report names the thread" $(grep -q '^thread: main$' "$work/log/flycast-boot.log"; echo $?)

if [[ $failures != 0 ]]; then
	echo "crash: $failures of $checks checks FAILED"
	exit 1
fi
echo "crash: $checks checks passed"
