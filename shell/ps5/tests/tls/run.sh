#!/usr/bin/env bash
# PSFlyCast - the title's own HTTPS client (ps5_tls.cpp) on a PC, under ASan and UBSan, against a
# local server (server.py) with a certificate authority made here: answers of every shape (chunked,
# with extensions, ended by the close, 1xx first, redirects of each kind) and every way one can be
# broken (a bad chunk size or length, a reset, endless 103s, a header over the cap), redirects that
# must not be followed (https to http, a POST to another server) and certificates that must be
# refused (another authority, another name). Modelled on PSSwanStation's tests/tls (Press5elect).
#
#   shell/ps5/tests/tls/run.sh <work folder>
#
# mbedTLS from MBEDTLS_DIR, else ../deps-src/mbedtls-3.6.8 (or 3.6.7) beside the repository,
# compiled once into the work folder with the title's configuration (ps5_mbedtls_config.h).
# Without mbedTLS or openssl it says NOT RUN.
#
# Copyright 2026 Press5elect and the PSFlyCast contributors
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
front=$(cd "$here/../.." && pwd)
repo=$(cd "$front/../.." && pwd)
work=${1:?usage: run.sh <work folder>}
mkdir -p "$work"
work=$(cd "$work" && pwd)
if [[ -z ${MBEDTLS_DIR:-} ]]; then
	for v in 3.6.8 3.6.7; do
		[[ -f $repo/../deps-src/mbedtls-$v/library/ssl_tls.c ]] && { MBEDTLS_DIR=$repo/../deps-src/mbedtls-$v; break; }
	done
fi
# On CI (CI=true, as GitHub's runners set) a test that cannot run is a failure, not a pass.
notrun() { echo "$1"; [[ ${CI:-} == true ]] && { echo "  (on CI that is a failure: the job installs what it needs)"; exit 1; }; exit 0; }
if [[ -z ${MBEDTLS_DIR:-} || ! -f $MBEDTLS_DIR/library/ssl_tls.c ]]; then
	notrun "tls: NOT RUN (no mbedTLS: set MBEDTLS_DIR to an mbedTLS 3.6 checkout)"
fi
command -v openssl >/dev/null || notrun "tls: NOT RUN (no openssl to make the test's certificates)"
MBEDTLS_DIR=$(cd "$MBEDTLS_DIR" && pwd)
cxx=${CXX:-clang++}
case $cxx in
	*clang++*) cc=${cxx/clang++/clang} ;;
	*g++*) cc=${cxx/g++/gcc} ;;
	*) cc=${CC:-cc} ;;
esac
config="-DMBEDTLS_USER_CONFIG_FILE=\"$front/ps5_mbedtls_config.h\""

# mbedTLS, without the sanitizers (it is not what is tested), made again when the compiler, the
# checkout or the configuration changes.
lib=$work/mbedtls
stamp="$cc $MBEDTLS_DIR $(cksum < "$front/ps5_mbedtls_config.h")"
if [[ ! -f $lib/libmbedtls.a || $(cat "$lib/stamp" 2>/dev/null) != "$stamp" ]]; then
	rm -rf "$lib"
	mkdir -p "$lib/obj"
	ls "$MBEDTLS_DIR"/library/*.c | xargs -P "$(nproc)" -I{} sh -c \
		'f={}; exec "$0" -O1 -w -c "$f" -I "$1/include" -I "$1/library" "$2" -o "$3/obj/$(basename "${f%.c}").o"' \
		"$cc" "$MBEDTLS_DIR" "$config" "$lib"
	ar rcs "$lib/libmbedtls.a" "$lib"/obj/*.o
	echo "$stamp" > "$lib/stamp"
fi

flags=(-g -O1 -Wall -Wextra -Werror -std=c++20 -fsanitize=address,undefined -fno-sanitize-recover=undefined)
"$cxx" "${flags[@]}" -I "$front" -I "$here/host" -I "$MBEDTLS_DIR/include" "$config" \
	"$here/tls_test.cpp" "$front/ps5_tls.cpp" "$lib/libmbedtls.a" -o "$work/tls_test"

# The authority the client trusts, the server's certificate for localhost, and one from an
# authority it does not know.
certs=$work/certs
rm -rf "$certs"
mkdir -p "$certs"
(
	cd "$certs"
	openssl req -x509 -newkey rsa:2048 -nodes -keyout ca.key -out ca.pem -days 2 -subj "/CN=PSFlyCast Test CA" 2>/dev/null
	openssl req -newkey rsa:2048 -nodes -keyout srv.key -out srv.csr -subj "/CN=localhost" 2>/dev/null
	printf "subjectAltName=DNS:localhost\nbasicConstraints=CA:FALSE\n" > ext.cnf
	openssl x509 -req -in srv.csr -CA ca.pem -CAkey ca.key -CAcreateserial -out srv.pem -days 2 -extfile ext.cnf 2>/dev/null
	openssl req -x509 -newkey rsa:2048 -nodes -keyout other.key -out other.pem -days 2 -subj "/CN=Other CA" 2>/dev/null
	openssl req -newkey rsa:2048 -nodes -keyout bad.key -out bad.csr -subj "/CN=localhost" 2>/dev/null
	openssl x509 -req -in bad.csr -CA other.pem -CAkey other.key -CAcreateserial -out bad.pem -days 2 -extfile ext.cnf 2>/dev/null
)

rm -f "$work/ports"
python3 "$here/server.py" "$certs" "$work/ports" &
server=$!
trap 'kill $server 2>/dev/null || true' EXIT
for _ in $(seq 100); do
	[[ -f $work/ports ]] && break
	sleep 0.1
done
[[ -f $work/ports ]] || { echo "tls: the test server did not start"; exit 1; }
read -r p_tls p_tls12 p_untrusted p_plain < "$work/ports"
timeout 300 "$work/tls_test" "$certs/ca.pem" "$p_tls" "$p_tls12" "$p_untrusted" "$p_plain" "$work"
