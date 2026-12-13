#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Press5elect
# SPDX-License-Identifier: GPL-2.0-or-later
# PSFlyCast - the updater (ps5_update.cpp) on a PC, after PSSwanStation's ps5/tests/update: releases
# from a stand-in for GitHub (stubs.cpp), installs and goings back cut at every step and recovered
# at the next start, a kept build that is not as it was kept. Built with the address and
# undefined-behaviour sanitizers, then with the thread sanitizer (the updater works on a thread).
# libzip is the project's own (core/deps/libzip), built here without CMake.
#
#   shell/ps5/tests/update/run-update-tests.sh <work folder> [asan] [tsan]   (both by default)
#
# Prints "update (<build>): N checks passed"; a failure makes the exit status non-zero.
set -euo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
front=$(cd "$here/../.." && pwd)
repo=$(cd "$front/../.." && pwd)
work=${1:?usage: run-update-tests.sh <work folder> [asan] [tsan]}
shift
builds=${*:-asan tsan}
mkdir -p "$work"
work=$(cd "$work" && pwd)
CXX=${CXX:-clang++}
case $CXX in
	*clang++*) CC=${CC:-${CXX/clang++/clang}} ;;
	*g++*) CC=${CC:-${CXX/g++/gcc}} ;;
	*) CC=${CC:-cc} ;;
esac
# On CI (CI=true, as GitHub's runners set) a test that cannot run is a failure, not a pass.
notrun() { echo "$1"; [[ ${CI:-} == true ]] && { echo "  (on CI that is a failure: the job installs what it needs)"; exit 1; }; exit 0; }
if ! echo '#include <zlib.h>' | "$CC" -E -x c - >/dev/null 2>&1; then
	notrun "update: NOT RUN (no zlib headers: apt-get install zlib1g-dev)"
fi

# libzip: its two generated headers and its error strings, as its CMake makes them for this machine.
lz="$repo/core/deps/libzip"
gen="$work/libzip-gen"
mkdir -p "$gen"
version=$(sed -n 's/^ *VERSION \([0-9.]*\)$/\1/p' "$lz/CMakeLists.txt" | head -1)
version=${version:-1.10.1}
cat > "$gen/zipconf.h" <<EOF
#ifndef _HAD_ZIPCONF_H
#define _HAD_ZIPCONF_H
#define LIBZIP_VERSION "$version"
#define ZIP_STATIC
#ifndef __clang__
#define _Nullable
#define _Nonnull
#endif
#include <inttypes.h>
typedef int8_t zip_int8_t;
typedef uint8_t zip_uint8_t;
typedef int16_t zip_int16_t;
typedef uint16_t zip_uint16_t;
typedef int32_t zip_int32_t;
typedef uint32_t zip_uint32_t;
typedef int64_t zip_int64_t;
typedef uint64_t zip_uint64_t;
#define ZIP_INT8_MIN (-ZIP_INT8_MAX-1)
#define ZIP_INT8_MAX 0x7f
#define ZIP_UINT8_MAX 0xff
#define ZIP_INT16_MIN (-ZIP_INT16_MAX-1)
#define ZIP_INT16_MAX 0x7fff
#define ZIP_UINT16_MAX 0xffff
#define ZIP_INT32_MIN (-ZIP_INT32_MAX-1L)
#define ZIP_INT32_MAX 0x7fffffffL
#define ZIP_UINT32_MAX 0xffffffffLU
#define ZIP_INT64_MIN (-ZIP_INT64_MAX-1LL)
#define ZIP_INT64_MAX 0x7fffffffffffffffLL
#define ZIP_UINT64_MAX 0xffffffffffffffffULL
#endif
EOF
cat > "$gen/config.h" <<EOF
#ifndef HAD_CONFIG_H
#define HAD_CONFIG_H
#include "zipconf.h"
#define ENABLE_FDOPEN
#define HAVE_FILENO
#define HAVE_FCHMOD
#define HAVE_FSEEKO
#define HAVE_FTELLO
#define HAVE_LOCALTIME_R
#define HAVE_MKSTEMP
#define HAVE_SNPRINTF
#define HAVE_STRCASECMP
#define HAVE_STRDUP
#define HAVE_STRTOLL
#define HAVE_STRTOULL
#define HAVE_STDBOOL_H
#define HAVE_STRINGS_H
#define HAVE_UNISTD_H
#define HAVE_DIRENT_H
#define SIZEOF_OFF_T 8
#define SIZEOF_SIZE_T 8
#define PACKAGE "libzip"
#define VERSION "$version"
#endif
EOF
python3 -I - "$lz/lib/zip.h" "$lz/lib/zipint.h" "$gen/zip_err_str.c" <<'EOF'
import re, sys
zip_h, zipint_h, out = sys.argv[1:4]
def entries(path, pattern):
    text = open(path, encoding="utf-8").read()
    return re.findall(pattern, text)
