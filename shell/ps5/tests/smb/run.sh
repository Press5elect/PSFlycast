#!/usr/bin/env bash
# PSFlyCast - games and memory cards on an SMB share (ps5_smb.cpp, with libsmb2 and the title's
# socket shim shell/ps5/smb/ps5_smb_compat.c) on a PC, under ASan and UBSan, against a real Samba
# server started here: a folder listed, files read every way a game reads them (streamed and in
# memory), the memory cards' whole-file writes (the .part and .old dance, a refused rename putting
# the old card back), names a server may give filtered, and the account changed while a file is
# open. Modelled on PSSwanStation's tests/smb (Press5elect).
#
#   shell/ps5/tests/smb/run.sh <work folder>
#
# libsmb2 from LIBSMB2_DIR, else ../libsmb2 beside the repository; without it, NOT RUN. Samba's
# smbd is started on port 445 (ps5_smb.cpp asks that port), as root: run as root, or with sudo that
# asks no password (as CI's runner has). Without smbd, either of those, or a free port 445, only the
# checks that need no server are run, and it says the others were NOT RUN.
#
# Copyright 2026 Press5elect and the PSFlyCast contributors
# SPDX-License-Identifier: GPL-2.0-or-later
set -euo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
front=$(cd "$here/../.." && pwd)
repo=$(cd "$front/../.." && pwd)
work=${1:?usage: run.sh <work folder>}
mkdir -p "$work"
work=$(cd "$work" && pwd)
# On CI (CI=true, as GitHub's runners set) a test that cannot run is a failure, not a pass.
notrun() { echo "$1"; [[ ${CI:-} == true ]] && { echo "  (on CI that is a failure: the job installs what it needs)"; exit 1; }; exit 0; }
smb2=${LIBSMB2_DIR:-$repo/../libsmb2}
if [[ ! -f $smb2/lib/libsmb2.c ]]; then
	notrun "smb: NOT RUN (no libsmb2: set LIBSMB2_DIR to a checkout of github.com/sahlberg/libsmb2)"
fi
smb2=$(cd "$smb2" && pwd)
cxx=${CXX:-clang++}
case $cxx in
	*clang++*) cc=${cxx/clang++/clang} ;;
	*g++*) cc=${cxx/g++/gcc} ;;
	*) cc=${CC:-cc} ;;
esac
sanitize=(-fsanitize=address,undefined -fno-sanitize-recover=undefined)

# Flycast's and libsmb2's headers as system ones: their warnings are not this test's.
# libsmb2 as ps5.cmake builds it: its files by name, the shim, the same libc names bound to it.
names="aes aes_reference aes128ccm alloc asn1-ber compat errors hmac hmac-md5 init libsmb2 md4c md5 ntlmssp pdu
	sha1 sha224-256 sha384-512 smb2-cmd-cancel smb2-cmd-close smb2-cmd-create smb2-cmd-echo smb2-cmd-error
	smb2-cmd-flush smb2-cmd-ioctl smb2-cmd-lock smb2-cmd-logoff smb2-cmd-negotiate smb2-cmd-notify-change
	smb2-cmd-oplock-break smb2-cmd-query-directory smb2-cmd-query-info smb2-cmd-read smb2-cmd-session-setup
	smb2-cmd-set-info smb2-cmd-tree-connect smb2-cmd-tree-disconnect smb2-cmd-write smb2-data-file-info
	smb2-data-filesystem-info smb2-data-security-descriptor smb2-data-reparse-point smb2-share-enum smb3-seal
	smb2-signing socket spnego-wrapper sync timestamps unicode usha"
