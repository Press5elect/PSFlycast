# What has run on a console

The console test record of every version, as the README's Status had it up to v1.3.8, newest
first. Each later version adds its own paragraph at the top. Say plainly what was not run.

## v1.4.9

Test build 149 has not run on a console yet. The white dots were reported from a console (v1.4.4 to v1.4.8;
v1.4.3 has none). The game's own shaders, compiled by the title's driver source for a PC card of the
console's generation, compute the depth in one way in v1.4.3, in two in v1.4.8 (with Scale Vertex Position on
or off) and in one again in build 149. Those two ways put by hand into a PC build draw the same dots. On the PC's
software renderer, which never had them, the pictures of four games are unchanged.

## v1.4.8

Build 148, the release, is test build 147 with its version number and documents changed.

Test build 147 was tested on a console by Press5elect (29 December) and reported working as a whole. Its
log: a game at 99% of full speed with SSAA Ultra (6400x4800) and Edge-keeping, the GPU at 70%, Edge-keeping 0.1
to 0.8 ms a frame, and Game options set on a game's page in use when it started. Real-ESRGAN was tried too,
without figures. In a scroll through 240 covers on a PC, the longest the
drawing thread waited for them went from about 100 ms to 3 ms.

Test build 146 was run on a console by Press5elect, who reported on its settings and a slow Grid; no
measurements. Its Anti-aliasing row was checked on a PC, but MSAA 2x
only compiled: the PC's Vulkan driver has 4x alone.

Test build 145 was run on a console by Press5elect, who reported on its settings; no measurements. Its texture upscaling was compared on a PC (the software
Vulkan renderer) on 70 textures from seven games, made smaller, upscaled and held against the
originals: of eight filters Edge-keeping was closest at 4x, and Real-ESRGAN the sharpest with the best
edges. In a game with photographic backgrounds and one with 3D scenes the pictures were looked at, and
the first was run through the Vulkan validation layer. On that PC it takes 0.05 to 0.25 ms of the processor
a picture in four games. What it costs the console's GPU is not known; OGBox runs it there at 2 ms a frame.

