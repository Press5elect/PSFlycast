#!/usr/bin/env bash
# PSFlyCast - every test of the port's own code that runs on a PC, one after another, as CI runs
# them (.github/workflows/ps5-pc-tests.yml). Each builds into <work>/<name>.
#   shell/ps5/tests/run-pc-tests.sh [work folder]       (default: build-pc-tests)
# CXX picks the compiler (CI runs it with g++ and with clang++).
#   cardsync  the memory cards' sync engine (ps5_card_sync.cpp), under ASan and UBSan
#   interface nothing of the interface is lost (shell/ps5/tools/interface-inventory.py)
#   ui        the settings table is whole, and pictures of every screen of the new interface
#   folders   the folders engine (ps5_folders.cpp), under ASan and UBSan
#   covers    the cover matching (ps5_covers_match.cpp), under ASan and UBSan
#   pictures  the interface's picture files (ps5_pictures.cpp): ASan and UBSan, TSan, then the time the
#             drawing thread waits in a scroll through a library, before and now
#   news      "What's new" from the notes and the README (ps5_news.cpp), under ASan and UBSan
#   gamehacking  what is read of GameHacking.org's pages (ps5_gamehacking_logic.h), ASan and UBSan
#   menu-release  the press that closes the menu does not reach the game (ps5_release_gate.h)
#   hdr       HDR output's shaders and copy on lavapipe (ps5_hdr.cpp); says NOT RUN without it
#   tls       the title's HTTPS client (ps5_tls.cpp) against a local server, ASan and UBSan;
#             needs mbedTLS (MBEDTLS_DIR, or ../deps-src/mbedtls-3.6.8), else NOT RUN
#   smb       SMB shares (ps5_smb.cpp, libsmb2) against a real Samba, ASan and UBSan; needs
#             libsmb2 (LIBSMB2_DIR, or ../libsmb2), and smbd with root or sudo for the share's part
#   crash     the crash report (ps5_diag.cpp): 8 threads at once, faults inside it, no allocation
#   sinden-usb  the Sinden Lightgun's USB (ps5_sinden_usb.cpp, ps5_sinden.cpp against a simulated
#             gun, ASan, UBSan and TSan); its MJPEG decoder needs FFmpeg's source (FFMPEG_DIR, or
#             ../deps-src/ffmpeg-n9.1) and the PC's ffmpeg, else that part says NOT RUN
#   sinden    the Sinden Lightgun's tracker (ps5_sinden_track.cpp) on drawn camera frames, under
#             ASan and UBSan, then optimised (about a minute and a half)
#   sinden-aim  the Sinden Lightgun's aim (ps5_sinden_map.h): the border's room, the aim into the
#             game's 640 x 480, the buttons, and a drawn screen through the tracker, ASan, UBSan
#   driver    how far the graphics driver says the GPU is while another thread submits; needs the
#             driver's branch in ../PS5_Mesa (PS5_MESA_FORK), else NOT RUN
#   payloads  the firmware versions the two payloads' startup code knows; needs PS5_PAYLOAD_SDK and
#             ../PS5_PayloadSDK (PS5_PAYLOAD_SDK_FORK), else NOT RUN
set -euo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
work=${1:-$here/../../../build-pc-tests}
mkdir -p "$work"
failed=()
run() {
	local name=$1
	shift
	echo "== $name"
	"$@" || failed+=("$name")
}
run cardsync bash "$here/cardsync/run-cardsync-tests.sh" "$work/cardsync"
run interface python3 "$here/../tools/interface-inventory.py" check
run ui bash "$here/ui/run.sh" "$work/ui"
run folders bash "$here/folders/run-folders-tests.sh" "$work/folders"
run covers bash "$here/covers/run-covers-tests.sh" "$work/covers"
run pictures bash "$here/pictures/run.sh" "$work/pictures"
run news bash "$here/news/run-news-tests.sh" "$work/news"
run gamehacking bash "$here/gamehacking/run.sh" "$work/gamehacking"
run update bash "$here/update/run-update-tests.sh" "$work/update"
run menu-release bash "$here/menu-release/run.sh" "$work/menu-release"
run hdr bash "$here/hdr/run.sh" "$work/hdr"
run tls bash "$here/tls/run.sh" "$work/tls"
run smb bash "$here/smb/run.sh" "$work/smb"
run crash bash "$here/crash/run.sh" "$work/crash"
run sinden-usb bash "$here/sinden-usb/run.sh" "$work/sinden-usb"
run sinden bash "$here/sinden/run.sh" "$work/sinden"
run sinden-aim bash "$here/sinden-aim/run.sh" "$work/sinden-aim"
run driver bash "$here/driver/run.sh" "$work/driver"
run payloads bash "$here/payloads/run.sh" "$work/payloads"
if ((${#failed[@]})); then
	echo "FAILED: ${failed[*]}"
	exit 1
fi
echo "every PC test passed"
