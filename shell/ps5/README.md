# PSFlyCast

![Important warning](screenshots/important-warning.png)

## PSFlyCast is a passion project, not a piracy project.

It exists so you can play the games you own on the console you own.

- **Piracy is not condoned.**
- **No games, BIOS files, console firmware or decryption keys are included, and they never will be.**
- **Use only legally obtained backups of games you own**, made yourself from your own discs.
- **Use only BIOS files dumped from hardware you own.**
- **Requests for, or links to, games, BIOS files, firmware or keys are not welcome** in this project's issues or discussions.

---

A Dreamcast, NAOMI, NAOMI 2 and Atomiswave emulator for a jailbroken PS5:
[Flycast](https://github.com/flyinghead/flycast) as a native app with its own
icon on the home screen, a controller-only interface in the style of Steam's
Big Picture mode, and the emulator's Vulkan renderer drawing through RADV from
[PS5_Vulkan](https://github.com/mihawk-99/PS5_Vulkan) /
[PS5_Mesa](https://github.com/mihawk-99/PS5_Mesa), linked into the app.

PSFlyCast is an unofficial port. It is not made or supported by Flycast's
developers: report its problems here, not to them.

**[The user manual](MANUAL.md)** says how to install it, add games and use
everything in it.

![The library](screenshots/01-library.png)

| | |
|---|---|
| ![Game details](screenshots/02-details.png) | ![The quick menu](screenshots/45-quick-menu-restart.png) |
| ![A start-up animation](screenshots/47-splash.png) | ![The Ember skin](screenshots/31-skin-ember.png) |
| ![Birds: the letters fly to the top bar](screenshots/48-splash-leaving.png) | ![Settings > Network](screenshots/50-settings-online.png) |
| ![Comet: a light writes the name](screenshots/98-splash-comet.png) | ![Sound line: the start-up sound winds up into the disc](screenshots/99-splash-sound-line.png) |
| ![The library searched from the console's keyboard](screenshots/62-search.png) | ![Leaving from the library](screenshots/61-quit.png) |
| ![The Favourites shelf](screenshots/70-favourites-shelf.png) | ![Game details > Manage](screenshots/71b-details-manage.png) |
| ![Change cover](screenshots/72-change-cover.png) | ![The memory card manager](screenshots/82b-cards-saves.png) |
| ![The quick menu's Rewind page](screenshots/95-quick-menu-rewind.png) | ![Settings > Achievements](screenshots/92c-settings-achievements-signed-in.png) |

## Status

Latest release: **v1.4.7** (build 140). It is built
on Flycast's `dev` branch, the one Flycast's nightly builds are made from.

v1.4.7 was tested on a console before it was published, and works. Measured with its test build 138: a game at 100% of full speed over ten minutes of play with
the graphics driver's new waiting and its new thread, and a Windows CE game at 100% over 45 seconds,
in which the level then disappeared; that is corrected in the release. Nothing of v1.4.7 was
reported from firmware 14.

v1.4.6's code (its test build 136) ran on a console: a Windows CE game that rewrites large textures
at 100% of full speed over 86 seconds of play with "Upscale textures up to" at 1024 for part of it
(build 135 fell to 87% there), and another game at 100% over 177 seconds, at 2160 lines, on a
119.88 Hz HDR10 output, streamed from a network share. Build 135 ran the Windows CE game that froze
at full speed with its code corrected; the steps that froze it were not reported as tried. Not
looked at one by one on a console: the processor, sound, video and disc drive fixes, and the
rewind's pictures.

v1.4.0 ran on a console: its new Settings, and a game's own options, which crashed (v1.4.1 fixes
the crash found in them: leaving them read what was already freed). v1.4.2's code ran on a console and
crashed at the start of a second game; v1.4.3 fixes the cause found (the recompiler's code moved
between games), and its test build (116) ran on a console as it should, What's new and the update
screen among it. Of v1.4.5's changes (its test builds 123 to 130), only the GameHacking.org
download was seen on a console (the owner's report on a test build); not run on a console yet: the
typed Action Replay and GameShark codes, the Cheats pages' new rows, Game options on the game's
page, the faster library, libsmb2's fixes, Flycast of 13 December and the texture DMA change.
v1.4.4's test build 121 ran on a console, confirmed by the owner as working; which
of its new parts were tried was not recorded, so these still count as not run: the Sinden
Lightgun (never used with a gun), going back to the build before, the trophy notifications, the
variable refresh rate (refused on the console tried), frame generation's still guard. Not run on a console yet
either: the Flycast update (the full MMU on
demand among it), extended storage and the driver's memory fix; v1.4.1's fixes and faster menus;
the one look on the other screens (Home, a game's page, the quick menu and its pages, the
dialogs, the bars); the new cover matching; and from v1.3.9 PlayStation Move, SSAA's
down-sampling, the HDR brightness screen, a memory card actually copied by the sync, Kept in
memory logs, Circle confirms and deleting a save state.
`classic_ui = 1` in `data/frontend.cfg` brings the Settings of v1.3.9 back.
What was run on a console, version by version, and what was not, is in
[docs/history/console-testing.md](https://github.com/Press5elect/PSFlycast/blob/main/shell/ps5/docs/history/console-testing.md).

> **No games, BIOS files or keys come with PSFlyCast, and none ever will.**
> Use only backups you made yourself of games you own, and BIOS files dumped
> from your own console. See `LEGAL.txt`.

If something fails, `flycast-boot.log` says where. Its first lines name the
build, as does Settings > About.

## New in v1.4.8

Added:

- **Anti-aliasing** (Settings > Picture, a game's too; off by default): one setting for all of it. SMAA; MSAA
  2x and 4x, new, which smooth 3D shapes as they are drawn and leave textures sharp, alone or with SMAA; and
  SSAA Performance, Balanced, Quality, Smooth and Ultra, which draw the game larger than your screen and
  bring it down with a filter. SSAA Quality draws twice the screen's lines: 9x on a 4K screen, 6x at 1440p.
- **Texture upscaling on the GPU** (Settings > Picture, a game's too; off by default): the game's textures
  are redrawn four times larger. Edge-keeping gives smooth, clean edges at little cost; Real-ESRGAN, a
  trained network, also redraws the detail, over the frames that follow. It is OGBox's, through RTE.
- **Output resolution** (Settings > Picture): 4K, 1440p or 1080p, for the screen you have. It was always
  4K, which the console shrinks for a smaller screen.
- **2.25x** Internal resolution, a 1080p screen's own size.

Changed:

- **Choices that made next to no difference to the picture are gone**, after measuring them on seven games' 3D
  against the same moment drawn at 8640 lines. Screen upscaling: FSR 1 is FSR 1 (soft) now, which is
  closer to the game, and CAS has one strength; Sharpening is NIS's. Down-sampling: Bilinear is Soft now, and Sharp is
  called Lanczos. A setting saved with one of these keeps working.
- **Fewer settings for the picture.** SMAA and Down-sampling are part of Anti-aliasing. xBRZ is a choice of Texture
  upscaling and has no size settings of its own. Upscaling is called Screen upscaling. What you had set is kept.
- **Game options on a game's page** open the same screen as the quick menu's, before the game has run too.
- **Lanczos down-sampling** reads every pixel it should above three times the screen's size.
- **Less processor use while a game waits.** Many games, Windows CE ones most of all, spend much of the
  console's time going round a loop until the next picture or the next key, and the emulator ran every
  round of it. It now goes straight to the next event when a round is seen to change nothing. On a PC
  the emulator's thread needs 25 to 78% less time in the six Windows CE games tried, and a third to
  three quarters less in three of the eight others; in games that don't wait like this it is as before.

Fixed:

- **The Library stuttered while scrolling** through covers, the Grid most of all: each cover was read and
  decoded while the screen waited for it. That is done beside the screen now, and the next rows' covers
  are ready before they show. Covers not seen for a while no longer stay in memory.
- **What the Settings say about a setting**: every choice is listed (Texture Upscaling said "4, Off to
  xBRZ"), and descriptions, when a change takes effect and which games it is for match what it does.
- **A game that moves its picture by a few pixels** was moved by too little above Native resolution, and
  a picture as large as the screen was blurred by half a pixel in doing so.

## New in v1.4.7

Added:

- **Arcade games' buttons 9 to 14**, for the games that have more than eight (a game's Controls).
- **CPU and GPU usage** beside the frame rate (Show FPS Counter), to see what limits a game: with
  the GPU near 100%, a lower internal resolution helps; with the CPU near 100%, it doesn't.

Changed:

- **What is shown over a game** has a new look and a size that can be read from the couch: the frame
  rate and speed, messages, RetroAchievements and the speedrun timer. It takes the same share of the
  screen at 1080, 1440 and 2160 lines and follows UI Scaling; it was drawn for a desktop's screen,
  about a third of that size at 2160 lines. The speed is green, orange or red, and stays while a
  message is shown. Error messages and netplay's windows grow with the screen too.
- **The graphics driver** hands pictures to the console from a thread of its own, so the renderer no
  longer stands still for it, and a wait for the graphics processor ends soon after it is done
  instead of up to a millisecond later (from Cemu-PS5 and OGBox).
- **Flycast** of 27 December: the inputs of two arcade games put right, and compiled code made again
  when a game turns the memory management unit on.
- **libsmb2** of 26 December: a share that encrypts uses less of the processor.

Fixed:

- **Windows CE games had two clocks** since v1.4.6, and now and then a wrong time between two
  frames. In one of them the player was thrown out of the level after a few steps, and only the sky
  was left.
- **The graphics driver could take the graphics processor for finished when it was not**, and then
  waited for nothing until PSFlyCast was closed: memory still being drawn from was written again
  (geometry that flickers or breaks up in Cemu-PS5, where it was found).
- **USB drives and trophy notifications on firmware 14.20 to 14.42**: their two helper programs
  ended before they started there.
- **Network shares**: memory was lost with every packet sent to a share that encrypts, and with
  some of the server's errors.
- **The speedrun timer** started when L3 and R3 were pressed together in play, and in a game without
  splits "Stop and reset" did not take it off the picture. They are held for a second now in such a
  game, and the timer goes when it is stopped.
- **RetroAchievements' challenges and leaderboards** of a closed game could be shown over the next one.

## New in v1.4.6

Changed:

- **Windows CE games** have more done for each picture: Flycast's own memory timing again (a third
  more pictures in one game tried on a PC), 33 to 40% less work for the emulator in the three games
  measured there, and compiled code kept in 32 MB instead of 10, so that it is compiled again less.
  Memory is accessed without a call (12 and 13% less work again in the two games measured at
  400 MHz).
- **Large textures a game rewrites all the time** are watched for changes with far fewer system
  calls: about 80 times fewer in one game on a PC. With texture upscaling, one rewritten with the
  same picture isn't upscaled again, and when a few rows change only those are upscaled and sent to
  the graphics processor. A whole texture is upscaled by three threads instead of one.
- **The recompiler** goes from one block of code to the next without its main loop, and pictures
  with many polygons of one texture take less work to record.
- **Flycast** of 25 December: texture uploads keep their memory between pictures, Naomi 2 games
  sort by strip, achievement sets with more than one part, a lost piece of network data sent again.
- **The graphics driver** has PS5_Mesa's fixes of 18 December (geometry shader faults; a shader that
  failed to load is not kept) and Mesa of 22 December. The first start of a game makes its shaders
  again.
- **The libraries**: FFmpeg 9.1, libsmb2 of 23 December, the payload SDK at `88d6e41`, the cheat
  files of 24 December.

Fixed:

- **Processor**: code used in two floating-point modes, 64-bit writes to some addresses,
  multiplications, shifts and divisions by some constants, timers one tick short, the order of
  interrupts of one level, the second store queue's area, the DMA interrupt.
- **Sound**: the effects processor's linear samples and 24-bit results, shifts and single-register
  loads of the sound processor, byte writes to its timers and interrupts.
- **Video**: 4:2:2 macroblocks were dropped, the current line was only right at some moments, a
  texture transfer could go on to the wrong place, and with framebuffer emulation the dithering made
  each layer brighter.
- **Disc drive**: play from the position a seek left, requests with unusual sizes, and reads of no
  sectors.
- **A Windows CE game froze on its loading picture** when a new game was started after leaving a
  level during its intro. The fault is the game's own; its code is corrected when it is compiled.

## New in v1.4.5

Added:

- **Cheats from GameHacking.org** (after Crux2's; Dreamcast discs): Download cheats from
  GameHacking.org on a game's Cheats page finds the game's page by its name, checks it against the
  disc's version, regions and product number (a choice when two fit), makes its Action Replay codes
  cheats and saves them as a cheat file chosen for the game; Update reads it again, and a file you
  changed is kept. The codes that are not cheats are counted on one row that lists them with why.
- **Your own Action Replay and GameShark codes**: Add an Action Replay or GameShark code on the
  quick menu's Cheats page takes a code typed on the console's keyboard (encrypted ones too) and a
  name. The codes are kept for the game and come after whichever cheat file it uses, so another file
  or an update from GameHacking.org keeps them; game details list them too.

Changed:

- **Cheats page**: the cheats are in name order (numbers by their value), and a code of several
  parts is one switch that turns all its parts on or off.
- **Cheats from GameHacking.org** can be downloaded from a game's details in the library too,
  before the game has run once; the details' Cheats page shows a code of several parts as one row.
- **libsmb2** is at `6923153` (14 December): a receive buffer is no longer freed twice when a
  reply needs more pieces than it keeps, and one skipped reply of a compound no longer drops the
  replies after it (their requests waited until they timed out).
- **Achievements**: hardcore mode is always off (it is not offered); save states, cheats and
  rewind stay at hand.
- **Library**: faster when a game is chosen: its video is closed without waiting, the cheat files
  are ranked once while the cheats folder is unchanged, and a picture that cannot be read is tried
  again after 5 seconds, not every frame.
- **Cheats**: an update of a game's chosen cheat file keeps the cheats that were on.
- **Game options** is one name everywhere (the game's page, the quick menu, its Settings screen).
  On the game's page they also list the controller's options, show the focused one's description,
  page with L2 and R2, and **All back to the Settings** asks for Cross twice.
- **Cheats pages** in game details and the quick menu have the same hints, rows and texts; game
  details list the codes that are not cheats and say how many cheats are on.
- **Home** names the game page Details, as the library does.
- **Interface**: texts are cut to their width in one pass (the same cut, about 3.5 times faster on
  a PC; after Crux2).
- **Texture DMA** releases the pages of the textures it overwrites at once, not by a fault each
  (after Deadcast).

Fixed:

- **Cheats downloaded from GameHacking.org** are listed on the game's Cheats page in its details
  (they could only be turned on in game), and still after the details are opened again for a game
  that has not run; the details list no cheat Flycast drops for its address.
- **Game details**: a disc with the generic product number T0000 asks to be started once before
  its own options and cheats are set (they were kept under an ID the game does not use).
- **Update cheats from GameHacking.org** is offered for a game on a network share after a download
  (it said Download, and searched the site again).
- **VSync** changed in the settings no longer closes the title: the cover backdrop, the game video
  and the memory cards' icons no longer draw pictures the change had deleted.
- **Flycast** of 13 December: the sound processor's recompiler sets the carry of a reverse
  subtraction as the hardware does (a sound driver could take the wrong path).

## New in v1.4.4

Added:

- **Go back to the build before** (the update screen, Triangle): the build an update replaced is
  kept, checked file by file, and put back the same safe way an update is installed.
- **Achievements as the console's trophy notifications**, with the badge, the points and the
  trophy sound (Settings > Achievements > Use System Trophy Notifications).
- **The Sinden Lightgun** (from PSSwanStation; untested with a gun): read over USB by the console
  itself, aimed from its camera's picture with a white border round the game, in the Dreamcast,
  NAOMI and Atomiswave light gun games (Settings > Controls > Sinden Lightgun; off by default).

Changed:

- **The graphics driver** is PSSwanStation's: PS5_Mesa main of 17 November with Crux2's driver
  patches, and Mesa main of 20 November with 20 later fixes (OGBox's); a failed allocation waits
  for the GPU without a time limit. The first games after the update compile their shaders again.
- **mbedTLS 3.6.8** (a security release), **FFmpeg n9.0.3** and **libsmb2** of 8 December.
- **Flycast** of 12 December: Native depth interpolation is now **Scale vertex position** (the same
  setting, still on by default; a game's own value kept), faster Atomiswave decryption, arcade
  sticks' triggers detected the same way every time.
- **Frame generation** (PSFlyCast's own way) mixes what did not move in place, after PSGopher's
  still guard in OGBox: dither and fine texture that stand still no longer shimmer.
- **The press that closes the menu** (Cross on Resume, OPTIONS, the touch pad) no longer reaches the
  game: a button held then counts only once it is pressed again.
- **The boot log** has the display's waits every 10 s of a game, the memory given back after each
  game, and every change to a setting (general or the game's own; passwords not shown).

Fixed:

- **An update stopped at the wrong moment** could leave the title without its program: each file
  is now replaced in one step, and the next start tells an interrupted update from a finished one
  by the build that installed it. A second update no longer deletes the files an earlier one could
  not put back.
- **Changing the network share's user or password** while a game streamed from it could crash it.
- **A share that did not answer in time** could have its memory card replaced by the console's;
  a card is now replaced through a copy put back if the share refuses.
- **A disc chosen in the quick menu** for a game on a share is waited for, with the loading screen,
  and its errors are shown.
- **The Cheats page** read past its list after another cheat file was chosen.
- **Arranging the quick menu** moved the focus to another entry when hidden ones appeared.
- **Leaving a cover's video** could freeze PSFlyCast; its sound took more memory the longer it
  played.
- **The picture beside the game and SSAA** could read an image already freed after a game changed
  its resolution.
- **Memory lost** with each game left while a frame of several passes waited to be drawn.
- **A crash between games** is now reported as one, and several threads crashing write one report.
- **Downloads:** a server's interim answers no longer loop, a broken or cut-off answer is not
  taken as complete (nor saved as a cover), a redirect from HTTPS to HTTP is refused, and saved
  achievement unlocks are no longer lost when PSFlyCast closes while they are sent again.
- **USB:** a port is no longer reset (it could be extended storage's); a scratched disc is no longer
  read again and again; a reconnected pad gets its rumble, motion and light bar back.
- **Going back to the build before** stopped part way, or on a nearly full drive, no longer loses a
  file of either build; installing the running build again repairs it instead of undoing itself.
- **The press that closes the menu** with the touch pad or OPTIONS, and buttons given to the mouse,
  the keyboard, the sticks or a Move, are held back too.
- **A game started from a USB disc drive** no longer waits for the library's look at the disc, and
  the drive is closed by it first; blocks that failed once are read ahead once more.
- **Covers** cut short on the way no longer move every download to plain HTTP; **achievement
  unlocks** not sent are tried a few at a time and kept for at least a week.
- **Notifications** shown by Flycast when the console refuses them, or the queue is full.
- **Controller layouts** saved for a USB keyboard or mouse with the interface in another language
  are found again.
- **Smaller fixes:** long Japanese names cut between characters, a library rebuilt when a drive
  with as many games is swapped, two mods of the same name, the network settings written whole,
  names a share lists checked, the speed figure after a state load.

## New in v1.4.3

Added:

- **Extended storage** (`/mnt/ext0`, `/mnt/ext1`: an M.2 drive, or a USB drive set as extended
  storage) is used as the USB drives are: its game folders at the top (flycast, dreamcast, dc,
  naomi, atomiswave, arcade) are in the library, and Folders and Look For My Files offer it for
  game folders, BIOS files, save states, covers, cheats and texture packs.
- **What's new** (Settings > System > Updates): the last versions' notes, newest first, as Added,
  Changed and Fixed, scrolled with up and down (L1 and R1 a page at a time).
- **The update screen shows every newer version's notes in full**, not only the newest's first
  lines, so what an update brings can be read before it is installed.

Changed:

- **Flycast** is its `dev` branch at d025d7726 (29 November 2026): the full MMU emulated for the
  games that need it (on demand; the others are as fast as before), the SH4's multiply-and-
  accumulate saturation, the sound chip's DMA abort, games with a generic ID told apart by their
  disc's volume name, achievements and broadband adapter fixes, and Spanish.
- **The graphics driver** frees the memory of destroyed buffers before taking more, and waits for
  the GPU and tries again when memory runs short (Crux2's fix): a high internal resolution, which
  remakes large render targets, no longer leaves memory held.
- **The Library's focus is on the game played last** when PSFlyCast starts and when a game is left,
  in every view, until a button is pressed.
- **Smaller:** the translations of Flycast's desktop screens (which the PS5 does not show) are no
  longer in the program, about 1 MB.

Fixed:

- **A crash when a second game was started** after the first was quit: Flycast now makes
  the emulated machine at each game's start and ends it at its end, and the recompiler's code went
  to a new place for the second game while it still jumped into the first one's. The code stays in
  one place for the whole run, as on other systems.
- **A crash when a game could not be loaded** after another had been played (its file gone, an
  archive's unpacking cancelled): the machine of the game before was ended a second time.
- **Rewind only worked for the first game** of a run.
- **Memory lost with each game** left while a frame waited to be drawn (8 MiB a game).
- **An update stopped while its files were put in place** (the title closed, the power lost) left
  the title part old and part new, said it was up to date, and could keep it from starting: the
  next start now puts this version's files back.
- **L2 could restart PSFlyCast** without being pressed again, when it was still held from a page
  or letter jump while a setting waited for a restart.
- **Settings left at their defaults** for the run if reading the defaults at start failed.
- **Arcade games that link several boards** waited 5 seconds for boards a console cannot start;
  an arcade printer's print-out is saved to PSFlyCast's data folder.
- **Logs and texture dumps "on a USB drive"** go to USB drives only, not to extended storage; the
  profiles dialog no longer stays open after the quick menu is left with the touch pad; games in
  PSFlyCast's own folder count as Console wherever PSFlyCast is installed; a search with nothing
  typed shows no empty results; a long hold of up or down no longer speeds a first left or right.

## Older versions

The notes of v1.4.1 and earlier are in
[docs/history/changelog.md](https://github.com/Press5elect/PSFlycast/blob/main/shell/ps5/docs/history/changelog.md).

## What you need

- A jailbroken PS5 with [ShadowMountPlus](https://github.com/drakmor/ShadowMountPlus)
  (or another launcher that runs titles from `/data/homebrew/`). No HEN payload
  is needed by PSFlyCast itself.
- Your own games (`.chd`, `.gdi`, `.cdi`, `.cue`; NAOMI/Atomiswave `.zip`/`.7z`)
  and, optionally, your own BIOS dumps.

No games, BIOS files or keys come with PSFlyCast.

## Install

1. Copy the `PPSA99247` folder to `/data/homebrew/PPSA99247/`. When updating,
   copy it **over** the one that is there (overwrite the files): your games,
   saves and covers are inside that folder, so do not delete it first.
2. Wait for ShadowMountPlus to report the title ready, then launch **PSFlyCast**.
3. Copy your games into `/data/homebrew/PPSA99247/games/` and press **Square**
   in the library to scan.

## The library's tabs

**L1 / R1** go through the tabs at the top, round and round:

| Tab | Shows |
|---|---|
| **Internal** | The games in `games/` in PSFlyCast's folder |
| **USB** | The games on USB drives. Only there when Settings > Games and Saves > USB Drives is on |
| **Network** | The games on the SMB share named in `network.cfg` |

Each tab keeps its own place, and PSFlyCast opens on the tab you used last.
The Settings are not a tab: **OPTIONS** opens them from the library, and
closes them again.
Square scans the open tab again.

## Where your files go

Everything is in the title's own folder, `/data/homebrew/PPSA99247/`
(which the app sees as `/app0`):

| Folder | What |
|---|---|
| `games/` | Your games |
| `bios/` | BIOS files (optional) |
| `covers/` | Covers: downloaded ones, and your own |
| `network.cfg` | The network shares to read games from |
| `cheats/` | Cheat files (`.cht`); the libretro database's Dreamcast set is included |
| `patches/` | Game patches (60 FPS, widescreen): your own `patches.txt`; none is included |
| `data/` | Saves, VMUs, save states, which cheats are on, each game's shader list; favourites, hidden games and time played (`library.txt`); with the network share, the memory cards' sync (`memory-cards-sync.txt`, and `older memory cards/` for a card changed on both sides) |
| `vmu/` | Memory card saves as files: where the memory card manager exports them to, and where it looks for the ones to add (`.vmi` with its `.vms`, or `.dci`) |
| `sounds/` | `startup.wav`, the start-up sound; a WAV file of your own there plays in its place |
| `update/` | Only while an update is on its way: the download, and the version before it until the new one has started |
| `radv-shader-cache/` | The graphics driver's compiled shaders |
| `flycast-boot.log` | Each start-up step, and a crash report if the app stops |
| `logs/flycast.log` | The emulator's own log |

- **BIOS:** Dreamcast games start without one (the emulator's built-in BIOS), but a
  real `dc_boot.bin` and `dc_flash.bin` are more compatible. NAOMI and
  Atomiswave games need their BIOS zips (`naomi.zip`, `awbios.zip`...).
- **Covers:** downloaded from the libretro thumbnails collection by the game's
  file name (Redump names such as `Game (USA).chd` match), from GitHub or,
  when that does not answer, from thumbnails.libretro.com; else read from
  the disc image. To use your own, put `<game file name>.png` (or `.jpg`) in
  `covers/`. Settings > Games and Saves turns downloading off.
- **Descriptions:** with downloads on (Settings > Games and Saves), each game's
  description and release date come from TheGamesDB, through Flycast's own
  scraper: a local disc is looked up by the ID on the disc, a game on the
  network share by its file name (the share is not read for this).
- **Game details (Triangle in the library):** the description, and five
  actions. **Play**; **Load state** starts the game from one of its saved
  states; **Options** gives the game settings of its own (resolution,
  widescreen, region, cable and others: each follows the Settings until you
  change it here); **Cheats** picks the cheat file and switches cheats on
  before the game starts; **Manage** is below. Options and cheats are kept under the ID the emulator
  reads from the game, so a network or arcade game has to be started once
  before they can be set. While a game that has options of its own runs,
  changes made in Settings are kept for that game only. Under the cover are
  the file's name, the game's ID, and how long the game was played and when
  last.
- **Manage (in Game details):** five rows, new in v1.1.0.
  - *Favourite.* A favourite is on a **Favourites** shelf of its tab, after
    Recently played, and has a star in the grid and in the list.
  - *Hide from the library.* The game leaves every list, the search's too.
    Settings > Games and Saves > **Show Hidden Games** lists the hidden ones again,
    dimmed and marked with a struck-through eye, and the same row, now
    **Show in the library again**, brings one back. Settings > Games and Saves >
    Hidden Games counts them. Nothing is deleted.
  - *Change cover* opens the choice of covers, below.
  - *Time played* and *Last played.* The time counts while the game itself
    runs: not in the quick menu, nor in the Settings. A game last started
    by an earlier version says "Before play time was kept".

  A game on several discs is one game for all of these: every disc is a
  favourite or hidden with it, and their times are added up. It is all kept
  in `data/library.txt`.
- **Change cover:** up to five pictures side by side. **Automatic** is the
  cover PSFlyCast finds by itself: the downloaded box art, or the picture
  the game brings. **Box art**, **Title screen** and **In game** are the
  three pictures the libretro thumbnails collection keeps under a game's
  file name, downloaded when the choice opens; **Yours** is your own
  picture from `covers/`, when there is one. Left and right choose, Cross
  uses the picture, Square asks again for one that could not be downloaded.
  The collection's pictures are of Dreamcast discs, so for an arcade game
  the three cannot be chosen, and downloads have to be on (Settings >
  Library). Every disc of a game takes the cover chosen (with Yours, each
  disc that has a picture of yours takes its own). Your own picture
  is never deleted: while another cover has its place it is put aside in
  `covers/.yours/`, and Yours puts it back. The downloaded pictures are
  kept in `covers/.choices/`.
- **Cheats:** also in a game, touch pad > Cheats. The closest-named cheat file
  is loaded with every cheat off; switch on the ones you want, or pick another
  file with left/right on the first row. Your own `.cht` files go in `cheats/`.
- **Your own logo:** a picture saved as `logo.png` in PSFlyCast's folder (square,
  with a transparent background) is shown in place of PSFlyCast's turning mark.
- **USB drives:** Settings > Games and Saves > USB Drives, then restart PSFlyCast. Games
  are read from a folder named `flycast` or `dreamcast` (also `dc`, `naomi`,
  `atomiswave`, `arcade`) at the top of the drive. This needs elfldr listening
  on port 9021 (the payload loader kstuff setups run): PSFlyCast sends it the
  bundled `sandbox-elevator.elf`, which lets PSFlyCast out of its sandbox.
  Cover downloads may stop working while this is on, and with them what
  else needs HTTPS: the update check and the achievements.
- **Network share (SMB):** edit `network.cfg` in PSFlyCast's folder (PSFlyCast
  writes a template the first time it runs):

  ```
  path = 192.168.1.10/Games/Dreamcast
  user = guest
  password =
  ```

  `path` is server/share/folder, with the server given by its IP address (a
  name is not looked up on the console); add a `path` line for each folder. For an
  open share leave `user = guest` and the password empty; otherwise give the
  NAS account. The share is only read.

  - **When the share is asked.** The first time you open the Network tab the
    folder is scanned, and the list of games is kept (`data/network-games.txt`).
    After that the tab shows the kept list without touching the share: a NAS
    whose disks sleep is not woken by starting PSFlyCast or by browsing. The
    share is asked again when you press Square on the tab (or use Settings >
    Library > Scan for games) and when you start one of its games or insert
    one of its discs. A scan the share did not answer to the end is not kept,
    and is made again the next time the tab is opened. Covers of network
    games are downloaded by file name; their discs are not read for a
    picture.
  - **A sleeping NAS.** A server that is on gets a minute to answer each
    request, and the screen says "Waiting for the network share (12 s)" while
    its disks spin up; Circle cancels. A server that is off, or a wrong
    address, fails after five seconds.
  - **Load network games into memory** (Settings > Games and Saves, on by default).
    On: the whole game is read into memory before it starts, with a progress
    bar, and the share is not used again while you play, so the NAS can go
    back to sleep. It takes about as long as copying the file over your
    network. Off: the game starts at once and is read
    from the share while it runs; a NAS that falls asleep during play will
    stall the game until its disks are back. A disc inserted from the quick
    menu is read the same way. Up to 3 GB is kept in memory (a Dreamcast
    disc is 1.2 GB at most); a file beyond that is streamed, and
    `flycast-boot.log` says so.
  - If nothing shows up, the tab says what the share answered, and
    `flycast-boot.log` has the lines starting `smb:`.
- **120 Hz:** on a TV that takes 4K at 120 Hz, PSFlyCast runs the output at
  119.88 Hz and shows each frame of the game for two refreshes, so a frame
  that arrives late is 8 ms late instead of 17, and the menus draw at 120.
  On any other TV the output is 59.94 Hz. Settings > About > Display says
  which one you got, and `flycast-boot.log` has the driver's own line
  (`display: the driver:`) and, a few seconds after the start, how many
  frames the menus really presented a second.
  - *VRR.* With VRR on, a display refreshes when a frame arrives, between 48
    and 120 Hz, and idles at 48 Hz before anything is shown. The driver takes
    that reading for a display in the 119.88 Hz mode, not for one that
    refused it.
  - *Settings > Picture > 120 Hz Output* turns it off (from the next start of
    PSFlyCast), should a display take the mode badly.
  - *With USB drives on.* The driver asks for 119.88 Hz only when the
    title's `param.json` allows it, and reads that file from `/app0`.
    Outside the sandbox, where PSFlyCast runs with USB drives on, there is
    no `/app0`: from v1.1.0 the title names the file to the driver, so the
    mode can be taken there too. Not confirmed on a console yet.
- **A game that draws wrong, or shows nothing:**
  - *Scale vertex position* (Settings > Picture, on by default; called Native depth interpolation before). The console's graphics chip is AMD's, as in the Xbox, and without
    this option wall and floor textures warp and flicker as you move in
    some games. Flycast has it on for the Xbox for the same
    reason.
  - A real BIOS (`dc_boot.bin` and `dc_flash.bin` in `bios/`) starts games
    the built-in one does not. Settings > About > Dreamcast BIOS says which
    one is in use.
  - Every option of the Settings that can differ from game to game can be
    set for one game only: before it starts in Details > Options (Triangle
    on a game), and while it runs in the quick menu's Game options.
  - `flycast-boot.log` describes each game's first minute: the lines
    starting `game:` give what it was started with and, every five seconds,
    how many frames it drew, whether the picture was on, and where its
    program was. A game that stays black either draws black frames or waits
    for something, and those lines say which.
- **Shaders:** the first time a game shows a new effect there is a short
  hitch while it is compiled. PSFlyCast remembers what each game used and
  prepares all of it when the game next starts.

## If it does not start

Send `flycast-boot.log` from `/data/homebrew/PPSA99247/` (and
`flycast-boot.1.log`, the run before). It is written line by line as the app
starts, so it is there even when the app is closed with an error, and it ends
with a crash report saying where the app stopped.

PSFlyCast shows no notifications of its own on the console. To have one when
it crashes ("PSFlyCast stopped...") or when USB drives cannot be read, set
`notifications = 1` in `frontend.cfg` in its folder; the log has the same
lines (`notice: ...`) either way.

## Controls

**Library**

| Button | Does |
|---|---|
| L1 / R1 | Previous / next tab: Internal, USB, Network |
| D-pad / left stick | Browse |
| L2 / R2 | Jump by letter: R2 to the first game of the next letter, L2 to the first of this one, then of the one before. The letter shows for a moment |
| Cross | Play |
| Triangle | Game details: description, load state, the game's own options, cheats, and Manage (favourite, hide, cover, time played) |
| Square | Scan the open tab again |
| R3 (press the right stick) | Search: the console's keyboard opens, and the tab shows the games whose title has every word typed |
| Circle | With a search: every game again. Without: leave PSFlyCast, after asking |
| OPTIONS | Settings. (The view - shelves, grid or list - is chosen there: Library > Library view) |

While a game loads, Circle cancels.

**In a game**

| DualSense | Dreamcast | Arcade |
|---|---|---|
| Cross / Circle / Square / Triangle | A / B / X / Y | Buttons 1 / 3 / 2 / 4 |
| L2 / R2 | Analog triggers | Analog triggers |
| L1 / R1 | Z / C | Buttons 6 / 5 |
| OPTIONS | Start | Start |
| Left / right stick | Analog stick / second stick | Left: analog stick, or the joystick |
| D-pad | D-pad | Joystick |
| L3 / R3 | | Insert coin / Service |
| **Touch pad click** | **Quick menu** | **Quick menu** |

The **quick menu** pauses the game: resume, save and load states (10 slots,
with a picture of each), rewind (when it is on), fast forward,
change discs, cheats, achievements (when they are on), game options, controls,
restart the game, and quit it. Circle or the touch pad resumes. Up to four DualSense controllers
work, one per logged-in user.

In an arcade game with a digital joystick (most of them) the **left stick
moves the joystick** as the D-pad does; a game with a wheel, a flight stick or
a light gun keeps it as the analog stick. Settings > Controls > "Left stick as
D-pad" is Automatic (that), On (every game, Dreamcast ones too) or Off, and a
game can have its own choice.

**Light guns.** In an arcade light-gun game the gun follows the left stick,
as in Flycast. Settings > Controls > **Light Gun Aiming** makes it follow a
finger on the touch pad (the pad is the screen, and the gun stays where the
finger left it) or the controller's motion sensor (turn and tilt the
controller; about 40 degrees cross the screen, and a touch on the pad puts
the gun back in the middle). **Motion aiming direction** swaps a direction
that goes the wrong way, and **Light gun crosshair** shows where each gun
points. The buttons stay as they are. A Dreamcast game played with a light
gun needs one in the port: the game's own options (Details > Options, or the
quick menu) have **Port A: Light gun**, from the game's next start. Not
confirmed on a console yet.

**A USB keyboard and a USB mouse** plugged into the console are the
Dreamcast's keyboard and mouse: when a Dreamcast game starts, the keyboard
takes the first port no controller has and the mouse the one after it, for
that game. Settings > Controls > Controllers says what is connected, and
**USB keyboard and mouse** turns it off. The menus are driven by the
controller only. Not confirmed on a console yet.

Each controller's **light bar** shows its player: blue, red, green, pink
(Settings > Controls turns that off).

**Restart game** loads the game again from its beginning, as the console's
power button would: asked twice (press Cross again within four seconds), as
what was not saved is lost. The options that wait for a start (region,
cable, BIOS, patches, the controller's second slot) take effect with it,
and "Auto load state" is passed over for that one start.

**CPU clock** (Game options, and Settings > Emulation for every game) runs the
Dreamcast's processor slower or faster than its 200 MHz, from 100 to
400 MHz. Overclocking smooths a game that slows down or whose frame rate
is uneven; it does not make a 30 fps game run at 60, and some games break
or run too fast with it. It takes effect when the game resumes.

**Rewind** (experimental, off by default) goes back a little way in a game.
With Settings > Games and Saves > **Rewind** on, a snapshot of the whole machine is
taken every 5 seconds of play, as Save state would make one, and the last
3 minutes of them are kept, compressed, in memory: 384 MiB at most, the
oldest dropped first. The quick menu then has **Rewind**, a list of those
moments, the newest first ("8 seconds ago"); Cross goes back to one and the
game goes on from there. The memory cards go back with the machine, so what
the game saved since is undone, and the moments after the one chosen are
forgotten. The time is time of play: the menus do not count. The moments
are also forgotten when a state is loaded, the disc is changed, or the game
starts, ends or goes online. There is no rewind in netplay, while a game is
online, or between linked arcade boards. `flycast-boot.log` has what it
does, in the lines starting `rewind:`. Not confirmed on a console yet.

**Fast forward**, in the quick menu, lets the game run without being held
to its own pace, with no sound, until it is turned off there again or the
game is quit. It is Flycast's own. On this console the display still holds
it: every frame is shown for one refresh, so with 120 Hz output a game that
runs at 60 frames a second can reach at most about twice its speed, and
with 60 Hz output nothing is gained. Not in netplay, online or between
linked arcade boards. Not confirmed on a console yet.

Screenshots are the console's: its Create button takes them, of games here
as of anything else.

**Controls**, in the quick menu, changes which DualSense button is which
Dreamcast (or arcade) one, for the running game: Cross on a control, then
the button for it. A button that did something else stops doing it, and
shows as "Not set" until it is given one. L2 and R2 stay analog when a
trigger is put on them; the sticks and the touch pad (the quick menu) are
not changed. The first change gives the game a layout of its own, kept
with the emulator's controller mappings and loaded whenever the game starts;
the Layout row at the top puts the game back on the layout every game has
(Settings > Controls restores that one to its default). The layout is the
DualSense's: every pad plays with it. The last row is the emulator's own,
**Fast forward** (a press turns it on, the next one off): it is on no
button until it is given one, and Square takes it off its button again.
L3 and R3 are free in Dreamcast games.

**Game options** are the running game's own, and hold every setting the
Settings have for a game: what you change there is in effect when the game
resumes (a few options, marked, when it is next started), is kept for that
game only and leaves the Settings as they are. (Vibration and the stick's
dead zone belong to the controller and are the same for every game.) A
dot marks an option the game has of its own; Square puts one back to the
Settings' value. The Settings for every game are in the library.

**Games on several discs.** Each disc is a file of its own, named as dumps
are: `Game (USA) (Disc 1).chd`, `Game (USA) (Disc 2).chd` (also `Disk B`,
`CD2`, `Disc 2 of 4`, with or without brackets). The files of one game, on
one source, are shown as one entry with the number of discs on its cover.

- Play starts the disc you last played, or disc 1 the first time. Details
  (Triangle) shows the discs; Square goes to the next one, and Play, Load
  state, Options and Cheats are then that disc's.
- When the game asks for the next disc: touch pad, **Open disc lid**, touch
  pad again, **Insert disc**. The game's own discs are listed first, with
  the one after the disc in the drive already chosen; every other disc
  image is below.
- The memory card goes by the ID on the disc too, so where the discs share
  it (most games) the save carries over. Save
  states are kept per disc. Options and cheats are kept under the ID on the
  disc, which the discs of most games share (Details shows it).
- Settings > Games and Saves > Group Discs turns the grouping off;
  each disc is then an entry, as before.

**Game patches: 60 FPS and widescreen.** PSFlyCast can apply patches of the
kind the community's
[Flycast widescreen and 60 FPS chart](https://github.com/nexus382/Flycast-Widescreen-Compatability-And-Cheat-Chart)
collects: codes that make a game draw a 16:9 picture itself, or run at 60
frames a second. They are apart from cheats: a game that has one gets a
switch for it, **60 FPS patch** or **Widescreen patch**, at the top of its
options (Details > Options before it starts, the quick menu's Game options
while it runs), off until you turn it on, and working with whatever cheat
file the game has. A change takes effect the next time the game starts.

**No patches come with a release.** The chart states no licence, so its codes
are not mine to pass on. To use them, make the list yourself from the chart
and put it in `patches/` in PSFlyCast's folder:

```sh
python3 shell/ps5/patches/make_patches.py "<chart>/Dreamcast Widescreen.md" \
    "<libretro-database>/metadat/redump/Sega - Dreamcast.dat" > patches.txt
```

Without a `patches/patches.txt` the switches are not shown.

- A patch belongs to one version of a game, and the game file is recognised
  by its name: the Redump name (`Game (USA).chd`), or just the title
  with `(USA)`, `(Europe)` or `(Japan)`. A demo, a beta, a limited edition
  or a release in one language is another build and gets a patch only where
  the chart has one for it.
- The chart is a work in progress: a patch may do nothing or break a game.
  Turn it off again if so. A 60 FPS patch can make a game run too fast.
- Flycast has widescreen codes of its own for many games (Widescreen game
  patches, in Video); the Widescreen patch is for a game that option does
  nothing for.
- The list is one patch a line, and can be added to by hand.
- `make_patches.py` does not read the chart's arcade lists (NAOMI,
  Atomiswave).

**Object draw distance (experimental).** Two Dreamcast games (the option's
own line in the app names them) make a
stage's objects exist only near the player, by a distance each kind of object
has in a table, which is why they appear a short way ahead on a Dreamcast as
here. A game's options have **Object draw distance** (off, 1.5x to 5x): while
the game runs, PSFlyCast looks through its memory for those tables and
multiplies their distances, and gives the objects that are on the game's own
distance (taken to be 400 units) that distance multiplied (`shell/ps5/ps5_drawdist_scan.h` says how they are
recognised; the idea is the PC version's "Higher Draw Distance" mod's, by Kell
and SonicFreak94). The game's limits on live objects are not raised, and the
level's own draw distance is not changed. `flycast-boot.log` says what was
found (`drawdist: ...`). On a console (build 33) objects appeared from
further away with it on.

**Rumble:** the controller holds a memory card and a rumble pack (Flycast's
own default is two memory cards, with which nothing rumbles).
Settings > Controls > Expansion Slot 2 puts a second memory card back; the
saves on it are kept in `data/` either way.

**More players:** each DualSense is a signed-in user's. A second, third or
fourth player presses the PS button on their controller and signs in, before
PSFlyCast starts or while it runs, and gets the next controller port: B, C,
D. (A user who is signed in with the controller off takes no port.) In a Dreamcast game that port then holds a controller with a memory card
and a rumble pack of its own, for as long as the game is loaded (Flycast's
settings leave ports B to D empty, and are not changed); a pad that joins in
the middle of a game is plugged in there and then, with a pause of a moment.
Arcade games read every port as it is. The top bar counts the pads, and
Settings > Controls > Controllers names their ports. The menus follow the
first pad that is connected.

## Memory cards

New in v1.1.0.

Settings > Games and Saves > **VMU Manager** opens the memory card manager, while
no game is loaded: Flycast keeps a loaded game's cards open, and a card
changed under it would lose what the game saves next, so with a game loaded
the row says to quit it first.

The cards are the files Flycast keeps in `data/`, 128 KiB each. On the left
are the shared cards that have a file (`vmu_save_A1.bin` to
`vmu_save_D2.bin`: a port, A to D, and one of its two slots), then each
game's own card. By Flycast's default a Dreamcast game does not use the
shared card of port A, slot 1, but a card of its own there, named after
the game's ID (`<ID>_vmu_save_A1.bin`); it is listed under the game's title
when the library knows the game, else under the ID. On the right are the
saves of the card in focus: each with its picture, its name as the
Dreamcast's file manager shows it, its file name, its size in blocks and
its date. In a Japanese name the kana are shown and each kanji is a `?`.

- **Cross** on a card goes to its saves, and Cross on a save offers **Copy
  to another card**, **Export to a file** and **Delete**.
- A copy is byte for byte, and is refused when the other card has a file of
  that name or too few free blocks. A save marked copy-protected is copied
  and exported all the same, with a line saying that a Dreamcast would have
  refused and that its game may not accept the copy.
- Export writes the save to `vmu/` in PSFlyCast's folder as a `.vms` file
  and the `.vmi` file that names it, in place of files of the same name.
- Delete asks first.
- **Square** on a card lists the save files in `vmu/` and adds the one
  chosen to the card: a `.vmi` with its `.vms`, or a `.dci`. A `.vms` with
  no `.vmi` is not enough: nothing in it says what the save is called on a
  card.
- A card whose file holds nothing yet can be formatted (Cross), as a game
  would format it when it starts. A card that cannot be read is listed with
  the reason, and nothing here changes it.

Before a card is changed for the first time in a visit, it is kept as it
was beside it, as `<card>.bak`, in place of an older `.bak`. To undo a
visit, give that file the card's name again.

The code that reads and writes the cards is `shell/ps5/ps5_vmu.cpp`, plain
C++ with nothing of the console in it.

## Skins, backgrounds and motion

Settings > Interface changes how PSFlyCast looks and moves; a change shows at
once.

- **Skin:** Midnight (the look PSFlyCast has had from the start, and the
  default), Ember (warm charcoal and orange), Pocket LCD (the olive glass
  of a memory card's screen), Arcade (violet and magenta) and Carbon (black,
  for an OLED television).
- **Accent colour:** the skin's own, or one of seven.
- **Background:** the skin's own, or Still, Aurora (lights that wander),
  Waves, Sparks, Horizon (a floor of lines running away), Dot matrix and
  Cover colours (the focused game's cover, enlarged until only its colours
  are left).
- **Motion:** All, Less or None. With All the background lives, a tab slides
  in from the side it was reached from, covers rise into place one after
  another, the focus travels from one cover or row to the next, the hero
  art breathes and a band of light crosses the focused cover now and then.
  Less keeps short fades and a still background. None shows everything at
  once.
- **Start-up animation:** Random (one of the four each time PSFlyCast
  starts, never the same twice running), one of them by name, or Off. Each
  shows the app's mark, a disc made of one line, and its name in the middle
  of the screen, and then takes them to the top left, where they are the top
  bar's, while the library comes in:
  - **Birds:** one line winds in and out again and is the disc. The name's
    letters lift off as birds and fly to the top left; the line lets its
    turns out, leaves, and coils up again in the top bar.
  - **Spin up:** the disc spins up out of the dark and stops on the sound's
    hit, and the name lands under it. The whole sign glides to the top left
    in one arc, the name swinging from under the mark round to its right.
  - **Comet:** a light winds in from the edge and strikes the middle: the
    mark springs out of it and a glint writes the name. Name and mark then
    fall back into the light, which loops away to the top left and strikes
    there.
  - **Sound line:** the start-up sound itself is a line across the screen,
    which winds up into the disc's grooves; the name rises from behind its
    own line. The splash then lifts like a shutter, and what is left of it
    is the top bar.

  Six to seven seconds; any button ends it; the games are looked for
  meanwhile. With Motion on Less it is the mark and the name, still, for a
  second; with None, or with this option Off, the library is there at once.
  While the title loads the console shows the animations' first frame
  (`sce_sys/pic1.dds`), so they start from that picture.
- **Start-up sound:** on or off. The animations are made to its moments. It
  is `sounds/startup.wav` in the title's folder; a 16-bit WAV file of your
  own with that name plays in its place, and is what Sound line draws. With
  Motion on Less only its end plays, quieter.

The mark, the animations and the sound are PSFlyCast's own; the sound is by
Press5elect. The disc is one line that starts at its left edge, winds in to
the centre and out again to the right edge.

## Sounds

The menus have a soft note for moving, choosing, going back and changing
tab; Settings > Interface > **Menu
sounds** turns them off. On the console's home screen the title has a sound
of its own while it is selected (`sce_sys/snd0.at9`): a 24-second loop in
the same scale, which `sounds/make-home-sound.py` in the source makes from
sine waves. The console's own setting for home-screen music governs it.

## Settings

Interface (above), Video (per-triangle, per-strip or per-pixel transparency with 8 to 128 layers, internal resolution up to 10x,
widescreen and widescreen patches, stretch to fill, filtering, texture upscaling and custom textures, scaling,
FSR 1 upscaling and the Scanlines and CRT picture filters, frame generation (experimental), the software renderer, frame skipping, mipmaps, scale vertex position, framebuffer emulation,
the memory card's screen, frame pacing, the frame rate and speed readout, 120 Hz output, variable refresh rate), Audio, Controls (vibration, dead zone, left stick as D-pad, the controller's
second slot, light-gun aiming and crosshair, default layout, which ports have a pad, the light bar, a USB keyboard and mouse), System (region, language, TV standard, cable, built-in BIOS,
auto save/load states, fast loading, CPU recompiler, rewind, the memory card manager), Online (below), Achievements (below), Library
(with the hidden games) and About (the
build, checking for updates, credits). The
defaults: Vulkan, 3x resolution (1440p), 4x anisotropic filtering.

![Settings > Picture, with the CRT filter chosen](screenshots/90-settings-video-crt.png)

**Screen upscaling** (Video) has two picture filters after its FSR 1 choices.
**Scanlines** shows the game's own 240 or 480 lines the way a tube draws
them, whatever the internal resolution is and however large the picture is
drawn; **CRT** adds the tube's mask of red, green and blue stripes, its
glow and its darker corners. While one of them is chosen FSR 1 is not
used: the filter draws straight from the game's picture. The shader is
PSFlyCast's own (`shell/ps5/ps5_crt.glsl.h`). A game can have its own
choice. Not confirmed on a console yet.

**Software renderer** (Video, off by default, experimental). The game's
picture is not drawn by the console's graphics processor but computed on
its CPU, on several threads, by REFSW, a software model of the Dreamcast's
graphics chip by Stefanos Kornilios Mitsis Poiitidis (skmp). The picture is
the Dreamcast's own 480p whatever Internal resolution says, is shown the
way Full framebuffer emulation shows one, and Widescreen does nothing to
it. A NAOMI 2 game is not drawn this way (its graphics need transform and
lighting, which the model does not have), nor is any game while Netplay is
on: those are drawn as before. A game can have its own choice. Not run on
a console yet.

**Memory card screen** (Video, off by default) shows the memory card's
little screen in a corner of the picture while a game runs: Flycast's own
overlay. **Stretch to fill** (Video, off by default) stretches the 4:3
picture over the whole screen: no black bars, and everything a third
wider. It is the option Flycast gained in the commits this version takes.
Neither is confirmed on a console yet.

The Dreamcast's **language** follows the console's the first time this
version starts, where the Dreamcast has it (Japanese, English, German,
French, Spanish, Italian) and it was still English; Settings > Emulation >
Dreamcast Language changes it.

**Variable refresh rate** (Video, off by default, experimental) is for a
display with VRR and 120 Hz output on: the output is asked to leave its
fixed rate, a frame is then shown as soon as it is ready, once, and the
sound paces the game. It takes effect at the next start, and About > Display
says "variable refresh" when the output took it. If the console refuses,
nothing changes. Not confirmed on a console or a TV yet.

## Online

Not confirmed on a console yet.

**A game's own online mode.** Flycast emulates the Dreamcast's modem and its
broadband adapter, and by default connects them through DCNet, its service
for the games whose servers were brought back. Up to build 39 no name could
be looked up from the title ("A non-recoverable error occurred during
database lookup"), so none of it connected. Names are now looked up by the
console's own resolver. Settings > Network > **Online Connection** chooses the
modem or the broadband adapter, through DCNet or directly, and **Name
online** is the name such a game signs in with, typed on the console's
keyboard.

**Netplay** is Flycast's own (GGPO): two players in one game, each on a
console or a PC running Flycast, over the home network or the internet.

1. Both: Settings > Network > **Enable Netplay**. One is **Host: player 1**, the
   other **Join: player 2**.
2. Both: **Other player**, the other's address: its numbers set with the
   D-pad, or typed on the console's keyboard (Square), where a name on the
   network works too and is looked up. Settings > Network > This Console
   shows yours. Over the internet it is the router's public address,
   and UDP port 19713 has to reach the console (forward it in the router, or
   try **Open the router's port (UPnP)**).
3. Both start the same game. Each waits on a screen of its own until the
   other is there. **Input delay** hides a slow connection.

Both need the same game file and the same BIOS, and the game must start from
the same state on both. An arcade game does when both have never changed its
settings. A Dreamcast game needs one save state, copied to both with `.net`
added to its name (`data/savestates/<game>.state.net`): Flycast compares everything
else the game would start from (the console's settings and clock, the memory
cards), and those differ between two consoles. In netplay port B is the
other player's, with a controller in it.

While Netplay is not Off, **every** game waits for another player when it
starts. Turn it off to play alone.

## Achievements

New in v1.1.0, and not confirmed on a console yet.

PSFlyCast can earn the achievements of
[RetroAchievements](https://retroachievements.org) as you play, with
Flycast's own support for the site (the rcheevos library). It needs an
account on the site, and the console's network.

- Settings > Achievements > **RetroAchievements** turns it on.
- **Account** opens the sign-in: the user name and the password are typed
  on the console's keyboard, and **Sign in** sends them to the site. The
  password is not kept. What is kept, in `emu.cfg` in PSFlyCast's folder,
  is the user name and the key (a token) the site gives in return, with
  which PSFlyCast signs in by itself from then on. That key is all a
  sign-in needs: leave `emu.cfg` out of anything you pass on. Triangle in
  the same dialog signs out.
- **Softcore only.** Save states, cheats, rewind and fast forward stay as
  they are. The site's hardcore mode, which forbids them, is not offered,
  and PSFlyCast turns it off at every start.
- In a game the site has achievements for, one that is earned is shown
  over the game as it happens, and the quick menu has **Achievements**:
  how many are earned and their points, then each one with its picture,
  what it asks for and how far along it is, in the site's own groups. When
  there is nothing to list the row says why: "Not signed in", or "None for
  this game".

With **USB drives** on, the connection goes through PSFlyCast's own TLS
(mbedTLS), since the console's own client refuses it outside the sandbox.

## Updates

Seen working on a console from build 40: the release was downloaded and its
files replaced the title's. It is made so that a failure leaves the title as
it was.

Settings > About > **Check for updates** asks the project's GitHub page for
its releases. When one is newer than what is running, PSFlyCast can install
it: it downloads the release's ZIP, checks it against the SHA-256 the release
names, unpacks it, and moves each file of the title that the ZIP has to
`update/old/` and the new one into its place. If the console refuses any of
those moves, every file already moved is moved back. The new version starts
the next time PSFlyCast is opened, and that start deletes `update/`.
**Restart PSFlyCast now** asks the console to start the title again in place
of the running one; if the console only closes it (this step is not
confirmed on one), open it from the home screen. What is
yours is never touched: games, BIOS files, covers, `data/`, the settings.

A release's build also asks once as it starts and offers a newer release
(**Update now**, **Later**, **Skip this version**); About > **Look for
updates at start-up** turns that off. A test build asks only when told to,
and can install the newest release in its own place.

A **release candidate** is a release whose name ends in `-rc` and a number
(`v1.1.0-rc1`): what the release will be unless a fault shows. From v1.1.0
a release's build is offered releases only, and a candidate's build is
offered the next candidate and then the release itself. v1.0.2 does not
tell the two apart and offers a candidate like any release: **Skip this
version** there waits for the release.

If a step is refused, the dialog says so and names the reason,
`flycast-boot.log` has every step ("update: ..."), and updating by copying
the ZIP works as before. With **USB drives** on, PSFlyCast runs outside its
sandbox, where the console's HTTPS client refuses every certificate; there
PSFlyCast uses a TLS of its own (mbedTLS, as PSSwanStation does), so the
update check, covers and achievements work with USB drives on too.

## What has been verified

What was checked on the build machine, and how, is in
[docs/dev/testing.md](https://github.com/Press5elect/PSFlycast/blob/main/shell/ps5/docs/dev/testing.md); what ran on a console, in
[docs/history/console-testing.md](https://github.com/Press5elect/PSFlycast/blob/main/shell/ps5/docs/history/console-testing.md).

## How it works

- `shell/ps5/runtime/` - the process start (clears the BSS) and the link layout.
- `shell/ps5/ps5_main.cpp` - start-up, folders, log, first-run settings.
- `shell/ps5/ps5_diag.cpp` - `flycast-boot.log` and the crash report
  (`shell/ps5/symbolize.sh` turns its offsets into functions).
- `shell/ps5/ps5_pad.cpp` - DualSense through libScePad, rumble, up to four
  pads; the touch pad and the motion sensor as a light gun's aim; the light bar.
- `shell/ps5/ps5_usbinput.cpp` - a USB keyboard and mouse (libSceKeyboard,
  libSceMouse) as Flycast's keyboard and mouse devices.
- `shell/ps5/ps5_ime.cpp` - text from the console's own keyboard
  (libSceImeDialog).
- `shell/ps5/ps5_audio.cpp` - libSceAudioOut at 48 kHz, resampled from the
  emulator's 44.1 kHz; the interface's own sounds, mixed on a port of theirs.
- `core/rend/vulkan/vulkan_context.cpp` - RADV's ICD entry point and a
  `VK_KHR_display` surface on VideoOut, as PS5_Vulkan's RADV test title drives
  it; the 4K mode with the highest refresh rate the driver offers (119.88 Hz
  where `param.json` asks for it and the display follows, else 59.94 Hz), and
  two presents a frame at 119.88 Hz, or one where the presents are counted
  and the display shows fewer than its mode says.
- `shell/ps5/ps5_fsr.cpp`, `ps5_fsr_constants.h`, `shell/ps5/fsr/` - FSR 1
  upscaling of the picture: AMD's two headers, compiled as GLSL, in two draws
  between the game's picture and the swapchain.
- `shell/ps5/ps5_crt.glsl.h` - the Scanlines and CRT picture filters: one
  fragment shader, drawn by `ps5_fsr.cpp` in place of the emulator's stretch.
- `shell/ps5/ps5_framegen_ext.cpp` - frame generation's other two ways (AMD
  FSR3's optical flow and MihawkGen, in `third_party/`): they work on copies
  of the game's picture that `ps5_framegen.cpp` makes, and their pictures are
  copied back into images it keeps. `ps5_vkc.h` is the table their Vulkan
  calls go through, since the title has no loader.
- `shell/ps5/ps5_framegen.cpp` - frame generation: the way the picture moved
  between the game's last two frames is estimated, both ways round, in
  under thirty small draws, and the
  presents that would repeat a frame show a picture made in between
  (`vulkan_context.cpp` asks it what to show in each present). PSFlyCast's
  own; the comment at its top says how it works.
- `shell/ps5/ps5_perf.cpp` - how fast a game really runs: the emulated
  clock against the console's, the pictures drawn, shown and made, for the
  frame-rate overlay and the boot log.
- `core/rend/soft/` - the software renderer: REFSW's tiles
  (`refsw_tile.cpp`), fed from Flycast's parsed frame by `soft_renderer.cpp`
  and writing the emulated video memory, which is shown as full framebuffer
  emulation shows it (`core/hw/pvr/Renderer_if.cpp`).
- `core/linux/posix_vmem.cpp` - guest memory and JIT code in direct memory
  through the PS5 payload SDK fork's platform layer (`ps5platform/shm.h`,
  `ps5platform/exec.h`), with fastmem.
- `shell/ps5/bigpicture.cpp` - the interface, with the memory card
  manager's screen (`bigpicture_cards.inc`), the achievements' account
  (`bigpicture_achievements.inc`) and three of the four start-up animations
  (`bigpicture_splash.inc`).
- `shell/ps5/ps5_library.cpp` - what the library keeps about each game
  (`data/library.txt`): favourite, hidden, time played, last played, and
  which covers PSFlyCast put in `covers/` itself.
- `shell/ps5/ps5_rewind.cpp` - rewind: the snapshots, taken on the
  emulator's thread between two of the processor's time slices, compressed
  with zstd on a thread of their own, and loaded as a save state is.
- `shell/ps5/ps5_vmu.cpp` - the memory card manager's reading and writing
  of the card images and of `.vmi`, `.vms` and `.dci` files.
- `shell/ps5/sce_sys/` - the title's name, its icon and `pic0.dds`, the
  picture the console shows behind the title and while it loads (4K, BC7):
  the start-up animation's first frame, made with PS5_Vulkan's
  `tools/prepare-assets.sh --background`.
- `shell/ps5/ps5_smb.cpp` - SMB shares as a Flycast storage (libsmb2), games
  read into memory or streamed.
- `shell/ps5/ps5_drawdist.cpp`, `ps5_drawdist_scan.h` - the object draw
  distance option.
- `shell/ps5/ps5_covers.cpp`, `ps5_cheats.cpp`, `ps5_pipelines.cpp` - cover
  downloads and the choice of covers, `.cht` cheat files, the per-game
  shader warm-up. `ps5_covers.cpp` is also Flycast's HTTP client on the
  console (libSceHttp2), which the descriptions and the achievements use.
- `shell/ps5/elevation/` - the USB helper.
- `shell/ps5/ps5-link.sh` - the link: PS5_Vulkan's RADV title recipe, with
  import libraries made at link time for what the SDK has none for
  (`shell/ps5/runtime/stubs`: the mouse, the common dialogs, and one more
  name of the video output's). Before the title is signed it lists what the
  linked file imports, and refuses a name that only `libkernel_sys` or
  `libScePosixForWebKit` export: a title loads neither, so the import would
  be null at run time.
- `shell/ps5/ps5-toolchain.cmake` - the cross-compile: for the console's
  processor (`-march=znver2`), with floating point left as on every other
  x86-64 build of Flycast (`-ffp-contract=off`).

## Building

On Linux with clang 18, lld 18, CMake, Ninja and Python 3 (Ubuntu 24.04: also
llvm-18-dev, libclang-18-dev, libclang-cpp18-dev, libclang-rt-18-dev,
libclc-18-dev, llvm-spirv-18, libllvmspirvlib-18-dev, libpolly-18-dev,
glslang-tools, spirv-tools, flex, libelf-dev, libdrm-dev, yasm, zstd, and from
pip meson, mako, numpy, Pillow and pyyaml). The title is built on the stack of
[PS5_VulkanTemplate](https://github.com/mihawk-99/PS5_VulkanTemplate), with
the graphics driver made from PS5_Mesa and the patches in shell/ps5/mesa. The repositories sit side
by side in one folder:

```sh
git clone --recursive https://github.com/Press5elect/PSFlycast PSFlyCast
git clone https://github.com/mihawk-99/PS5_VulkanTemplate
git clone https://github.com/mihawk-99/PS5_Vulkan
git clone https://github.com/mihawk-99/PS5_Mesa
git clone https://github.com/mihawk-99/PS5_PayloadSDK
git clone https://github.com/sahlberg/libsmb2
git clone https://github.com/libretro/libretro-database      # optional: the cheat files
mkdir deps-src
git clone --depth 1 --branch n9.1 https://github.com/FFmpeg/FFmpeg deps-src/ffmpeg-n9.1
git clone --depth 1 --branch v3.6.8 https://github.com/Mbed-TLS/mbedtls deps-src/mbedtls-3.6.8

# The revisions this version is built with.
git -C PS5_Vulkan checkout 7f492b4c6f67a4e8c8c67a4272cfeef22abea9cc
git -C libsmb2 checkout 0c773fceb7371c59c3cbbf84183ce0aa15f02e37

# PS5_Vulkan's own payload SDK (b83202b, which the driver is compiled with),
# its host tool and libc.prx.
PS5_Vulkan/tools/setup-native-dependencies.sh
make -C PS5_Vulkan        # it may stop at its own sample afterwards; the tool and libc.prx are made first

# The graphics driver: PS5_Mesa at 75238ae (shell/ps5/mesa/BASE) with the patches in
# shell/ps5/mesa, PSSwanStation's driver series (Crux2's driver patches, the display
# patches, OGBox's HDR10 framebuffers and its merge of Mesa main of 2026-11-20, Mesa main of 2026-12-22;
# and OGBox's three fixes of how it submits and waits), giving
# fa0787c; built by PS5_Vulkan's build-radv.sh into PS5_Vulkan/.deps/native/radv-psflycast.
# A long build.
PSFlyCast/shell/ps5/build-radv-psflycast.sh

# The title is compiled with the payload SDK fork at 88d6e41 (over the SDK's
# v0.45 release), installed the way the fork's own script does it, in a folder
# that PS5_PAYLOAD_SDK names.
sdk=88d6e41ec7ee7e76d871ff14cd78b5cc4c8e5989
mkdir -p sdk-psflycast sdk-tree
git -C PS5_PayloadSDK archive $sdk | tar -x -C sdk-tree
bash sdk-tree/platform/tools/setup-sdk.sh "$PWD/sdk-psflycast/ps5-payload-sdk" $sdk "$PWD/sdk-psflycast"

# FFmpeg for the game videos.
PSFlyCast/shell/ps5/tools/build-ffmpeg.sh

cd PSFlyCast
PS5_PAYLOAD_SDK=$PWD/../sdk-psflycast/ps5-payload-sdk PS5_VULKAN_DIR=$PWD/../PS5_Vulkan \
    shell/ps5/build.sh                                       # -> build-ps5/dist/PPSA99247
```

PS5_VulkanTemplate's `ps5/tools/bootstrap.sh` does most of the steps above
for its own titles, but it builds PS5_Vulkan's stock driver, which PSFlyCast
does not link, and pins an older payload SDK (611893f) than the title needs.

`build.sh` stops before compiling when a part is missing (the SDK's
compiler, the RADV release archive, the host tool, or `libc.prx`, whose
SHA-256 it checks against the one PS5_Vulkan records) or when the payload
SDK is older than the pin (it looks for the platform layer's
`ps5_localeconv` and `ps5_readlink`). The link (`ps5-link.sh`) then refuses
a title that imports a function no module a title loads exports.

What each version was built with is in
[docs/dev/building.md](https://github.com/Press5elect/PSFlycast/blob/main/shell/ps5/docs/dev/building.md#what-each-version-was-built-with); `BUILD.txt`
in the title's folder names what a build was made from.

## Credits and licences

What is in this build, and whose it is:

| Part | From | Licence |
|---|---|---|
| The emulator | [Flycast](https://github.com/flyinghead/flycast), by flyinghead and contributors | GPL-2.0-or-later |
| The Vulkan driver, and the tool that links and signs the title | Mesa's RADV as ported in [PS5_Vulkan](https://github.com/mihawk-99/PS5_Vulkan) and [PS5_Mesa](https://github.com/mihawk-99/PS5_Mesa), by Mihawk-99 | GPL-3.0-or-later; Mesa under its own licences |
| The title's start-up, link layout and `libc.prx`; the platform layer (heap, guest memory, the libc functions a title lacks) | Mihawk-99's fork of the payload SDK; [ps5-payload-sdk](https://github.com/ps5-payload-dev/sdk) by John Törnblom and contributors | GPL-3.0-or-later |
| USB drive access (`sandbox-elevator.elf` and its client) | The sandbox-elevation example of ps5-native-app-boilerplate, by BlackBearReloaded | GPL-3.0 |
| Network shares | [libsmb2](https://github.com/sahlberg/libsmb2), by Ronnie Sahlberg | LGPL-2.1 |
| Game videos, the Sinden Lightgun's camera | [FFmpeg](https://ffmpeg.org) n9.1 (libavformat, libavcodec, libavutil; H.264, AAC, MP3 and MJPEG decoding only), built from its source by `shell/ps5/tools/build-ffmpeg.sh` | LGPL-2.1-or-later |
| RAR archives (`shell/ps5/third_party/unarr`) | [libunarr](https://github.com/selmf/unarr), by the unarr project, unmodified (RAR reader only) | LGPL-3.0 |
| Texture upscaling (`shell/ps5/third_party/rte`) | RTE by Press5elect, with parts of OGBox by Press5elect, unmodified; with Real-ESRGAN's trained network (BSD 3-Clause), FSRCNN's (Apache 2.0), AMD FSR 1 (MIT) and a port of xBRZ (GPL-3.0) | GPL-3.0-or-later |
| Frame generation, second way: AMD FSR3's optical flow (`shell/ps5/third_party/ps5-framegen`) | [ps5-framegen](https://github.com/Swordpdf/ps5-framegen) by swordpdf, unmodified, with AMD's FidelityFX SDK 2.3.0 shaders | GPL-3.0-or-later; AMD's shaders MIT |
| Frame generation, third way: MihawkGen (`shell/ps5/third_party/mihawkgen`) | [PS5_MihawkGen](https://github.com/mihawk-99/PS5_MihawkGen) by Mihawk, unmodified, with its trained network | GPL-3.0-or-later |
| Upscaling (`shell/ps5/fsr`) | [FidelityFX Super Resolution 1.0](https://github.com/GPUOpen-Effects/FidelityFX-FSR), by AMD | MIT |
| The software renderer's model of the Dreamcast's graphics chip (`core/rend/soft/refsw_*`) | REFSW, by Stefanos Kornilios Mitsis Poiitidis (skmp), from [nullDC-rust](https://github.com/skmp/nullDC-rust) | MIT |
| Achievements | [rcheevos](https://github.com/RetroAchievements/rcheevos), by RetroAchievements.org, as Flycast carries it | MIT |
| The cheat files | [libretro-database](https://github.com/libretro/libretro-database), `cht/Sega - Dreamcast` | CC BY-SA 4.0 |
| The mark, the icon, the start-up animations and their sound, the menu sounds and the home-screen sound | PSFlyCast's own: `shell/ps5/bigpicture.cpp`, `shell/ps5/bigpicture_splash.inc`, `shell/ps5/sce_sys/make-icon.py`, `shell/ps5/sounds/startup.wav` (by Press5elect), `shell/ps5/sounds/make-home-sound.py` | GPL-3.0-or-later |
| Covers, downloaded when PSFlyCast runs | [libretro-thumbnails](https://github.com/libretro-thumbnails/Sega_-_Dreamcast) | |
| Descriptions and release dates, downloaded when PSFlyCast runs | [TheGamesDB](https://thegamesdb.net), with Flycast's own scraper and its key | |

The console's calls for the keyboard on the screen, a USB keyboard and
mouse, the controller's motion sensor and light bar, and variable refresh
are made the way BlackBearReloaded's open projects make them (ProsperoLight,
ProsperoStore, ProsperoTV), which is where I read how; the code here is
PSFlyCast's own. The home-screen sound was encoded to ATRAC9 with
BlackBearReloaded's [ps5-at9-converter](https://github.com/blackbearreloaded/ps5-at9-converter),
a tool: none of it is in the build.

ShadowMountPlus (drakmor, after VoidWhisper's ShadowMount) is what mounts and
starts the title on the console; none of it is in the build either.

The build stack is that of
[PS5_VulkanTemplate](https://github.com/mihawk-99/PS5_VulkanTemplate), by
Mihawk-99: which revisions of PS5_Vulkan, PS5_Mesa and the payload SDK fork
go together, the script that installs the SDK at its pin, and the link's
check for imports that would be null, which `ps5-link.sh` makes the way the
template does. Its tools are under the MIT licence; they build the title
and are not in it.

The achievements themselves, their pictures and the account belong to
[RetroAchievements](https://retroachievements.org), and are asked for when
PSFlyCast runs; none of them comes with it.

Flycast compiles a number of libraries in with it (Dear ImGui, glslang,
libchdr, FreeType, xBRZ, picoTCP and others), and the title links the LLVM
runtime and zlib. `licenses/README.txt` in the title's folder lists every
part, its licence, its source and the revision it was built from, and
`licenses/` holds the licence texts.

The combined app is distributed under the GPL, version 3, with no warranty.
Each release has the complete source of everything in it attached, beside
the ZIP.

This is an independent project, not affiliated with or endorsed by Sony
Interactive Entertainment, Sega or the Flycast project. "PlayStation" and
"PS5" are trademarks of Sony Interactive Entertainment; "Dreamcast" is a
trademark of Sega. Vulkan is a registered trademark of the Khronos Group, and
the RADV port in this title is not a conformant product. Use your own games
and BIOS.
