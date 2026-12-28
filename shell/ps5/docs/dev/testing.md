# Testing

Three kinds of evidence, in this order of weight: a run on the console (its boot log), a test that
runs the real code on a PC, and a build that links. Say which one a claim rests on.

## The PC tests in the repository

`shell/ps5/tests/run-pc-tests.sh [work folder]` runs them all; CI runs it with g++ and clang++
(`.github/workflows/ps5-pc-tests.yml`) on every push that touches `shell/ps5`.

| Test | What it runs | Notes |
| --- | --- | --- |
| `tests/cardsync` | the memory cards' sync engine (`ps5_card_sync.cpp`) on folders in memory, ASan and UBSan | Crux2's test plus a check of `is_card` |
| `tests/folders` | the folders engine (`ps5_folders.cpp`) on folders made in a temporary directory, ASan and UBSan (70 checks) | the browser's walk, the writable probe, `lookFor`, `folders.cfg`, which folders are in use when a drive is gone |
| `tools/interface-inventory.py check` | that no label of the interface at v1.3.9 is gone from the code | acknowledged changes are in `interface-inventory.json` |
| `tests/menu-release` | the release gate (`ps5_release_gate.h`): a button held when the menu closes over a game reaches the game only at its next press, ASan and UBSan | after OGBox's ReleaseGate; shows the ungated feed giving the game the closing press |
| `tests/hdr` | HDR output's shaders and copy (`ps5_hdr.cpp`'s own text) on lavapipe, with the validation layer | OGBox's test; says NOT RUN without lavapipe |
| `tests/tls` | the title's HTTPS client (`ps5_tls.cpp`) with mbedTLS and the title's configuration, against a local server (`server.py`) over TLS 1.3, TLS 1.2 and plain HTTP, ASan and UBSan (68 checks) | after PSSwanStation's; answers well made and broken (chunk sizes, lengths, a reset, endless 103s, a header over the cap), a reset ending a read-to-close body only where the caller checks it, redirects refused (to plain HTTP, a POST to another server, a control character), certificates refused (another authority, another name); NOT RUN without mbedTLS (`MBEDTLS_DIR`, or `../deps-src/mbedtls-3.6.8`) |
| `tests/smb` | `ps5_smb.cpp` with libsmb2 and `smb/ps5_smb_compat.c`, against a real Samba started on port 445, ASan and UBSan (101 checks) | after PSSwanStation's; browsing, reads of every shape streamed and in memory, the cards' `.part`/`.old` replace and a refused rename putting the old card back, `usableName`, the account changed with a file open; the share's part needs smbd and root or password-less sudo, else NOT RUN (32 checks without it); libsmb2 from `LIBSMB2_DIR` or `../libsmb2` |
| `tests/driver` | how far the graphics driver says the GPU is (`radv_ps5_queue_poll`, cut out of `../PS5_Mesa`'s branch) while another thread submits | Cemu-PS5's test; fails on the driver of v1.4.6 and before; NOT RUN without the branch |
| `tests/payloads` | the startup code of `sandbox-elevator.elf` and `notify-relay.elf` with 30 firmware versions, 1.00 to 14.42 | Cemu-PS5's test; with v1.4.6's startup code it fails for 14.20, 14.22, 14.23, 14.40 and 14.42; NOT RUN without the payload SDK and its source |
| `tests/crash` | the crash report (`ps5_diag.cpp`'s handler, the console's calls stubbed), UBSan (84 checks) | after PSSwanStation's; 8 threads faulting at once (five times) leave one report naming its thread; faults inside the handler end the title at once; a fault inside malloc; the log kept in memory; an uncaught exception; a report stuck or slow (other crashing threads wait while it writes, end the title when it stops); any allocation after a fault fails the test |
| `tests/sinden` | the Sinden Lightgun's tracker (`ps5_sinden_track.cpp`) on camera frames drawn with a known aim: a television, its border, a room, a camera with blur, noise, distortion and JPEG; the quick run under ASan and UBSan, then optimised | PSSwanStation's test; fails on numbers worse than its limits; `run.sh <work> full` measures every condition (about two minutes, the table in `sinden-lightgun.md`) |
| `tests/sinden-usb` | the Sinden Lightgun's USB: the decoders (`ps5_sinden_usb.cpp`), `ps5_sinden.cpp` itself against a stand-in libSceUsbd with a simulated gun (ASan and UBSan, then TSan), the MJPEG decoder (`ps5_sinden_mjpeg.cpp`) with FFmpeg built for the PC (150 checks) | PSSwanStation's test; the gun's node held while it runs (`ownsNode`); the MJPEG part needs FFmpeg's source (`FFMPEG_DIR`, or `../deps-src/ffmpeg-n9.1`) and the PC's ffmpeg, else NOT RUN |
| `tests/sinden-aim` | the Sinden Lightgun's aim (`ps5_sinden_map.h`): the border's thickness and the picture made smaller for it, the tracker's aim in the game's 640 x 480 (4:3 and widescreen, off the picture), the buttons as codes (the trigger off the picture a reload; on the Atomiswave the trigger off the picture), the crosshair moved into the picture, HDR's border level, and a drawn screen with the border seen by a drawn camera through the tracker back to the place aimed at; ASan and UBSan, then optimised (51 checks) | PSSwanStation's test runs a guest program; Flycast's guns read `mo_x_abs` directly, so the arithmetic that sets them is checked instead |

Run them with CI's compilers before a release (`CXX=g++` and `CXX=clang++`).

## Checked on the build machine before v1.3.9

The README listed these until v1.3.8. Their harnesses were made in earlier sessions and are not in
the repository; only the two tests above are.

On the build machine, without a console:

- The title links against RADV and is converted and fake-signed by
  PS5_Vulkan's host tool, which checks every import against the console's
  modules.
- The interface is the real code, rendered on a PC with test data (the
  screenshots).
- The network code (`shell/ps5/ps5_smb.cpp` with libsmb2) against a Samba
  server on the build machine: listing, streamed reads and reads from memory
  compared byte for byte with the files, a second open sharing the image in
  memory, cancel half way, a server paused for six seconds in the middle of a
  load (the wait is shown, the load completes), a dead address (fails in five
  seconds) and a wrong share name.
- The updater's own steps (`shell/ps5/ps5_update.cpp`), with the project's
  real releases: the list GitHub gives is read and its highest version
  taken; v1.0.1's ZIP gives the SHA-256 its release names; unpacked, every
  file is the ZIP's, byte for byte; put over a copy of v1.0.0 with a user's
  files in it, the new files are in place, the old ones in `update/old/`
  and the user's untouched; with a move refused half way, at `eboot.bin` or
  earlier, the folder ends byte for byte as it was; a ZIP with settings,
  games or paths outside the folder in it has them left out; a cut-off or
  damaged ZIP is refused. What needs a console is not covered: the download
  itself, and the moves in the title's real folder.
- The text that goes to and comes from the console's keyboard
  (`shell/ps5/ps5_ime.cpp`), against a stand-in for the dialog: the
  parameter block's layout, text with accents and non-Latin characters both
  ways, a cancelled entry, a value longer than the field.
- The home-screen sound: the same file comes out of its generator every
  time, and the loop's last sample runs into its first.
- The link's import check, new in v1.1.0: it stopped a build of this
  version that called a function no module a title loads has.
- The memory card code (`shell/ps5/ps5_vmu.cpp`), on card images made for
  the purpose: listing, copying, deleting, exporting and importing saves,
  damaged and unformatted cards, a card that changed between listing and
  acting, the backup made before a card's first change.
- Rewind's store of snapshots (`shell/ps5/ps5_rewind.cpp`), under the
  compiler's thread and memory checkers: taking, dropping, listing and
  reading back snapshots from several threads, its memory limit, and when a
  snapshot may be taken, against the emulator's own scheduler code. Not
  covered: a real game going back.
- The software renderer (`core/rend/soft/`), in a harness of its own with
  made-up frames, under the same checkers. Not covered: a real game's frames,
  and its speed on the console.
- The Scanlines and CRT shader compiles with the compiler the title uses for
  its shaders, and was drawn on a PC from test pictures.
- Cheats from GameHacking.org (`shell/ps5/ps5_gamehacking_logic.h`): made-up pages in the site's
  shapes (the list's headings and links with their numbers of codes, a game found by its name with
  TOSEC versions and regions, a game page's codes with their devices and groups, the file names
  of its export form, Cloudflare's pages); which page is the disc's (its header's version,
  regions, product number and year against a page's: taken, told apart, or a choice); the check
  of a cheat file before it replaces one (a cut file, a page); what is remembered per disc; a
  changed or foreign file of the same name never replaced. Under ASan and UBSan; also read once
  against pages of the site saved by the owner (a letter of the Dreamcast list and a game page),
  not kept. Flycast's own reading of the codes and its cheat files is its own test
  (`tests/src/CheatManagerTest.cpp`); a code of the saved page was also put through it once and
  the file loaded back, not kept. Not covered: the site's answers to a console, the work file
  and renames on the console's file system.
- Frame generation (`shell/ps5/ps5_framegen.cpp`), the file itself in a
  test of its own, on a software Vulkan driver with the validation layer
  on, which had nothing to say. Test pictures with the true in-between
  picture known: a pan with something crossing it and a score that stands
  still (the made picture is 32 dB from the true one, where a plain mix of
  the two frames is 18.5 dB and build 45's was 27), a turn with a zoom, a
  fast turn behind something held still in front, a ground rushing at the
  camera, a run of six frames, three cuts to another scene (all of the made
  picture is the new scene), Light and Full with two, three and four
  presents, and two picture shapes. The still guard (build 121), in a test
  of its own on llvmpipe with the validation layer (nothing to say): a
  still picture with dither changing every frame is 48.9 dB from the two
  mixed in place, 47.6 without; a thin bar at 12 px a frame, a ball, a box
  crossing a still ground and pans of 1, 2 and 8 px are as before (a guard
  without its two-pixel limit loses the thin bar: 28.0 dB from the true
  picture, 30.5 with it). Not covered: a real game's pictures,
  and what it costs the console.