Of test build 143 nothing was reported from a console. Its picture was measured on a PC (the software Vulkan
renderer, seven games' 3D, against the same moment drawn at 8640 lines): on a 4K screen 9x and then 6x are
closest, then 4.5x with MSAA 4x and SMAA. In four of the games every size from 4.5x to 10x was also brought
down to 1080, 1440 and 2160 lines: with Lanczos each size is closer than the one below it on all three.
Output resolution at 1440p and 1080p has only been compiled. MSAA was run through the Vulkan validation layer, also while being
switched on and off in a game: no message that drawing without it does not give too. What MSAA and the
presets cost on the console's GPU is not known.

Of build 141 nothing was reported from a console. Its skipping of loops that only wait was tested on a PC with
14 games: the pictures at the same moments are the same as before in 12 of them; the other two differ
by a random choice and by a fraction of a second of loading.

## v1.4.7

The test build 138 ran on a console (28 December): a game at 100% of full speed over 609 seconds of
play, 59 pictures a second from the game, with the per-pixel renderer at 1920 lines for most of it, on a
119.88 Hz HDR10 output, streamed from a network share; the driver's submission thread started, and the
USB drives' helper with its new startup code did its work (no drive was connected). A Windows CE game ran
at 100% over 45 seconds, but the owner reported that its level disappears after a few seconds of play:
the two clocks corrected in build 139, which was found and tested on a PC (the same walks through the
level, broken before and whole after). Build 140, the release, was tested on a console and reported
working as a whole, without figures. Not reported one by one: the two
helper programs on firmware 14.20 to 14.42, trophy notifications, a share that encrypts, and the arcade
buttons 9 to 14.

## v1.4.6

Test builds 132 to 136 were handed out. From the owner's reports and logs (25 December 2026):

- Build 133 ran a Windows CE game that rewrites large textures at full speed at 400 MHz with 6x
  texture upscaling, "Upscale textures up to" at 256.
- Build 135 ran the same game at 100%, but with "Upscale textures up to" at 512 or 1024 its slowest
  ten seconds were 87%. It also ran the Windows CE game that froze, at 100% over 121 seconds, with
  its code corrected at both starts.
- Build 136 ran the first game at 100% over 86 seconds (slowest ten seconds 99%), 1024 set for part
  of it, with the per-pixel renderer at 2160 lines, SMAA and full frame generation; and another game
  at 100% over 177 seconds. The output was 3840 x 2160 at 119.88 Hz with HDR10 framebuffers; the
  console refused the variable refresh rate. Network shares, game videos and the RetroAchievements
  login worked.

Not recorded as tried: the exact steps that froze the game of build 135, 1024 at 200 MHz, the
processor, sound, video and disc drive fixes one by one, and the rewind's pictures (rewind was off).
The release is build 137, the same code as build 136.

## v1.4.5

Test builds 123 to 130 were handed out. The owner's reports on them show the GameHacking.org
download working on a console (and found its cheats missing from a game's details, fixed in 128);
nothing else was recorded as tried, so these still count as not run: the typed Action Replay and
GameShark codes, the Cheats pages' new rows, Game options on the game's page, the faster library,
libsmb2 of 14 December, Flycast of 13 December and the texture DMA change. The release is build 131,
the same code as build 130.

## v1.4.4

v1.4.4's test build 121 ran on a console (13 December 2026), confirmed by the owner as working.
Which of its new parts were tried was not recorded, so they still count as not run: the Sinden
Lightgun (never used with a gun), going back to the build before, the trophy notifications, the
release gate, a game started from a USB disc drive, the new driver's HDR10, 119.88 Hz and VRR, and
frame generation's still guard. Builds 118 to 120 were not run. The release is build 122, the same
code as build 121.

## v1.4.0 to v1.4.3

v1.4.0 ran on a console: its new Settings, and a game's own options, which crashed on leaving
them (fixed in v1.4.1). v1.4.2 ran on a console and crashed at the start of a second game; it was
taken off GitHub, and v1.4.3 carries its changes with the fix. v1.4.3's test build 116 ran on a
console (30 November 2026), confirmed by the owner as working as it should, What's new and the
update screen with every newer version's notes among it. The release is build 117, the same code
as build 116. Not run: the Flycast update's full MMU on demand, extended storage and the driver's
memory fix; the new cover matching.

## v1.3.9

Test builds 100 to 102 ran on a console (15 November 2026): the library, a game streamed from an
SMB share at 4.5x with FSR, CAS and the looks, HDR10 output (the framebuffers retyped), SMAA at
2880 x 2160 at full speed, and the memory card sync with the share at start and after the game
(no card changed, so nothing was copied). Build 101's log found the picture drawn out of shape
with FSR at 4.5x (the bars' pipeline left bound); build 102 fixed it, confirmed by the owner. Not
run: PlayStation Move, SSAA's down-sampling (no internal resolution above the screen's was
tried), the HDR brightness screen, the memory card sync copying a card, Kept in memory logs, the
quick menu order, Circle confirms, deleting a save state. The release is build 103, the same code
as build 102.

## v1.3.5 to v1.3.8

Not run on a console (builds 94 to 97); their changes are in v1.3.9, which was.

## Up to v1.3.4

A test build of v1.3.4 (build 91, the same changes as v1.3.4 but for
the widescreen game patches' default) ran games on a console, with Mesa 27's
driver; its changes, in v1.3.4's notes (the changelog), have not been checked
one by one. v1.3.1 and v1.3.2 are listed in v1.3.2's and
v1.3.1's.

On the test builds that led to v1.3.0 (builds 65 to 78), on a 3840x2160
display at 119.88 Hz: the microphone was used in a game that listens, for 15
minutes at 99.9% of full speed: the DualSense's microphone opened, the game
read it at 11,025 Hz, and the game answered it; the quick menu's Controls with
the controller's picture ran without a fault after build 77; the right stick
moved the Dreamcast's mouse in a game that reads one (its speed was tuned over
builds 67 to 71); and with USB drives on, PSFlyCast's own TLS started with the
console's certificates (211 of them). Not run on a console yet: a request
through that TLS (an update check or an achievements sign-in with USB drives
on), the keyboard side of the profiles, the custom profiles, the controller
with a second stick, turning with the right stick, and the texture dump.

On the test builds that led to v1.2.0 (builds 55 to 63): games from a network
share played at 98% to 100% of full speed (a game for 244 s, 100%); the
library's video was found on the share and played; the memory cards were
copied to the share when a game ended (20 copied); and the slowness of Windows
CE games was gone.

Played on a PS5 over the builds that led to v1.0.2: Dreamcast games from the
internal folder and from a network share, with a real BIOS; save states made
by v1.0.0; cover downloads; the quick menu and the per-game options; games on
several discs, grouped and swapped from the quick menu; the library; the
mark made of one spiral line, with the start-up animations and their sound;
PSFlyCast updating itself from a release, whose files replaced the ones in
the title's folder; 119.88 Hz output on a display that takes it, and
60 frames a second on one that shows fewer than its mode says; the three
frame pacing choices; internal resolution above 6x and the texture options;
FSR 1 upscaling; per-pixel transparency with 32 to 128 layers, with its HUD
and menus at 3x and 4x; object draw distance, with which objects appeared
from further away. And on v1.0.2 itself: leaving PSFlyCast from the library;
searching the library on the console's keyboard, and the keyboard for the
netplay address and the name online; the menu sounds and the sound on the
console's home screen; aiming a light gun with the touch pad and by turning
the controller; the light bar in the player's colour. And on v1.1.0, in
its build 42 (build 44, the candidate, differs from it by what
v1.1.0's notes lists under "In the candidate"): the title as built on PS5_VulkanTemplate's stack starts,
lists the library and runs games as v1.0.2 did, with the saves and settings
v1.0.2 left; the memory card manager; favourites, hidden games and time
played; Change cover; the Scanlines and CRT picture filters; the software
renderer; a USB keyboard and mouse as the Dreamcast's; the left stick as
the joystick in arcade games. No frame rates or audio were measured. On the
first candidate (build 44): v1.0.2 found it, installed it and restarted into
it when asked. And on a test build made between the two candidates
(build 45), on a 3840x2160 display at 119.88 Hz: the title starts and plays
the new start-up sound; frame generation as that build had it, with which
three games played for two to seven minutes each ran at 99% to 100% of full
speed - two that draw about 30 pictures a second, with 76 to 81 more a
second made in between, and one that draws 60, with 60 made; and the speed
readout those numbers are from. And on the second candidate (build 46),
which the release (build 47) differs from in its name and number only: the
start-up animations start as they should; Per-pixel layers; and frame
generation as the release has it, with which fast games smear little
enough to be acceptable and the delay it adds is not noticeable. No speed
was written down on build 46.

New in v1.1.0 and not confirmed on a console: RetroAchievements; rewind;
fast forward; the memory card's screen in a corner of the picture, and
Stretch to fill; 120 Hz output with USB drives on; and what the first
candidate adds to build 42. v1.1.0's notes says what each
is.

From v1.0.2 and still not confirmed on a console: the Dreamcast's language
set from the console's; and variable refresh rate, which is off until it is
turned on.

In earlier builds and still not confirmed on a console: a second, third and
fourth player joining while the title runs; names looked up for the games'
own online modes and for network shares; Settings > Online, with Flycast's
netplay; per-pixel transparency above 4x; USB drives; the skins and
transitions; the letter jump; the Controls page; Restart game and the CPU
clock. With per-triangle
sorting a game can show surfaces flickering in and out; per-pixel draws them
right.