lib=$work/libsmb2
stamp="$cc $smb2 $(git -C "$smb2" rev-parse HEAD 2>/dev/null || true) $(cat "$front/smb/config.h" "$front/smb/ps5_smb_compat.c" | cksum)"
if [[ ! -f $lib/libsmb2.a || $(cat "$lib/stamp" 2>/dev/null) != "$stamp" ]]; then
	rm -rf "$lib"
	mkdir -p "$lib/obj"
	defines=(-DHAVE_CONFIG_H "-D_U_=__attribute__((unused))" -DSOL_TCP=6
		-Dgetlogin_r=ps5_smb_getlogin_r -Dgethostname=ps5_smb_gethostname -Dreadv=ps5_smb_readv -Dwritev=ps5_smb_writev
		-Dgetaddrinfo=ps5_smb_getaddrinfo -Dfreeaddrinfo=ps5_smb_freeaddrinfo
		-Dfcntl=ps5_smb_fcntl -Dconnect=ps5_smb_connect -Darc4random_buf=ps5_arc4random_buf)
	# Compiled side by side; the flags have no spaces in them.
	export SMB_CC=$cc SMB_FLAGS="-g -O1 -w ${sanitize[*]} -I $here/host -I $smb2/include -I $smb2/include/smb2 -I $smb2/lib ${defines[*]}"
	{
		for name in $names; do echo "$smb2/lib/$name.c $lib/obj/$name.o"; done
		echo "$front/smb/ps5_smb_compat.c $lib/obj/ps5_smb_compat.o"
	} | xargs -P "$(nproc)" -n 2 sh -c 'exec $SMB_CC $SMB_FLAGS -c "$0" -o "$1"'
	ar rcs "$lib/libsmb2.a" "$lib"/obj/*.o
	echo "$stamp" > "$lib/stamp"
fi
"$cxx" -g -O1 -Wall -Wextra -Werror -std=c++20 "${sanitize[@]}" -I "$front" \
	-isystem "$repo/core" -isystem "$repo/core/deps" -isystem "$repo/core/deps/nowide/include" \
	-isystem "$smb2/include" "$here/smb_test.cpp" "$lib/libsmb2.a" -pthread -o "$work/smb_test"

root=$work/root
rm -rf "$root"
mkdir -p "$root"
why=""
# smbd runs as root (port 445); as another user, through sudo when it asks no password (CI).
as_root=()
[[ $(id -u) != 0 ]] && sudo -n true 2>/dev/null && as_root=(sudo -n)
smbd=$(command -v smbd || echo /usr/sbin/smbd)
if [[ ! -x $smbd ]]; then
	why="no smbd: apt-get install samba"
elif [[ $(id -u) != 0 && ${#as_root[@]} == 0 ]]; then
	why="smbd on port 445 needs root, or sudo without a password"
elif (exec 3<>/dev/tcp/127.0.0.1/445) 2>/dev/null; then
	why="port 445 is taken"
fi
if [[ -n $why ]]; then
	"$work/smb_test" "$root"
	notrun "smb: the share's checks NOT RUN ($why)"
fi

# A share of our own: guest, read and write, its files this user's.
srv=$work/samba
rm -rf "$srv"
# Samba's state and sockets in a short folder of their own (a socket's path has a length limit).
state=$(mktemp -d "${TMPDIR:-/tmp}/psflycast-smb.XXXXXX")
mkdir -p "$srv/share/Games/Dreamcast" "$state/run/ncalrpc"
chmod 777 "$srv/share"
head -c 3000017 /dev/urandom > "$srv/share/blob.bin"
: > "$srv/share/empty.bin"
printf 'first line\nsecond line\nno newline' > "$srv/share/Games/readme.txt"
head -c 4096 /dev/urandom > "$srv/share/Games/Game (v1.0) [!].cdi"
cat > "$srv/smb.conf" <<CONF
[global]
  server role = standalone server
  map to guest = Bad User
  guest account = $(id -un)
  smb ports = 445
  interfaces = lo
  bind interfaces only = yes
  lock directory = $state
  state directory = $state
  cache directory = $state
  private dir = $state
  pid directory = $state/run
  ncalrpc dir = $state/run/ncalrpc
  log file = $state/log.%m
  disable netbios = yes
  server min protocol = SMB2
[test]
  path = $srv/share
  read only = no
  guest ok = yes
  force user = $(id -un)
CONF
stop() {
	local pid
	pid=$(cat "$state"/run/*.pid 2>/dev/null || true)
	if [[ -n $pid ]]; then
		"${as_root[@]}" kill "$pid" 2>/dev/null || true
		for _ in $(seq 50); do "${as_root[@]}" kill -0 "$pid" 2>/dev/null || break; sleep 0.1; done
	fi
	"${as_root[@]}" rm -rf "$state"
}
trap stop EXIT
"${as_root[@]}" "$smbd" -D -s "$srv/smb.conf" || { echo "smb: smbd did not start (its log: $state/log.smbd)"; tail -5 "$state/log.smbd" 2>/dev/null; exit 1; }
for _ in $(seq 50); do (exec 3<>/dev/tcp/127.0.0.1/445) 2>/dev/null && break; sleep 0.2; done
timeout 300 "$work/smb_test" "$root" "$srv/share"
