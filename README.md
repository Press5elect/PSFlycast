<div align="center">

# PSFlyCast
<img width="1280" height="640" alt="psflycast-social-preview" src="https://github.com/user-attachments/assets/0d50a45e-0a0d-43b5-ad65-b2725e4d8a14" />


### A native Flycast port for jailbroken PlayStation 5

[![Latest release](https://img.shields.io/github/v/release/Press5elect/PSFlycast?display_name=tag)](https://github.com/Press5elect/PSFlycast/releases/latest)
[![License](https://img.shields.io/badge/license-see%20release%20notices-blue)](LICENSE)
[![Platform](https://img.shields.io/badge/platform-PlayStation%205-003791)](https://www.playstation.com/)

**Dreamcast · NAOMI · NAOMI 2 · Atomiswave**

[Download](https://github.com/Press5elect/PSFlycast/releases/latest) ·
[User manual](shell/ps5/MANUAL.md) ·
[PS5 technical documentation](shell/ps5/README.md) ·
[Console testing record](shell/ps5/docs/history/console-testing.md)

</div>

---

## What is PSFlyCast?

PSFlyCast is an independent, unofficial PlayStation 5 port of [Flycast](https://github.com/flyinghead/flycast), the multi-platform emulator for Sega Dreamcast, NAOMI, NAOMI 2 and Atomiswave.

It runs as a native homebrew application on a jailbroken PS5. It has its own title on the console's home screen, a controller-first interface, and a Vulkan graphics path powered by a PS5 port of Mesa RADV.

PSFlyCast is a passion project, not a piracy project. It is intended for playing games you own using your own legally created backups.

> **PSFlyCast is not an official Flycast release.** It is not made, maintained or supported by the upstream Flycast developers. Please report PS5-port issues in this repository.

## Supported systems and formats

| System | Supported content formats |
| --- | --- |
| Sega Dreamcast | `.chd`, `.gdi` (including its track files), `.cdi`, `.cue` (with its track files) |
| Dreamcast archives | `.zip`, `.7z` or `.rar` containing a supported disc image |
| NAOMI / NAOMI 2 | `.zip` or `.7z` arcade sets |
| Atomiswave | `.zip` or `.7z` arcade sets |

Compatibility depends on the game, its data, BIOS requirements and emulator settings. A supported file extension does not guarantee that every title will run correctly.

## Highlights

### Built for the PS5

- Native PS5 homebrew title with its own icon and startup presentation.
- Controller-driven interface designed for use from the sofa; a keyboard is not required to navigate the menus.
- Vulkan rendering through RADV, integrated using the [PS5_Vulkan](https://github.com/mihawk-99/PS5_Vulkan) and [PS5_Mesa](https://github.com/mihawk-99/PS5_Mesa) projects.
- DualSense integration, including controller input, rumble and light-gun aiming options.

### Graphics and presentation

- Internal-resolution scaling for higher-resolution rendering.
- AMD FidelityFX Super Resolution 1 (FSR 1) upscaling.
- Anti-aliasing: SMAA, MSAA and SSAA (supersampling).
- CRT and scanline presentation filters.
- HDR10 output and experimental frame-generation options.

These enhancements do not have identical verification status. Some were tested on earlier console builds; others remain experimental or await testing on the latest release. Check the [console testing record](shell/ps5/docs/history/console-testing.md) before treating an option as confirmed on hardware.

### Library and storage

- Game library with search, favourites, hidden entries, play history and cover management.
- Per-game settings and game details.
- Internal storage, USB storage and SMB network shares.
- Extended-storage support was added in v1.4.3; this specific addition had not yet been verified on a console when that release was published.

### Gameplay tools

- Save states and a quick menu available while a game is running.
- Dreamcast VMU and memory-card management.
- Cheats and optional community game patches.
- Cheats downloaded from GameHacking.org for Dreamcast discs, and your own Action Replay or GameShark codes typed in (added in v1.4.5; typed codes not yet run on a console).
- Multi-disc game handling.
- Sinden Lightgun support for the Dreamcast, NAOMI and Atomiswave light-gun games (added in v1.4.4; not yet used with a gun on a console).
- In-app update checking and installation.

Some additional Flycast features, including online services, netplay and RetroAchievements, are present in the code but have not all been confirmed on PS5 hardware. See the technical README and testing history for the exact status.

## Latest release

The latest release is **[v1.4.8](https://github.com/Press5elect/PSFlycast/releases/tag/v1.4.8)** (build 148). Its code was tested on a PS5 as test build 147 before it was published, and works. Measured with it: a game at 99% of full speed with SSAA Ultra (drawn at 6400x4800) and Edge-keeping texture upscaling, the GPU at 70%; Real-ESRGAN was tried too, without figures. **Not** confirmed one by one on a console: the other Anti-Aliasing choices (MSAA 2x above all) and what they cost the GPU, Output Resolution at 1440p and 1080p, and how much less of the processor Windows CE games need.

v1.4.7 (build 140) was tested on a PS5 before it was published, and works. Measured with its test build 138: a game at 100% of full speed over ten minutes with the graphics driver's fixes, and a Windows CE game at 100% over 45 seconds. That game then lost its level while playing, which is corrected in the release. **Not** confirmed on a console: USB drives and trophy notifications on firmware 14.20 to 14.42.

v1.4.6's code was run on a PS5 as test build 136: two games at 100% of full speed at 2160 lines on a 119.88 Hz HDR10 output, one of them a Windows CE game that rewrites large textures. These count as **not** confirmed on a console:

- The exact steps that froze one Windows CE game (its code correction was applied and the game ran at full speed).
- The processor, sound, video and disc drive fixes, one by one, and the rewind's pictures.

Of v1.4.5's changes, only the GameHacking.org cheat download was seen working on a PS5 (on a test build). These still count as **not** tested on a console:

- Action Replay and GameShark codes typed in on the Cheats page.
- The Cheats pages' new rows and Game options on a game's page.
- The faster library, libsmb2 of 14 December, Flycast of 13 December and the texture DMA change.

The v1.4.4 test build (build 121) was run on a PS5 and confirmed as working; of its new parts, the Sinden Lightgun (never used with a gun), going back to the build before an update, the trophy notifications, the variable refresh rate (refused on the console tried), and frame generation's still guard were not recorded as tried.

Earlier releases and test builds have their own console-test history. See [What has run on a console](shell/ps5/docs/history/console-testing.md) for a version-by-version record. Do not assume that every feature listed above or in Flycast's upstream documentation has been validated on PS5.

## Quick start

1. Download the latest release ZIP from [GitHub Releases](https://github.com/Press5elect/PSFlycast/releases/latest).
2. Extract the `PPSA99247` folder from the archive.
3. Copy it to `/data/homebrew/` on your jailbroken PS5, so the final path is `/data/homebrew/PPSA99247/`.
4. Start the title with [ShadowMountPlus](https://github.com/drakmor/ShadowMountPlus) or another launcher that can run titles from `/data/homebrew/`.
5. Put your own games in `PPSA99247/games/` and your own BIOS dumps, where required, in `PPSA99247/bios/`. Scan the library from inside PSFlyCast.

PSFlyCast itself does not require a HEN payload. A jailbroken console and a compatible title launcher are required.

For updating, copy the new `PPSA99247` folder over the existing one. **Do not delete the old folder first**: your games, settings, saves and covers are stored inside it. The in-app updater is also available.

For controller mappings, settings, storage configuration and troubleshooting, read the [user manual](shell/ps5/MANUAL.md). The manual's version header currently refers to v1.3.8, so use the current release notes and testing record for information introduced in later releases.

## Documentation

| Document | What it covers |
| --- | --- |
| [User manual](shell/ps5/MANUAL.md) | Installing, configuring and using PSFlyCast |
| [PS5 technical README](shell/ps5/README.md) | Port architecture, runtime requirements, build process, testing and third-party components |
| [Console testing record](shell/ps5/docs/history/console-testing.md) | What has actually been run on a PS5, by version |
| [PC testing](shell/ps5/docs/dev/testing.md) | Automated tests and their scope |
| [Build notes](shell/ps5/docs/dev/building.md) | Build dependency and revision notes; check the release's component manifest for exact release pins |
| [Release history](https://github.com/Press5elect/PSFlycast/releases) | Version notes and downloadable builds |

## Reporting a problem

Before opening an issue, check whether the behaviour is already documented or listed as untested.

When reporting a problem, include:

- PSFlyCast version and build number (shown in **Settings → About**).
- The game/system involved and a short description of what happened.
- The steps needed to reproduce the problem.
- `flycast-boot.log` from the PSFlyCast title folder. Copy it **before starting PSFlyCast again**, because a new run can replace the log.

Do not attach or link game images, BIOS files, console firmware, decryption keys or other copyrighted material. Do not post account tokens or private configuration files.

## Legal and project scope

- No games, BIOS files, console firmware or decryption keys are included, and none will be provided by this project.
- Use only content you are legally entitled to use. BIOS files should be dumped from hardware you own.
- Requests for copyrighted game downloads, BIOS files, firmware or keys are not welcome in Issues or Discussions.
- PSFlyCast is an independent community project. It is not affiliated with or endorsed by Sony Interactive Entertainment, Sega or the Flycast project.
- Flycast and the other components retain their respective licences. Consult the repository licence and the `licenses/` notices included with each release before redistributing a build.

## Credits

PSFlyCast is built on [Flycast](https://github.com/flyinghead/flycast) and makes use of work from the [PS5_Vulkan](https://github.com/mihawk-99/PS5_Vulkan), [PS5_Mesa](https://github.com/mihawk-99/PS5_Mesa), [PS5_PayloadSDK](https://github.com/mihawk-99/PS5_PayloadSDK), [Crux2](https://github.com/Press5elect/Crux2), and other open-source projects.

The PS5 release includes a component and licence manifest. For precise attribution, source revisions and licence texts, use `licenses/README.txt`, `licenses/components.json` and the files in `licenses/` inside the release package.