errors = entries(zip_h, r"#define ZIP_ER_([A-Z0-9_]+) ([0-9]+)[ \t]+/([-*0-9a-zA-Z, ']*)/")
details = entries(zipint_h, r"#define ZIP_ER_DETAIL_([A-Z0-9_]+) ([0-9]+)[ \t]+/([-*0-9a-zA-Z, ']*)/")
def row(comment):
    kind, _, words = comment.strip(" *").partition(" ")
    return '    { %s, "%s" },\n' % (kind, words.strip())
with open(out, "w") as f:
    f.write('#include "zipint.h"\n#define L ZIP_ET_LIBZIP\n#define N ZIP_ET_NONE\n#define S ZIP_ET_SYS\n#define Z ZIP_ET_ZLIB\n'
            '#define E ZIP_DETAIL_ET_ENTRY\n#define G ZIP_DETAIL_ET_GLOBAL\n')
    f.write("const struct _zip_err_info _zip_err_str[] = {\n" + "".join(row(c) for _, _, c in errors) + "};\n")
    f.write("const int _zip_err_str_count = sizeof(_zip_err_str)/sizeof(_zip_err_str[0]);\n")
    f.write("const struct _zip_err_info _zip_err_details[] = {\n" + "".join(row(c) for _, _, c in details) + "};\n")
    f.write("const int _zip_err_details_count = sizeof(_zip_err_details)/sizeof(_zip_err_details[0]);\n")
EOF
# The sources its CMake builds on a system like this one (no bzip2, xz, zstd or crypto).
sources=$(sed -n '/^add_library(zip$/,/^  )$/p' "$lz/lib/CMakeLists.txt" | grep -o 'zip_[a-z0-9_-]*\.c' | grep -v '^zip_err_str\.c$')
objects=()
mkdir -p "$work/libzip"
for source in $sources zip_source_file_stdio_named.c zip_random_unix.c; do
	object="$work/libzip/${source%.c}.o"
	if [[ ! -f $object || $lz/lib/$source -nt $object ]]; then
		"$CC" -O1 -g -w -fPIC -DHAVE_CONFIG_H -I "$gen" -I "$lz/lib" -c "$lz/lib/$source" -o "$object"
	fi
	objects+=("$object")
done
"$CC" -O1 -g -w -fPIC -DHAVE_CONFIG_H -I "$gen" -I "$lz/lib" -c "$gen/zip_err_str.c" -o "$work/libzip/zip_err_str.o"
objects+=("$work/libzip/zip_err_str.o")

# Flycast's own headers (which ps5_frontend.h reads) as the system's: their warnings are not this test's.
includes=(-I "$front" -isystem "$repo/core" -isystem "$repo/core/deps" -isystem "$repo/core/deps/json"
	-isystem "$repo/core/deps/nowide/include" -isystem "$repo/core/deps/libretro-common/include" -isystem "$gen" -isystem "$lz/lib")
failed=0
for build in $builds; do
	case $build in
		asan) sanitize=(-fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer) ;;
		tsan) sanitize=(-fsanitize=thread) ;;
		*) echo "unknown build: $build"; exit 2 ;;
	esac
	"$CXX" -g -O1 -Wall -Wextra -Werror -std=c++20 -pthread -DPS5_UPDATE_TEST=1 "${sanitize[@]}" "${includes[@]}" \
		"$here/update_test.cpp" "$here/stubs.cpp" "$front/ps5_update.cpp" "$front/ps5_news.cpp" "${objects[@]}" -lz \
		-o "$work/update_test_$build"
	rm -rf "$work/run-$build"
	if ASAN_OPTIONS=detect_leaks=1 TSAN_OPTIONS=halt_on_error=1:second_deadlock_stack=1 UBSAN_OPTIONS=print_stacktrace=1 \
			"$work/update_test_$build" "$work/run-$build" "$build"; then
		:
	else
		echo "update ($build): FAILED"
		failed=1
	fi
done
exit $failed
