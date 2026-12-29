/*
	PSFlyCast - the front end's own options and state.

	Copyright 2026 Press5elect and the PSFlyCast contributors
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once
#include "ps5_news.h"
#include "cfg/option.h"
#include "ps5_priority.h"	// PS5Priority::SetCurrentThread, for the front end's threads
#include "ps5_thread_layout.h"	// ps5::ThreadLayout, ps5::DriverOwnCore (Settings > System)

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace ps5
{
extern std::string rootDir;		// with a trailing '/'

// What a forwarder (the PS5 Forwarder Format) or anything else that starts the
// title asks for on the command line: `--rom <path or name>` starts that game
// as soon as the library has found the games, and `--exit-after-game` closes
// the title when that game is closed. Both are taken out of the arguments
// Flycast reads, which would take the value for a game of its own.
struct LaunchRequest
{
	std::string rom;
	bool exitAfterGame = false;
};
extern LaunchRequest launchRequest;
extern bool elevated;			// the sandbox was left (USB drives, /data)
// Gives what the title heap freed back to the direct memory the GPU and the emulator share, and
// writes the heap's figures to the boot log with `why` (after a game; ps5_main.cpp, after Crux2).
void trimHeap(const char *why);
// Frame pacing, "Sync to display": the display's refresh paces the game, and
// the sound follows it by resampling a little faster or slower (ps5_audio.cpp).
// Off, the sound keeps its exact rate, and now and then a frame is shown twice
// or the game waits for the sound. A setting, and a game can have its own.
extern config::Option<bool> SyncToDisplay;

// "Upscaling": how the game's picture is stretched to the screen when it is
// rendered smaller: the emulator's own filter, or FSR 1 at one of two
// sharpnesses (ps5_fsr.cpp). A setting, and a game can have its own. The
// last two are picture filters instead: the picture is not upscaled by FSR
// but drawn through a filter (ps5_crt.glsl.h), at any size. The values are
// saved in users' settings: they keep their meaning.
enum
{
	UpscalingOff,
	UpscalingFsr,			// 1: no longer offered (nearly the same as Soft, and is Soft now)
	UpscalingFsrSharp, UpscalingFsrSoft,
	UpscalingScanlines,		// 4: the game's 240 or 480 lines, as a tube draws them
	UpscalingCrt,			// 5: and the tube's mask, glow and darker corners
	UpscalingSharpBilinear,	// 6: each texel grown by the whole number of times it fits, only the steps blended
	UpscalingNis,			// 7: NVIDIA Image Scaling
	UpscalingCas,			// 8: AMD's Contrast Adaptive Sharpening, which scales as well
};
extern config::Option<int> Upscaling;
// The picture's look, drawn with whatever the Upscaling is: the sharpening of
// NIS (0 soft, 1 normal, 2 sharp), film grain (0 off, 1 light, 2 medium,
// 3 strong) and the colours in per cent (100 is as the game made them).
// Settings, and a game can have its own (ps5_fsr.cpp).
extern config::Option<int> Sharpening;
extern config::Option<int> FilmGrain;
extern config::Option<int> Brightness;
extern config::Option<int> Contrast;
extern config::Option<int> Saturation;
extern config::Option<int> Gamma;
// The memory card screens in a game, in per cent of their usual size.
extern config::Option<int> VmuScreenSize;
// What fills the bars beside (or above) a picture that does not fit the screen (ps5_border.cpp): 0 black,
// 1 the picture's own light (blurred), 2 a gradient in the interface's colour, 3 a picture of your own
// (<root>/borders/<game ID>.png, else default.png), 4 the picture carried on past its edges.
extern config::Option<int> SidePicture;
// Care for an OLED screen: 0 off, 1 the picture and the interface move a few pixels in a slow loop,
// 2 as 1, and the library dims when nobody presses anything (then shows a moving mark).
extern config::Option<int> OledCare;
// The loop's current offset in screen pixels for a screen this many pixels high (0 when off).
void oledShift(int screenHeight, int& x, int& y);
// Game videos in the library: 0 off, else the sound's volume in per cent (a video with no sound plays on).
extern config::Option<int> GameVideoVolume;
extern config::Option<bool> GameVideos;
// Where the VMU's beeps are heard with "VMU sounds": 0 the TV, 1 the controller's speaker, 2 both.
extern config::Option<int> VmuSoundOutput;
// The Dreamcast microphone's volume, in percent of the DualSense microphone's (ps5_audio.cpp).
// A setting, and a game can have its own.
extern config::Option<int> MicVolume;
// "Frame generation": pictures made in between the game's own (ps5_framegen.cpp).
// 0 off, 1 light, 2 full.
extern config::Option<int> FrameGeneration;
extern config::Option<int> FrameGenMethod;
extern config::Option<bool> FrameGenDebug;
// Fast forward: how fast the game may run, in times its own speed (0 for as
// fast as it can, as before; ps5_timing.cpp holds the frames back), and
// whether its sound plays meanwhile, quieter and with what cannot keep up
// left out (ps5_audio.cpp). Settings, the same for every game.
extern config::Option<int> FastForwardSpeed;
extern config::Option<bool> FastForwardSound;
// Whether the emulated sound chip should still make sound while fast
// forward is on (core/hw/aica/sgc_if.cpp asks): the setting above.
bool fastForwardSound();

extern std::vector<std::string> usbDirs;	// game folders found on USB drives and extended storage
// The drives that are there, outside the console's own storage: USB drives (/mnt/usb0-7), then
// extended storage (/mnt/ext0, /mnt/ext1: an M.2 drive or a USB drive set as extended storage).
// Only outside the sandbox (USB drives on); empty inside it.
std::vector<std::string> externalDrives();
// The USB drives among them (/mnt/usb0-7): what "on a USB drive" writes to (logs, texture dumps),
// which keeps those writes off extended storage, the console's own M.2 drive among it.
std::vector<std::string> usbDrives();

// <root>/frontend.cfg: what the library looks like and what it may do.
struct Options
{
	int view = 0;			// 0 shelves, 1 grid, 2 list
	bool covers = true;		// download missing covers
	bool usb = false;		// leave the sandbox at start to read USB drives
	bool discDrive = false;	// a USB CD or DVD drive: leave the sandbox at start to read it (ps5_disc.cpp)
	int discSpeed = 2;		// its speed: 0 quiet (8x a CD), 1 normal (24x), 2 as fast as it goes
	bool ramCache = true;	// read a network game whole into memory before it starts
	bool netBuffers = true;	// large send and receive buffers on a network share's connection (ps5_libc.cpp)
	// Settings > System > Logs (ps5_diag.h; read at start, so a change takes effect at the next start):
	bool logs = true;		// the boot log and Flycast's own log are written at all
	int logPlace = 0;		// where: 0 PSFlyCast's folder, 1 the first USB drive that can be written to
	int logSync = 1;		// forced onto the drive: 0 every 2 s, 1 every 15 s, 2 only when PSFlyCast ends, 3 kept in memory
	int source = 4;			// the library filter last open: 0 console, 1 USB, 2 share, 3 disc drive, 4 all
	int startPage = 0;		// the first place on start: 0 Home, 1 the Library
	bool classicUi = false;	// the Settings as before the new interface (frontend.cfg only: classic_ui = 1)
	int outputLines = 2160;	// the lines of the picture handed to the console: 2160, 1440 or 1080 (from the next start)
	int presetLines = 2160;	// the outputLines the Supersampling preset in the Settings was last fitted to
	bool hz120 = true;		// take the display's 119.88 Hz mode where it has one
	bool groupDiscs = true;	// the discs of one game are one entry in the library
	bool showHidden = false;	// hidden games are listed after all, dimmed
	bool rewind = false;		// a game's last minutes are kept, to go back into (ps5_rewind.cpp)
	int splash = 1;			// the start-up animation, before the library: 0 none, 1 one by chance, 2 and up that one
	int splashLast = -1;	// the one shown the last time: chance does not show it again
	bool splashSound = true;	// and its sound
	bool menuSounds = true;		// a sound for moving, choosing and going back
	bool lightBar = true;		// each pad's light bar in its player's colour
	// The DualSense in the menus (from OGBox 1.0.0): a short buzz when something is refused and
	// when a game starts, and Circle to choose with Cross to go back (the games' own buttons stay).
	bool menuVibration = true;
	bool circleConfirms = false;
	// The quick menu's entries as arranged with Triangle (from OGBox 0.0.7): for each of its kinds
	// (bigpicture.cpp's QuickKinds), its place * 2 + 1 when hidden; -1 where it has not been moved.
	static constexpr int QuickKinds = 17;
	int quickPlace[QuickKinds] = { -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1 };
	// Settings pinned to the Settings home (a row's label and its category, as bigpicture.cpp's
	// pinId hashes them): 0 where there is none. The most that fit on the card.
	static constexpr int Pins = 8;
	int pins[Pins] = { 0, 0, 0, 0, 0, 0, 0, 0 };
	bool usbInput = true;		// a USB keyboard and mouse are the Dreamcast's
	// The Sinden Lightgun (docs/dev/sinden-lightgun.md; never run on a console with a gun yet): the
	// player whose light gun it aims (0 none, 1 player 1, 2 player 2; leaves the sandbox at start,
	// read from the next start), the white border drawn round the game's picture for its camera to
	// find (per cent of the screen's height), and the title's own calibration, added to the gun's
	// own: ten-thousandths of the picture's width and height, positive to the right and down.
	int sinden = 0;
	int sindenBorder = 3;
	int sindenOffsetX = 0, sindenOffsetY = 0;
	bool vrr = true;			// ask the display for variable refresh (from the next start)
	bool updateCheck = true;	// a release's build asks GitHub for a newer one as it starts
	// The graphics driver (Settings > System, PlayStation 5; Crux2's lessons):
	// its command recording on a thread of its own (RADV_THREADED_RECORDING,
	// from the next start), how long a wait for the GPU checks in a loop and
	// then sleeps between checks (RADV_PS5_WAIT_SPIN_US and _SLEEP_US, from the
	// next start; 1500 and 1000 are the driver's own), and how many frames may
	// wait for the screen (vulkan_context.cpp, at once). Off and the driver's
	// own until the console has shown what they do for PSFlyCast.
	bool threadedRecording = false;
	int gpuWaitSpinUs = 1500;
	int gpuWaitSleepUs = 1000;
	bool shortQueue = false;
	// The console's pop-up notices (USB drives without elfldr, a crash). Off:
	// they are lines of flycast-boot.log only. No setting; frontend.cfg has it.
	bool notifications = false;
	// The interface's look (bigpicture.cpp): which skin, its accent colour
	// (0: the skin's own), what moves behind the screens (0: the skin's own)
	// and how much the interface itself moves (0 all of it, 1 less, 2 none).
	int skin = 0;
	int accent = 0;
	int backdrop = 0;
	int motion = 0;
	// Accessibility: the interface's size in percent (70 to 130), black behind
	// the screens with brighter text, and blue and orange where green marks good.
	int uiScale = 100;
	bool highContrast = false;
	bool colourBlind = false;
	// Which of the port's own defaults were already written over the settings
	// an earlier build saved: 1 native depth interpolation on (build 18), 2 a
	// rumble pack in the controller's second slot (build 19), 3 UPnP off
	// (build 40), 4 the Dreamcast's language from the console's (build 41),
	// 5 build 42's new options written to emu.cfg.
	int defaults = 0;
};
Options& options();
// The lines PSFlyCast draws for: outputLines as it was when it started.
int screenLines();
void loadOptions(const std::string& dir);
void saveOptions();

// The root as the user reaches it over FTP.
std::string shownRoot();
// A path saved under another run's root (/app0 in the sandbox, the title's real
// folder outside it), under this run's.
std::string underRoot(const std::string& path);

// Looks for game folders on the USB drives again and sets the folders the
// library scans (a drive plugged in after the start). The scanner must not be
// running.
void rescanUsb();
// The folders chosen in Settings > Games and saves > Folders changed (ps5_folders.h): Flycast is
// handed them again. The library is looked through again by the caller.
void applyFolders();

namespace smb
{
// Reads <root>/network.cfg (and writes a template when there is none).
void loadConfig();
// The folders it names, as smb://server/share/folder.
std::vector<std::string> gameFolders();
bool isNetworkPath(const std::string& path);
// Changed from Settings > Library > Network, and written to network.cfg: a folder (as typed,
// server/share/folder; false with the reason), removing one (its name), the account.
bool addFolder(const std::string& typed, std::string& why);
std::string removeFolder(size_t index);
void setUser(const std::string& user);
void setPassword(const std::string& password);
std::string user();
bool hasPassword();

// A network game is about to be loaded. Until endLoad(), and with the
// "load into memory" option on, each of its files is read whole into memory
// when it is opened and the share is not needed after that; with the option
// off the files are read from the share as the game asks for them. Also
// forgets that a share did not answer a moment ago: the user asked again.
void beginLoad();
void endLoad();
// A local game is starting: the last network game's images, kept in memory for a restart, are let go.
void forgetImages();
// The user gave up: the read in progress stops at its next piece.
void cancelLoad();
// Forgets that a share did not answer a moment ago (before a scan the user
// asked for).
void retryNow();
// The SMB servers on this console's network (its /24): those that answer on port 445, with the
// name a NetBIOS node status gives, as OGBox finds them (OGBox by Press5elect). Takes about 2 s:
// call it off the interface's thread.
struct FoundServer
{
	std::string ip;
	std::string name;	// empty when the server gave none
};
std::vector<FoundServer> findServers();
// Memory card backups: on by default, and only when a share is in network.cfg.
extern config::Option<bool> CardBackup;
// Where they go: smb://server/share/PSFlyCast/Memory cards on the first games folder's share; empty without a share.
std::string backupFolder();
// Writes one file there (the folders are made); false with the reason.
bool putFile(const std::string& folder, const std::string& name, const void *data, size_t size, std::string& why);
// Whole files on a share, for the memory cards kept in sync (ps5_card_sync.h). Each is false with
// the reason when the share does not answer or refuses.
// The files (not folders) in a folder.
bool listFiles(const std::string& folder, std::vector<std::string>& names, std::string& why);
// Whether a file is there, its size and its time (Unix seconds); true when the share answered,
// whether or not the file is there.
bool fileInfo(const std::string& path, bool& exists, u64& size, s64& mtime, std::string& why);
// A whole file, up to limit bytes.
bool getFile(const std::string& path, std::vector<uint8_t>& data, size_t limit, std::string& why);
// One file written whole or not at all: beside it first, then put in its place.
bool storeFile(const std::string& folder, const std::string& name, const void *data, size_t size, std::string& why);
// A folder and the ones above it.
bool makeFolder(const std::string& folder, std::string& why);

// What the share is doing, for the screen: "Waiting for the network share
// (12 s)" while a request has had no answer for a while (a NAS waking its
// disks), "Loading into memory ..." with the part done. Empty text when idle.
struct Status
{
	std::string text;
	float progress = -1.f;		// 0..1, or -1 when there is none to show
};
Status status();
// How many times a share could not be reached or stopped answering, since the
// start: a scan during which it grew did not see everything.
unsigned failures();
// What went wrong last (also a folder that could not be listed on a share
// that answers), since clearError().
std::string lastError();
void clearError();
// Whether a TCP port at an IPv4 address takes a connection within waitMs: 0
// yes, -1 no answer in that time, else the errno of the attempt.
int tcpAnswers(const std::string& ip, int port, int waitMs);
}

namespace net
{
// The console's HTTP client (ps5_covers.cpp), one request at a time. A GET
// into memory (up to 8 MB): the HTTP status, or -1 when the request could
// not be made (lastError() then has the system's code, 0 for "not connected").
int get(const std::string& url, std::vector<uint8_t>& out, unsigned seconds = 20);
// Any request, with headers and a body; the answer's body whatever its status (up to 64 KiB
// for one that is not 2xx: a service's reason, or a check that stands in for the page).
int request(const char *method, const std::string& url, const std::vector<std::pair<std::string, std::string>>& headers,
		const std::string& body, std::vector<uint8_t>& out, unsigned seconds = 30);
// A GET into a file, for something large. progress hears how much has
// arrived and stops the download by returning false. The HTTP status, -1 as
// above, or -2 when progress stopped it; the file is there only on success.
int download(const std::string& url, const std::string& file, const std::function<bool(uint64_t)>& progress);
int lastError();
// This console's address on its network ("192.168.1.23"), or empty.
std::string localAddress();
// What every request says it comes from: "PSFlyCast/1.2.0 (PlayStation 5)
// Flycast/2.5".
std::string userAgent();
// A game is being unloaded (true, until false): the pictures its achievements
// still wait for are refused at once. Flycast's achievements wait for every
// request they have queued before a game is let go, on the interface's
// thread, and each picture may take seconds on a slow link. What matters,
// an achievement earned, is posted, not fetched, and still goes out.
void gameEnding(bool ending);
}

namespace gamehacking
{
// Cheats from GameHacking.org for a Dreamcast game (ps5_gamehacking.cpp): asked for in the
// background, when its player asks; nothing is sent otherwise. From the running game's Cheats
// page, or from a game's details in the library (no game needs to run).
struct Game
{
	std::string fileName;	// the disc's file name: what the answers are kept for
	std::string path;		// its image (its header is read from it when it is not running)
	std::string title;
	std::string gameId;		// Flycast's ID for it, where known: its chosen cheat file is kept under it
	bool running = false;	// the running game (its header is in memory; a file made is loaded)
	bool local = false;		// on the console's own storage: its header is read at once, not by the download
};
// The running Dreamcast game; an empty fileName when none.
Game running();
// Download: the file made for this disc before when there is one (no request), else the site is
// asked. Update: the site is asked again for the page the cheats came from.
void start(const Game& g);
void update(const Game& g);
// Whether cheats were downloaded for this disc before (the row is then Update).
bool downloaded(const Game& g);
// When several pages fit the disc as well, only pages of other versions were found, or the page
// that fits has no codes: them, to choose from ("A Game (USA) (fits: version 1.000, usa)");
// choose() downloads one.
std::vector<std::string> choices(const Game& g);
void choose(const Game& g, size_t index);
// Whether a download is under way; what it is doing or how it ended, for the game's Cheats page.
bool busy();
std::string note(const Game& g);
// The last file's codes that could not be made cheats, each with why.
std::vector<std::string> notUsable(const Game& g);
// When one has ended with codes, on the interface's thread: they are made cheats and saved as
// "GameHacking - <title>.cht" in <root>/cheats (another name when a file of that name was changed
// since it was written here), and the file chosen for the game. Its name, or empty.
std::string finish(const Game& g);
// The game's ID read from its header by its last download (for a game not started yet), or empty.
std::string learnedId(const Game& g);
}

namespace update
{
// Updating the title from the project's releases on GitHub (ps5_update.cpp).
enum class Phase
{
	Idle,			// nothing asked yet
	Checking,		// asking GitHub
	UpToDate,		// the newest release is not newer than this build
	Available,		// it is
	Downloading, Verifying, Unpacking, Swapping,	// install(), in this order
	Installed,		// in place: it starts the next time the title is opened
	Failed,			// error says why
};
struct Status
{
	Phase phase = Phase::Idle;
	std::string latest;					// the newest release's tag, "v1.0.2"
	std::vector<std::string> notes;		// what it changed, from its notes: a few short lines
	// What's new: the notes of every release newer than this build, newest first (Available); the
	// newest release's own when none is newer (UpToDate: what an update just brought).
	news::News news;
	uint64_t size = 0, done = 0;		// its ZIP: the size, and how much has arrived
	std::string error;
	bool restored = true;				// Failed: the title's files are as they were
	// Verifying, Swapping, Installed, Failed: goBack()'s, not an update's (latest is then the
	// kept version's name).
	bool back = false;
	// The version kept from before the last update, which goBack() puts back: "v1.4.2 (build
	// 110)", and its files' bytes; "" when none is kept whole, or it was kept by another build.
	std::string previous;
	uint64_t previousBytes = 0;
};
Status status();
// Reads which build this is, deletes what the last update left once the new
// version has started, and, in a release's build with the option on, asks
// GitHub in the background. Called once, at the start.
void init();
// "v1.0.1, build 39", or "Test build 40, after v1.0.1"; whether it is a
// release's build; and the release it is compared with, "v1.0.1".
std::string thisBuild();
bool isRelease();
std::string thisVersion();
// Each returns at once and works in the background; status() follows it.
void check();
void install();		// the newest release, whether or not it is newer
void cancel();		// a download or an unpacking; not the last step
// The newest release is not offered at start-up again.
void skip();
// True once, when the check at start-up found a newer release that was not skipped.
bool offerAtStart();
// Puts back the version kept from before the last update (Status::previous), in the background:
// its files are checked against the SHA-256 they were kept with (Verifying, back), then put in
// place as an update's are (Swapping), with the same recovery when it is cut short. Installed:
// it starts the next time the title is opened, and this version is not offered at the start.
// Failed: error says why; a kept copy that is not as it was kept is refused, and removed.
void goBack();
// True once, at the first start after an update, when the check at start-up
// found that this is the newest release: its notes say what the update brought.
bool whatsNew();
}

namespace sound
{
// The interface's sounds (ps5_audio.cpp), through a port of their own that
// is closed before a game opens the emulator's.
// The start-up sound, <root>/sounds/startup.wav (16-bit PCM): from a moment
// of it, at a loudness (1 as recorded). Returns at once; nothing happens
// without the file. stopStartup ends it within a few hundredths of a second.
void playStartup(float fromSeconds, float gain);
void stopStartup();
// The start-up sound's shape, for the animation that draws it: `count` values
// (-1 to 1) from the moment `seconds` of it, each the mean of four samples,
// begun where the sound next rises through zero so that the shape stands
// still. Zeros, and false, while the file is not read; prepareStartup reads
// it without playing it (playStartup reads it too). Returns at once.
void prepareStartup();
bool startupWave(double seconds, float *out, int count);
// The menu's sounds, when they are on (Options::menuSounds).
enum class Cue { Move, Select, Back, Tab, Open, Refuse, Count };
void cue(Cue which);
// Sound from a video (ps5_video.cpp), mixed with the rest: interleaved 16-bit
// samples at any rate, played as they arrive. At most two seconds are kept.
void pushStream(const short *samples, size_t frames, int channels, int rate, float gain);
void clearStream();
// Everything ends and the port is closed; returns when it is.
void close();
}

// Game videos (ps5_video.cpp): the video of a game in the library, played where its cover is.
namespace video
{
// Whether videos can be played at all.
bool available();
// The video file for a game, "" when it has none (looked for on a thread of its own: the
// answer comes with a later call). `stem` is the game's file name without its extension, `title` its title.
std::string find(const std::string& stem, const std::string& title, const std::string& gamePath);
// Asks for a file to be played; call every frame it is shown, or it stops.
void play(const std::string& path, bool loop, float volume);
// The newest picture as an interface texture, nullptr before the first. Also keeps the sound going.
void *picture(int& width, int& height);
bool ended();
void stop();
// Once a frame from the interface: a video no one asked for is ended.
void frame();
std::string status();
}

namespace perf
{
// How fast a game really runs (ps5_perf.cpp). One of a game's presents:
// `fresh` when it is a new picture of the game's, `made` when what it shows
// was made by frame generation.
void present(bool fresh, bool made);
void init();	// once, at start
// For the frame-rate overlay: the emulated machine's speed in percent, the pictures a second the
// game drew, those shown, and those of them made by frame generation.
struct Numbers
{
	bool counted = false;	// a second was counted
	double speed = 0, game = 0, shown = 0, made = 0;
	double cpu = -1, gpu = -1;	// percent: the busier of the emulator's and the renderer's thread; the graphics chip. -1: not known
};
Numbers numbers();
// Whether the game ran under 95% of full speed in the last second counted
// (not in fast forward, not while a menu is open): its frames come late.
bool behind();
}

namespace usb
{
// A USB keyboard and a USB mouse as the Dreamcast's (ps5_usbinput.cpp).
// Loads the system's modules for them and for the keyboard on the screen:
// called once, before the sandbox is left.
void preload();
// Reads them: once a frame, with the pads.
void poll();
// As a game starts: the keyboard and the mouse that are connected take the
// first ports no pad has (taken: a bit for each port a pad is in).
void plugPorts(uint32_t taken);
// "keyboard", "mouse", "keyboard and mouse", or empty.
std::string text();
}

namespace ime
{
// Text from the console's own keyboard on the screen (ps5_ime.cpp). open
// shows it, and is false when it cannot be shown; poll says each frame how
// it stands, and once Accepted or Cancelled (then Idle again); text is what
// was last accepted.
enum class State { Idle, Open, Accepted, Cancelled, Failed };
// What is typed: any text; a name (no capital put at its start, nothing
// learned from it); or a password (shown as dots too).
enum class Kind { Text, Name, Password };
bool open(const std::string& title, const std::string& placeholder, const std::string& value, size_t maxLength,
		Kind kind = Kind::Text);
State poll();
const std::string& text();
// The keyboard opened last was asked for a password, and the console only
// opened its plain one: what is typed can be read on the screen.
bool plain();
// A password that was accepted is not kept here once it has been taken.
void forget();
}

// Variable refresh was asked for and the output took it (vulkan_context.cpp
// sets it): a frame is shown when it is ready, and the sound paces the game.
extern bool variableRefresh;
// PSFlyCast starts again once it has closed, instead of going back to the
// console's home screen (after an update).
extern bool restartOnExit;

namespace covers
{
// Asks for <root>/covers/<base>.png to be downloaded if it is missing. The
// game's title is tried as well, for a file named in another way.
void request(const std::string& base, const std::string& title = "");
// Bumped whenever a cover arrives or is changed, so cached look-ups are redone.
unsigned generation();
// The covers folder was changed: every cover is looked for again.
void folderChanged();
// "Downloading covers (3 left)" or empty.
std::string status();

// Another cover for a game ("Change cover" in its details). The collection
// keeps three pictures under a game's name: its box art, its title screen and
// a moment of play. Each is downloaded once, into <root>/covers/.choices.
enum { Boxart, Title, Snap, PictureCount };
struct Alternatives
{
	enum State
	{
		None,		// not asked for
		Waiting,	// asked for: its download is to come, or is running
		Found,		// file is the picture
		Missing,	// the collection has none under this name
		Failed,		// it could not be asked: error says why
	};
	State state[PictureCount] = { None, None, None };
	std::string file[PictureCount];
	std::string error;		// "Could not download: the console is not connected to a network"
};
// Asks for the three, on the worker the covers are downloaded on; returns at
// once. Those already there are not asked for again, those that failed are.
void fetchAlternatives(const std::string& base);
// How that stands.
Alternatives alternatives(const std::string& base);
// What a game's cover is: the one PSFlyCast finds by itself, one of the three
// that was chosen, or a picture the user put in <root>/covers.
enum { Automatic = PictureCount, Own, ChoiceCount };
int current(const std::string& base);
// The user's own picture for a game, where it is now (in <root>/covers, or
// put aside in covers/.yours while another choice has its place); empty when
// there is none.
std::string ownFile(const std::string& base);
// Makes a choice the game's cover: the picture is written to
// <root>/covers/<base>.png, where the library looks. `from` is the game whose
// downloaded pictures are used (a set's discs share one disc's). The user's
// own picture is never deleted: it is put aside, and Own puts it back. False
// when the picture is not there or a file could not be written.
bool choose(const std::string& base, int choice, const std::string& from);
}

namespace library
{
// What the library keeps about each game beside the game itself
// (ps5_library.cpp, <root>/data/library.txt), by the game's path.
struct Entry
{
	bool favourite = false;
	bool hidden = false;
	uint64_t seconds = 0;		// played, the emulator running
	int64_t lastPlayed = 0;		// Unix time; 0 for never
};
Entry entry(const std::string& path);
// For every path given: a game on several discs is one game.
void setFavourite(const std::vector<std::string>& paths, bool on);
void setHidden(const std::vector<std::string>& paths, bool on);
// Bumped whenever a favourite or a hidden game changes, so the lists are made again.
unsigned generation();

// The play clock. playing() names the game being started; tick(), once a
// frame, counts the time the emulator runs (not the quick menu's, nor the
// Settings') to it. It is kept when the game is paused or stopped and every
// minute meanwhile, for a title closed from the console's home screen.
void playing(const std::string& path);
void tick();
void flush();
// Adds to a game's time played, and says when it was last played.
void played(const std::string& path, uint64_t seconds, int64_t when);

// The covers PSFlyCast itself put in <root>/covers. coverPut says the file
// now there for a game is one of them (which: "auto" for a download, or the
// picture chosen); coverGone that it no longer is. coverOurs is which it is,
// and empty when the file there is not the one that was put: the user's own.
void coverPut(const std::string& base, const std::string& which);
void coverGone(const std::string& base);
std::string coverOurs(const std::string& base);
}

namespace games
{
// The ID Flycast gave a game when it last ran (a disc's product number, an
// arcade board's game name): its own options and its cheats are kept under
// it. Empty for a game that has not been started yet (data/game-ids.txt).
std::string knownId(const std::string& path);
// The ID read from a game's disc before it ran (a GameHacking.org download reads it): kept as
// knownId until the game runs and Flycast gives its own.
void learnedId(const std::string& path, const std::string& id);
// The game about to start loads this state slot as it starts (0-based); -1
// for none. One start only.
void loadStateAtStart(int slot);
// The game about to start starts from its beginning: the state "Auto load
// state" would resume from is left alone. One start only.
void startFresh();
// Whether a Dreamcast BIOS file is in <root>/bios (else the built-in one runs).
bool biosFound();
void init();
}

namespace drawdist
{
// "Object draw distance" (ps5_drawdist.cpp): the Sonic Adventure games' objects
// from further away, for the games that have ps5.drawdist over 100 in their
// section of emu.cfg.
void init();
}

namespace patches
{
// Game patches, apart from cheats (ps5_patches.cpp): a 16:9 picture
// ("widescreen") and 60 frames a second ("60fps"), for the games
// <root>/patches/patches.txt has them for.
void init();
// Whether there is a patch of this kind for a game file, and the entry it is
// ("Grandia II [NA]").
bool has(const std::string& fileName, const char *kind);
std::string label(const std::string& fileName, const char *kind);
// Where its switch is kept: this entry of the game's section of emu.cfg.
std::string optionKey(const char *kind);
}

namespace memsearch
{
// Find in memory (ps5_tools.cpp): the classic cheat search over the running
// game's main memory. Addresses are offsets from its start; the console shows
// them as 8C000000 and up.
enum Compare { Equal, NotEqual, Greater, Less, Changed, Unchanged, Increased, Decreased, CompareCount };
const char *compareName(Compare how);
bool compareNeedsValue(Compare how);
void setSize(int bytes);	// 1, 2 or 4; ends the search
int size();
void begin();
bool searching();
void narrow(Compare how, u32 value);
u64 count();
int steps();
struct Result
{
	u32 address, value, previous;
};
std::vector<Result> results(size_t most);
u32 read(u32 address, int bytes);
void write(u32 address, int bytes, u32 value);
// A value held where it is, written again at every vertical blank.
bool frozen(u32 address, int bytes);
void freeze(u32 address, int bytes, bool on);
int frozenCount();
void unload();
// The GameShark code that sets a place to a value ("00123456 00000063").
std::string gameSharkCode(u32 address, int bytes, u32 value);
std::string addressText(u32 address);
void init();
}

namespace speedrun
{
// The speedrun timer (ps5_tools.cpp), per game: <root>/data/splits/<game id>.txt.
struct Split
{
	std::string name;
	std::string when;	// "0x8C07A3B4 u8 == 2", or empty: by hand
	s64 best = -1;		// the personal best's time at this split, in ms from the start
	s64 gold = -1;		// the fastest this segment was ever done, in ms
	s64 time = -1;		// this run's time at it, or -1
};
enum State { Idle, Running, Finished };
void init();
void unload();
void startOrSplit();
void undo();
void skip();
void reset();
void markPractice(const char *why);
State state();
s64 elapsed();
size_t current();
bool practice();
const std::string& practiceReason();
std::vector<Split>& splits();
bool loaded();
// A run is on, or the game has splits: else both stick clicks start one only when they are held.
bool inUse();
int clockMode();	// 0 game time, 1 real time
void setClock(int mode);
bool shown();
void setShown(bool on);
void addSplit(const std::string& name);
void removeLast();
void setWhen(size_t index, const std::string& condition);
const std::string& startWhen();
void setStartWhen(const std::string& condition);
void forgetBest();
bool validCondition(const std::string& condition);
std::string timeText(s64 ms);
std::string deltaText(s64 ms);
// The timer on the picture, at the top right.
// Whether there is one now; its time, the line under it, and 1 when ahead or -1 when behind.
bool osd(std::string& time, std::string& line, int& tone);
}

namespace mods
{
// Mods (ps5_mods.cpp): text files in <root>/mods that change a game a feature
// at a time. A feature is a switch among the game's options, kept in the
// game's section of emu.cfg under its key.
struct Entry
{
	const char *key;
	const char *label;
	const char *description;
};
void init();
// The features of the mods that are for a game file.
std::vector<Entry> forFile(const std::string& fileName);
// "2 mods, 1 problem (boot log, "mods:")", or empty when there are none.
std::string summary();
}

namespace cheats
{
void init();
// For the library, where no game is running. The cheats a file has, by their
// descriptions, in the file's order.
std::vector<std::string> descriptions(const std::string& file);
// The file chosen for a game: a name, "-" for none by choice, or empty when
// nothing was chosen (the closest name is then used when the game starts).
std::string chosen(const std::string& gameId);
// The closest-named file for a game's file name, or empty.
std::string closest(const std::string& gameFileName);
// Chooses a file for a game (empty: none); which cheats are on starts again, unless it is the
// file already chosen (an update of it).
void choose(const std::string& gameId, const std::string& name);
// Which cheats are on, by description.
std::vector<std::string> enabled(const std::string& gameId);
void setEnabled(const std::string& gameId, const std::vector<std::string>& on);
// The .cht files in <root>/cheats, best match for the running game first. Kept while the folder
// is unchanged (at most 30 s); forgetRanking() after writing a file there.
std::vector<std::string> candidates(const std::string& gameFileName);
void forgetRanking();
// Loads the running game's cheats if none are loaded: its own saved copy,
// else the best match. Called when a game starts.
void autoLoad();
// Loads the named file from <root>/cheats (empty: none) for the running game, and its typed codes
// after it; the cheats that were on stay on when it is the file already chosen (an update of it).
void select(const std::string& name, bool keepOn = false);
// An Action Replay / GameShark code typed in, named, for the running game: kept in its list of
// typed codes (<root>/data/cheats/<game id>.codes), read by Flycast's own reader of these codes into
// a cheat file added after whichever file is chosen (that file is never changed), and loaded at once
// with the cheats that were on still on. The name is made one of its own (" (2)"); false, with why,
// when the code was not added.
bool addCode(std::string& name, const std::string& code, std::string& why);
// The names of the game's typed codes, in the order they were added.
std::vector<std::string> typedNames(const std::string& gameId);
// The code as typed, its 8-digit groups one space apart; empty when it is not whole groups.
std::string normalCode(const std::string& typed);
// The file the running game's cheats came from.
std::string current();
// Adds a cheat that sets a place in memory to a value to the game's own file
// of found cheats ("Found - <title>.cht" in <root>/cheats), which Find in
// memory makes; returns the file's name, or empty when it could not be written.
std::string addFound(const std::string& description, unsigned address, int bytes, unsigned value);
// Saves which cheats are on, in <root>/data/cheats/<game id>.txt.
void saveStates();
}
}
