# Open work

What is unfinished, untested, or decided. Update it when something is done or learned; delete
what no longer applies.

## Not run on a console

Builds 94 to 101 (v1.3.5 to v1.3.9) have not been run on a console. What each needs checking:

| Build | What to look at |
| --- | --- |
| 94, v1.3.5 | threads on cores of their own; the variable refresh lookup |
| 95, v1.3.6 | the elevation helper's counted root references (protocol 2); the boot log ring; finding servers |
| 96, v1.3.7 | 4 MiB network buffers (a share's speed); driver patches 0003 and 0004; payload SDK `e105cf6` |
| 97, v1.3.8 | the log settings; fewer writes (library file, pipeline cache, states, configs) |
| 149, v1.4.9 test build | no white dots on walls and ceilings in games with light maps (Windows CE ones above all), Per-pixel and Per-triangle; shadows and the other games as before |
| 147, v1.4.8 (reported working as a whole) | in detail: the Library's Grid scrolled from end to end with every cover there: no stutter, none missing for long, and again while covers download; Game options from a game's page: a change is there when the game starts, and in the quick menu's Game options; settings pinned before build 146 |
| 146, v1.4.8 test build | Anti-aliasing: MSAA 2x (the log says `MSAA 2x`; no PC driver here has it), choosing MSAA with Per-pixel sorting switches to Per-triangle and back, each SSAA choice, a game's own; what each costs the GPU |
| 145 to 148, v1.4.8 | Texture upscaling, Edge-keeping and Real-ESRGAN: the log's `textures:` lines (how many upscaled and redrawn, none failed, the memory, the GPU time a frame; `ready in`: 0.2 s on a PC, from the second start on less with the pipeline cache), the speed and the GPU figure beside Off, no hitch when a level loads, switching it in a game; at 4K with SSAA too |
| 143, v1.4.8 test build | Output resolution at 1440p and 1080p: the picture fills the screen (the log's `display:` line), 120 Hz, VRR and HDR are as at 4K, and a preset follows it. The picture and the GPU figure at each Supersampling preset, and at the screen's own size with MSAA 4x (Per-triangle; the log's `MSAA 4x`) and SMAA; that a saved FSR 1, Bilinear or CAS shows as its new name. MSAA has run on a PC's software renderer only |
| 141, v1.4.8 test build | the CPU figure of the frame rate line in Windows CE games, against build 140 at the same place and the same SH4 clock (the log's `busy:` lines); that nothing stops or runs at a wrong speed: `core/hw/sh4/dyna/waitloop.cpp` skips the rounds of loops that change nothing, `idle.h` the idle loop of the Windows CE kernel |
| 140, v1.4.7 (reported working as a whole) | on firmware 14.20 to 14.42, `usb: sandbox elevation granted` and a trophy notification. PSFlyCast asks for no fixed address, so the random ones of firmware 14 should not matter; no log from there yet. An arcade twin-stick game with a ninth button: Triangle is it, in a new layout and in one saved before |
| 137, v1.4.6 | the release: build 136's code, the version and its notes |
| 136 | the speed of the game of build 134's row at 6x with "Upscale textures up to" at 1024, at 400 and at 200 MHz, and its picture (only the changed rows of a rewritten texture are upscaled and uploaded; three threads for a whole one). The owner's log: 100% over 86 s, slowest ten seconds 99%, with 1024 set part of the way; the SH4 clock and the upscaling factor are not in the log |
| 135 | the Windows CE game that froze (T41901N): start a new game, press START during the level's intro, start a new game again: the intro plays, and A still skips it. The owner's log has the correction applied at both starts and 100% of full speed; the steps are to be confirmed |
| 134 | texture upscaling at 6x with "Upscale textures up to" at 512 and 1024 in a game that rewrites 1024x256 textures: a texture with the same picture isn't upscaled again. At 256 x 256 build 133 runs it at full speed at 400 MHz (the owner's test). Build 135 ran it at 87 to 93% at 512 and at 1024 (the same textures: 1024x256 is 512x512 pixels) with 2160 lines and frame generation; after it only the changed rows are upscaled, to be measured |
| 133 | the speed of a Windows CE game that rewrites large textures, at 200 and at 400 MHz (their pages protected and released together); memory accesses in the compiled blocks, which are rewritten when they fault; Flycast of 25 December: the touch pad and OPTIONS open and close the menu after the pads are read, and the rewind's pictures are taken before a frame |
| 132 | Windows CE games at 200 and at 400 MHz: the speed, and that they do not stop (the memory timing is Flycast's again; blocks found through the MMU's page table; a 32 MB code cache, which `ps5_exec_allocate` has to find near the title); blocks linked without the main loop; code compiled per floating-point mode; Flycast of 22 December; the driver at `3b4757e8c1e9`; the payload SDK at `88d6e41`; a guest's share with libsmb2's `SMB2_SEC_NONE`; a game video with FFmpeg 9.1 |
| 131 | v1.4.5: build 130's code, the version and its notes |
| 130 | Action Replay / GameShark codes typed in: normalCode (cheat_rows), a list per game in data/cheats/<id>.codes made into a .cht by addGameSharkCheat and appended after any load (CheatManager::appendCheatFile, USE_PS5); listed in details |
| 129 | the front end's names, hints and rows made one (Game options, Details, the Cheats pages); details' Game options with the controller's options, descriptions, L2/R2 and Cross twice for all back; fit() in one pass (Crux2); texture DMA pages released before the copy (Deadcast 9cda9c4) |
| 128 | a game's details list downloaded cheats (Flycast's own INI reader); the ID read by a download kept in data/game-ids.txt; T0000 discs without an ID; the download's key kept per game path (<FNV-1a>.key); an update of the chosen file keeps the cheats on |
| 127 | cheats downloaded from a game's details, also before it has run (the header read from the disc file, the codes made in a CheatManager of the download's own); hardcore achievements always off; the library faster when a game is chosen (a game video closed without waiting, the cheat files ranked once, a picture that cannot be read retried after 5 s, Home's state folders every 2 s) |
| 126 | GameHacking.org fixes from a review: a code named with "<" no longer throws the download away; "Ja" (a language) not read as Japan; a file that cannot be read kept; a page with no codes offers the others; another game's choice, unusable codes and note no longer shown; the cover backdrop's fade waits for the cover |
| 125 | changing VSync no longer closes the title (the backdrop, game video and memory-card icons asked for by name each frame); the Cheats page: a code of several parts one switch, names in order, the codes that are not cheats on one row; libsmb2 `6923153` |
| 124 | cheats from GameHacking.org reworked: the page checked against the disc's header (`cheats: gamehacking.org: game ...` lines with what agreed or told it apart), the choice rows, Update, a changed file kept as "(2)", the codes that are not cheats listed |
| 123 | cheats from GameHacking.org (the Cheats page's Download row: `cheats: gamehacking.org:` lines; whether the site's Cloudflare lets the console in; the next build adds the check against the disc's header, the choice, Update and the kept file); Flycast of 13 December (the sound processor's recompiler: a reverse subtraction's carry) |
| 122, v1.4.4 | the release: build 121's code, the version 1.4.4 |
| 121 | frame generation's still guard (PSFlyCast's own way: dither and fine texture that stand still) |
| 120 | the Sinden Lightgun (`sinden:` lines; [sinden-lightgun.md](sinden-lightgun.md)); Flycast of 12 December (Scale vertex position; Atomiswave loading); the second and third bug hunts' fixes: a USB disc game's start (`disc:` lines), going back on a nearly full drive, the release gate with the touch pad, the notification relay's answer (`notify:` lines), the crash report when a report is slow |
| 119 | the new driver (c9a9259: 119.88 Hz and VRR, HDR10, the shader cache rebuilt, memory at high internal resolutions; the `presenter: acquire:` lines); the libraries (an SMB share connecting with libsmb2's new random source; covers and updates over mbedTLS 3.6.8; a cover video with FFmpeg n9.0.3); the release gate; going back to the build before; the trophy notifications; the `settings:` and `heap after the game` lines |
| 118 | the bug hunt's fixes: an update's install (each file replaced in one step, the marker with the build it came from: only seen on the PC); the disc swap from the quick menu with a share; the border and SSAA image sets per swapchain image; a pad reconnected; the crash report when several threads crash; the share's account changed while a game streams |
| 98 to 100, v1.3.9 | Flycast `63e7d91`; SDK v0.45's binaries (untested from the fork on any console) and the `heap: trimmed` lines; driver patches 0005 to 0007; HDR (`hdr:` lines, the test screen); the card sync (`cards:` lines; a share's clock against the console's); deleting a state; the menus' vibration and Circle confirms; the quick menu's arrangement; 4.5x; the boot log kept in memory; the crash report's `thread:` line; build 100: Down-sampling (Soft, Sharp) and SMAA (`aa:` lines) |

## The Sinden Lightgun: never run on a console with a gun

From PSSwanStation (`ps5_sinden*`; [sinden-lightgun.md](sinden-lightgun.md)), where it has not run
with a gun either. Checked on the PC only: `tests/sinden-usb` (the decoders, the console code
against a simulated gun, the MJPEG decoder), `tests/sinden` (the tracker on drawn frames),
`tests/sinden-aim` (the border's room, the aim into the game's 640 x 480, the buttons, a drawn
screen read back), the title links. Settings > Controls > Sinden Lightgun (off by default, from the
next start), or `data/sinden.txt` for a test of the USB alone. On the console, the `sinden:` lines say: whether libSceUsbd loads (`libSceUsbd: found: ...`) and
its transfer layout is found, or the ugen nodes are used; the gun's descriptors (`find:`); the
serial port's answers (`serial: 101 (firmware): ...`); a `buttons:` line for each press; the
camera's choice, `the first picture`, and `camera: N pictures a second over 5.0 s`, or `camera: no
picture in 5 s ...` with its counts. With the USB disc drive on too: no `usb drive:` line about
the gun's node while the gun's thread has it.
Then, in a light-gun game: the white border round a smaller picture; `sinden: aim: the gun is a
device on port A`; `aim: the tracker made for a picture ...`; `aim: the screen found first at picture
N ...`; every ten seconds `sinden: aim: N pictures in 10 s, the screen found in M ...` (the border's
level above about 230 is a camera whose exposure is too high); shots where the gun points, a reload
off the screen. Not known yet: whether the console gives a title the camera's isochronous transfers
at all; how good the tracker is with a real camera; whether the first button layout suits Sinden's
defaults (the `buttons:` lines say what each press sends); the white border's look with HDR (now
cleared to HDR's white level, not its peak). After the review fixes, also to try: Player 2 chosen
after Player 1 (`aim: the gun is a device on port B`); an Atomiswave light-gun game, shots off the
screen and the pump reloading there; the crosshair on the gun's aim inside the border; a game with a
picture shift of its own (`picture: ... shift` in the boot log not 0) hitting where it aims; a USB
keyboard or mouse plugged in beside the gun (`usb: a Sinden Lightgun is plugged in: ...`, and they are
not read meanwhile); the USB disc drive and the gun together (`ugen: ...: the USB disc drive's reader
has a mass storage device there: left alone`). Not done: telling the gun's own HID reports in
libSceMouse/libSceKeyboard apart from a real keyboard's or mouse's (their reports carry no device);
a drive plugged in before the disc drive's reader first looks can still be opened once by the gun's
scan; `ownedCamera` (a camera that is a device of its own) is in the numbers of the way that found it.

## RetroAchievements' unlocks as the console's trophy notifications: untested on the console

From PSSwanStation 6016b73 and Crux2 (`ps5_notify.*`, `shell/ps5/notify-relay`). Checked on the PC
only: the JSON (it parses; the PSSwanStation layout), the relay built with the payload SDK, its
section-table end and its room filled in; the changed files compile with the title's flags. Not
linked or run here. On the console: the boot log's `notify: ... loaded` and then `notify: unlocks as
the console's notifications, through libSceNotification` or `... through the payload loader
(notify-relay.elf)`; the notification with the badge, the points and the trophy sound at an unlock;
the "Completed" one; Flycast's own notice with Use System Trophy Notifications off, and after
`notify: no notification reached the console` (no libSceNotification and no payload loader). The
platinum sound (mastery) needs hardcore mode, which PSFlyCast does not offer. Since the bug hunt
after build 119: each way is given up after three failures in a row, not one; the relay writes
`notify-relay: ok` or `notify-relay: failed 0x<code>` to its stdout, which elfldr is taken to hand
back over the connection as it does the elevation helper's (not yet seen for the relay): look for
`notify: the relay ran; sceNotificationSend answered it 0x...` or, if the line never comes,
`notify: the relay said nothing of how it went` (then a refusal is still counted as sent).

## Covers (v1.4.0): the loose match, archives, TheGamesDB by ID, the lapse, untested on the console

`ps5_covers_match.cpp` (PC tests: `tests/covers`) matches a file to the libretro collection's list
(`covers/.boxart-index.txt`, the server's listing, read again after two weeks) when no name is
there exactly; on the real list of November 2026, 1,329 of its 1,332 names, stripped of case,
punctuation and region, found their own game and none another. Archives holding a disc are asked
for as discs; TheGamesDB's name search picks by the disc's product ID, then the exact title, then
its first result (`core/ui/boxart/gamesdb.cpp`, `USE_PS5`); `not-found-2.txt` lines carry their
time and lapse after 30 days. To check on the console: the boot log's `covers:` lines (a list read,
`matched loosely as`), a game in a .zip getting a cover, "Change cover" on a loosely matched game.

## The new interface (v1.4.0): one look on every screen, untested on the console beyond the Settings

`shell/ps5/ui` draws the new screens and holds the kit every screen draws with (pictures on a PC:
`tests/ui/run.sh`). Connected on the console (`bigpicture_newui.inc`): the Settings for every game
and for the running game (each table setting bound to the row it replaces, by its old label; rows
the table does not name shown after their neighbours; a game's rows the table lacks go to Picture >
Game Patches or the area of their option); a game's page (`detailsPanel`, from `det`, with
`detailsInput` unchanged); the quick menu's panel and list (`quickMenu`'s logic unchanged; its pages
draw their lines with the kit); Home (its logic unchanged); the top bar, the hints, the dialogs'
card and the glyphs restyled in place. The skin's palette, accent, backdrop, high contrast, UI
Scaling and "Circle confirms" reach the kit (`refreshHost`).
To check on the console: every area at every level, Search, pins, the changed dots against a new
install, R3, L2 restart; "Game options" from the quick menu (the dots are its own values, R3, Square
twice); a game's page with each button (states, options, cheats, manage, a set's discs and Square);
the quick menu with each entry, Triangle arranging, each page; Home; UI Scaling at 70 and 130 %;
every skin and accent; Circle confirms. Not in the new look yet: the Library's shelves, grid and
list (restyled focus only), the loading and network-start screens, the classic Settings
(`classic_ui = 1`), Look For My Files (the old dialog opens).

## The interface revamp (build 104): nothing of it has been seen

Written without a console and without a picture of any screen ([interface-revamp.md](interface-revamp.md)).
What to look at first, in the order a person meets it:

- Start-up: Home as the first place (the game played last, "Right now" cards, played lately);
  Open on (Settings > Library) set to Library. A fresh `frontend.cfg` opens the Library on All.
- The top bar: three places and the filters under Library; L1 and R1 through Home, All, Console,
  USB (when on), Share, Disc (when on); the pill and the chips with Interface size 70 % and Text
  size at their ends; a screen with Reach::None (loading, in-game settings).
- The Library on All: games of every place once, discs sets, Square (also asks the share), the
  Share filter's scan; choosing a disc for a running game (no Home, no All surprises).
- Game Page from Home (focus has to arrive on the game: up to 8 frames are tried).
- Settings: the home, an area of one category (straight into its rows, Circle to the home), an
  area of two, Pinned (Triangle on a row; eight at most), Search (the console's keyboard), a
  setting changed from Search or Pinned (it must be the same setting), Restart now.
- Folders: Add Game Folder on a USB drive and on a share (the share's listing blocks nothing but
  shows "Looking..."); Look For My Files on a drive with a Flycast data folder; the BIOS, state,
  cheat and video folders; a covers folder (old covers stay in the old one); pulling the drive
  holding the save states out and starting a game (the question), and putting it back.
- Not checked anywhere: a share's listing time with a NAS asleep; a folder with thousands of
  entries (the browser caps a listing at 1000 names).

Found by the review and left as they are: a covers folder that is missing is not asked about
(covers are downloaded again into the default folder; nothing of the player's is hidden); a game
started from the command line (`--rom`) cannot be asked about a missing states folder (the
question is drawn by the library); whether listing a share from the folder browser's thread while
the network scanner runs is safe (each share's calls are under its own lock, not tried on a console).

Left out on purpose (see the revamp page): light skins, levels, a "Changed lately" card, the
game page and quick menu redesign, the memory cards' folder, a Flycast-words text file.

## PlayStation Move (v1.3.9, build 99)

Through Move Management (a separate payload; `ps5_pad.cpp`'s Move section, its client vendored in
`third_party/move_management`). Checked: the title builds and links (the sockets pass the import
check); Move Management's own producer-to-client test passes on the PC. Not checked: anything
with a real Move. On the console, look for the `move:` lines (the ports opened, a player's
controllers arriving and going quiet, the screen calibration read), then: the buttons and T in
Controls, the Navigation's stick, aiming in a light-gun game (direction: Motion aiming direction;
speed with and without Move Management's screen calibration), SELECT recentring, a DualSense on
the same port not aiming at the same time, and a controller turned off mid-game releasing its
buttons. Move Management's packet axes are taken as the DualSense's (yaw from the gyro's second
axis, pitch from its first); if the aim turns the wrong way, that is where to look. No rumble:
Move Management does not receive it yet (its PROTOCOL.md).

## Cheats from GameHacking.org (build 123 on): what it cannot do, and why

- **No export for the Dreamcast.** The site's own export (`/inc/sub.exportCodes.php`, which Crux2
  uses for PCSX2 files) has an empty list of formats on Dreamcast pages (`sysID` 2; seen on a page
  the owner saved, 14 December 2026): no RetroArch/Libretro `.cht` comes from the server. The codes
  are read off the page (and its groups, `/modules/game.php`) and Flycast makes the cheat file
  (`addGameSharkCheat`, `saveCheatFile`): the same RetroArch form as the libretro database's
  Dreamcast files, which Flycast's loader reads (structured fields, no `cheatN_code`). If the
  site adds a Dreamcast format, its exact value is to be read off the form, not guessed.
- **No CRC32 match.** Flycast computes no checksum of a disc, and which file of a dump the list's
  CRC32 is of is not written on the site (sizes of 690K, 2M, 21M on Redump-named rows, about 1133M
  on TOSEC-named ones). The disc's header (version, regions, product number, year) is compared
  instead.
- **No cookies kept between requests.** The title's HTTP client gives no answer headers; nothing
  that is asked needs a session (no export).
- **Cloudflare.** The site answered this project's build machine HTTP 403 (its check); whether it
  lets a console in is unknown until a console tries.

## Asked for, not done yet

- **NFS shares** (asked for v1.3.9, not started). The size of it: libnfs cross-built for the title
  (Crux2's and OGBox's pin is `7613236`, its 8.0.0 release and four fixes; OGBox's
  `ps5/tools/build-deps.sh` builds it), a backend like Crux2's and OGBox's
  `vfs/ps5_vfs_nfs.cpp` (about 1,050 lines), and `ps5_smb.cpp` made to serve both: it calls
  libsmb2 directly 71 times (listing, the streamed file, the in-memory image, `putFile`, the card
  sync's functions, finding servers), so the first step is a small file-access layer under those,
  tested against Samba as the README's verification did, before NFS goes in beside it. Then
  `nfs://` folders in `network.cfg` and in Settings > Library > Network, and libnfs's licence
  (LGPL-2.1) in `release/components.json`.
- **Debanding** (OGBox's): not asked for in the end; SSAA and SMAA are in (build after 99).
- **Lanczos 3, a Kaiser sinc and Mitchell-Netravali down-sampling, and SMAA Ultra**: made and measured for v1.4.8
  (seven games' 3D against 8640 lines), and left out. Lanczos 3 and Kaiser differ from Lanczos 2 by at most 7 of
  255 in all but one pixel in a thousand, and are less close; Mitchell lies within 10 of both Lanczos and the
  Gaussian; Ultra is as close as High.
- **FSR's picture zoomed about its middle** (Press5elect, 2026-11-15, the same as GitHub issue 4's
  "stretched"): with FSR the picture shows its middle, larger (about 1.12 across and 1.5 down at
  4x on a 4K screen), at every internal resolution; CAS shows it right. Not found yet. Checked: the
  title's EASU and RCAS shaders, composed as `ps5_fsr.cpp` composes them, with
  `ps5_fsr_constants.h`'s constants, stretch a 2560x1920 line pattern to 2880x2160 and draw it
  at x 480 on a 3840x2160 screen on lavapipe with every line within a pixel of where it belongs;
  the push-constant layouts match the shaders; the setting's values match the enum; nothing else
  in the title reads the setting. So what the console gives `upscale()` and `present()` (the
  picture's size, its image, the rectangle) is the next thing to see: the boot log's
  `fsr: W x H to W x H` line and its `settings:` lines from a run with FSR.
- **Covers three at a time** (OGBox's, asked for v1.3.9, left out): PSFlyCast's one HTTPS client
  (`ps5_covers.cpp`, `httpMutex`) shares its error code, its one-time setup and the switch to the
  title's own TLS across requests. Concurrent requests need those made per request first, and a
  console run to show they help.
- **An updater test**: `ps5_update.cpp` has a `PS5_UPDATE_TEST` hook and no harness.

## Known problems and ideas

- **Archive unpacking** (`ps5_archive.cpp`) keeps one unpacked game and wipes the cache for the
  next: alternating zip or 7z games rewrites a whole disc image each time. Offered: a size-capped
  cache of several games, or unpacking into memory. Not asked for yet.
- **Free up space** does not clean logs kept on a USB drive.
- **The homebrew catalog entry** for PSFlyCast is stale (v1.3.2, licence listed as GPL-2.0-only).
- **GitHub issue 4** ("A 4:3 aspect ratio at 4K is bad", performance at 4K): what the reporter
  sees is not known; v1.3.9 adds 4.5x (2160p). A reply asking for the version, the settings and
  the boot log is drafted, not posted.
- **HDR's layers between frames**: they are kept from being redrawn while the frame before still
  reads them by an execution barrier (fragment shader to colour output) before their render pass
  (`ps5_hdr.cpp` beginPicture). The swapchain's render pass, which they use, has no external
  dependency, so by the letter of Vulkan its layout transition from undefined does not chain onto
  that barrier; on RADV a barrier waits for the earlier fragment work, so it holds in practice. A
  render pass of their own with an external dependency would be exact; the pipelines are made
  with the swapchain's, so that is more than a one-line change.
- **HDR's overlays**: Flycast's quad overlays (the VMU screen, crosshairs) blend their alpha
  squared into the menus' layer, so their translucent edges are a little light in HDR.
- **Data on a USB drive** (OGBox's measured slowdown of a title's writes to internal storage after
  a few GB): only logs can go there yet.

- **A Windows CE game froze** when a new game was started after leaving a level during its intro
  (T41901N). The fault is the game's: the button that started the new game is handled on the first frame
  after loading as "skip the intro", with the old intro's name, and removes the new level's start-up
  script before it has run. Another emulator freezes at the same steps. `core/hw/sh4/dyna/gamefix.h`
  corrects the game's code when it is compiled (tested on a PC, not on a console, and not the
  interpreter, which still freezes).

## Decisions on record

- The driver follows PSSwanStation's series (from the build after 118): PS5 Mesa `f5610fe2709` (a freed
  buffer's memory kept until the GPU is done, and a failed allocation waits for the GPU and tries
  again, with no time limit) replaces Crux2's 0007 and the waiting half of 0024 (shell/ps5/mesa 0008
  before, which gave up after 2 s); 0024's other half, what the GPU is done with given back before
  a buffer is made, is kept (shell/ps5/mesa/0018). With no time limit, an allocation while the
  GPU is hung waits for good with no line in the log, where the old driver failed it after 2 s:
  a boot log that stops in the middle of a game with no crash report may be this.
- The one-way memory card backup became the two-way sync (v1.3.9), in the same share folder and
  behind the same setting (`MemoryCardBackup`).
- HDR is declared in `param.json` (attribute `0x20000000`): VideoOut refuses HDR10 buffers
  otherwise, and an HDR TV is then in HDR mode while PSFlyCast runs, setting on or off.
- The boot log's default stays every 15 s; Kept in memory is a choice.
- SIGTERM is the console ending the title (closed from the PS menu too): one line, not a crash.
