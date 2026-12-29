/*
	PSFlyCast - a Big Picture style, controller-only interface.

	Copyright 2026 Press5elect and the PSFlyCast contributors
	SPDX-License-Identifier: GPL-2.0-or-later

	Layout, in units of 1/1080 of the screen height:
	  top bar    0..96     the app, the tabs (L1 / R1), the clock
	  content    96..1008  the library (hero + shelves) or the settings
	  hint bar   1008..1080  what each DualSense button does here
	The tabs are where the games come from - Internal (the title's own games
	folder), USB (when USB drives are on) and Network (the SMB folders of
	network.cfg) - and Settings. Internal and USB games are scanned at the
	start; network games come from the list the last scan saved
	(data/network-games.txt), so that looking at the library does not wake a
	NAS: the share is asked when the Network tab is opened with no list yet,
	with Square on that tab, and when one of its games is started.
	The library has three views (OPTIONS switches): shelves under a hero, a
	compact grid, and a list with the focused game's details beside it.
	The loading screen shows the game and, for a network game, what the share
	is doing (ps5_smb.cpp): waiting for an answer, or reading into memory.
	Triangle opens a game's details: its description (Flycast's scraper, from
	TheGamesDB), and what can be done before it starts - play, start from a
	saved state, options of its own (Flycast's per-game settings), cheats - and
	Manage: whether it is a favourite or hidden, its cover, and how long it was
	played (ps5_library.cpp keeps these, in data/library.txt).
	The mark in the top bar is a disc made of one spiral line, turning
	clockwise; a picture of the user's own, <root>/logo.png, is shown in its
	place. The start-up animations (drawSplash; four, one each start) end with
	the mark and the name where the top bar has them.
	The quick menu slides in from the right over the paused game; its Cheats
	page lists the game's cheats (shell/ps5/ps5_cheats.cpp). Fast forward is
	Flycast's own, from the quick menu or a button of the pad.
*/
#include "bigpicture.h"
#include "ps5_pad.h"
#include "ps5_texdump.h"
#include "ps5_textfit.h"
#include "ps5_build.h"
#include "ps5_rewind.h"
#include "ps5_vmu.h"
#include "ps5_card_sync.h"
#include "ps5_hdr.h"
#include "ps5_aa.h"
#include "ps5_supersampling.h"
#include "ps5_notify.h"
#include "rend/soft/soft_renderer.h"
#include "achievements/achievements.h"
#include "ps5_frontend.h"
#include "ps5_folders.h"
#include "ps5_pictures.h"
#include "ui/ui.h"
#include "ui/ui_osd.h"
#include "ps5_border.h"
#include "ps5_disc.h"
#include "ps5_sinden.h"
#include "ps5_archive.h"
#include "ps5_cheat_rows.h"
#include <sys/statvfs.h>
#include <tuple>
#include "ps5_diag.h"
#include "cheats.h"

#include "types.h"
#include "emulator.h"
#include "hw/sh4/sh4_if.h"
#include "stdclass.h"
#include "version.h"
#include "cfg/cfg.h"
#include "cfg/option.h"
#include "input/gamepad_device.h"
#include "hw/maple/maple_devs.h"
#include "hw/maple/maple_cfg.h"
#include "reios/reios.h"
#include "imgread/common.h"
#include "oslib/oslib.h"
#include "ui/gui.h"
#include "ui/gui_util.h"
#include "ui/settings.h"
#include "ui/imgui_driver.h"
#include "ui/game_scanner.h"
#include "ui/boxart/boxart.h"
#include "ui/IconsFontAwesome6.h"
#include "imgui.h"
#include "imgui_internal.h"

#include <algorithm>
#include <set>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include <cerrno>
#include <ctime>
#include <chrono>
#include <deque>
#include <functional>
#include <map>
#include <future>
#include <mutex>
#include <thread>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <type_traits>
#include <string>
#include <vector>

extern ImFont *boldFont;
void SaveSettings();

using ps5::shownRoot;

bool gui_error_shown();		// core/ui/gui.cpp: Flycast's message box is up

namespace bigpicture
{
namespace
{

// ---------------------------------------------------------------- the theme

// The colours every screen draws with. They are the skin's (applySkin, below):
// Midnight's until a skin is applied. Text is white in every skin, so what is
// drawn on the accent reads in all of them.
namespace col
{
constexpr ImU32 rgba(int r, int g, int b, int a = 255) { return IM_COL32(r, g, b, a); }
ImU32 bgTop = rgba(14, 19, 26);
ImU32 bgBottom = rgba(23, 30, 40);
ImU32 bar = rgba(10, 13, 18, 235);
ImU32 panel = rgba(30, 38, 49);
ImU32 panelHi = rgba(41, 52, 66);
ImU32 card = rgba(36, 45, 58);
ImU32 sheet = rgba(18, 23, 31);		// the quick menu's panel
ImU32 sheetHi = rgba(24, 30, 40);
const ImU32 line = rgba(255, 255, 255, 22);
const ImU32 text = rgba(255, 255, 255);
ImU32 dim = rgba(160, 172, 186);
ImU32 faint = rgba(105, 117, 131);
ImU32 accent = rgba(26, 159, 255);
ImU32 accentDark = rgba(18, 104, 176);
ImU32 accentGlow = rgba(26, 159, 255, 70);
ImU32 warm = rgba(255, 128, 48);	// the warm accent (arcade, the mark)
ImU32 good = rgba(92, 200, 120);
}

float S = 1.f;	// pixels per unit
float W = 1920.f, H = 1080.f;	// the screen, in units
double timeNow;

ImVec2 V(float x, float y) { return ImVec2(x * S, y * S); }
ImU32 alpha(ImU32 c, float a) {
	const int a0 = (c >> IM_COL32_A_SHIFT) & 0xff;
	return (c & ~IM_COL32_A_MASK) | ((ImU32)std::clamp(a0 * a, 0.f, 255.f) << IM_COL32_A_SHIFT);
}
ImU32 mix(ImU32 a, ImU32 b, float t)
{
	ImVec4 ca = ImGui::ColorConvertU32ToFloat4(a), cb = ImGui::ColorConvertU32ToFloat4(b);
	return ImGui::ColorConvertFloat4ToU32(ImVec4(ca.x + (cb.x - ca.x) * t, ca.y + (cb.y - ca.y) * t,
			ca.z + (cb.z - ca.z) * t, ca.w + (cb.w - ca.w) * t));
}

ImFont *regular() { return ImGui::GetIO().Fonts->Fonts[0]; }
ImFont *bold() { return boldFont != nullptr ? boldFont : regular(); }

// Eases v toward target; speed is roughly "per second".
float approach(float v, float target, float speed = 14.f)
{
	const float dt = std::min(ImGui::GetIO().DeltaTime, 0.1f);
	return v + (target - v) * (1.f - std::exp(-speed * dt));
}

ImVec2 textSize(ImFont *font, float size, const char *s, float wrap = 0.f) {
	return font->CalcTextSizeA(size * S, FLT_MAX, wrap * S, s) / S;
}

// Text at (x, y) units; returns its size in units.
ImVec2 text(ImDrawList *dl, ImFont *font, float size, float x, float y, ImU32 c, const char *s, float wrap = 0.f)
{
	dl->AddText(font, size * S, V(x, y), c, s, nullptr, wrap * S);
	return textSize(font, size, s, wrap);
}

// The last character taken off, all its bytes: a UTF-8 sequence is never split.
void popCharacter(std::string& s)
{
	while (!s.empty() && ((unsigned char)s.back() & 0xC0) == 0x80)
		s.pop_back();
	if (!s.empty())
		s.pop_back();
}

// At most so many bytes of the text, cut between characters.
std::string cutBytes(const std::string& s, size_t bytes)
{
	if (s.size() <= bytes)
		return s;
	size_t at = bytes;
	while (at > 0 && ((unsigned char)s[at] & 0xC0) == 0x80)
		at--;
	return s.substr(0, at);
}

// Text cut to a width with an ellipsis.
std::string fit(ImFont *font, float size, const std::string& s, float width)
{
	if (textSize(font, size, s.c_str()).x <= width)
		return s;
	// Walked through once (ps5_textfit.h); measured again per character only when it cannot be.
	const long fits = ps5::textfit::fittingBytes(font, size * S, S, s, width);
	std::string out = fits >= 0 ? s.substr(0, (size_t)fits) : s;
	while (fits < 0 && !out.empty() && textSize(font, size, (out + "...").c_str()).x > width)
		popCharacter(out);
	while (!out.empty() && out.back() == ' ')
		out.pop_back();
	return out + "...";
}

void rect(ImDrawList *dl, float x, float y, float w, float h, ImU32 c, float r = 0.f, ImDrawFlags f = 0) {
	dl->AddRectFilled(V(x, y), V(x + w, y + h), c, r * S, f);
}
void outline(ImDrawList *dl, float x, float y, float w, float h, ImU32 c, float r, float t) {
	dl->AddRect(V(x, y), V(x + w, y + h), c, r * S, 0, t * S);
}
void gradientV(ImDrawList *dl, float x, float y, float w, float h, ImU32 top, ImU32 bottom) {
	dl->AddRectFilledMultiColor(V(x, y), V(x + w, y + h), top, top, bottom, bottom);
}
// A soft glow: concentric rounded rectangles, fading out.
void glow(ImDrawList *dl, float x, float y, float w, float h, float r, ImU32 c, float spread = 18.f)
{
	for (int i = 6; i >= 1; i--)
	{
		const float g = spread * i / 6.f;
		dl->AddRectFilled(V(x - g, y - g), V(x + w + g, y + h + g), alpha(c, 0.22f / i), (r + g) * S);
	}
}

// ------------------------------------------------------- skins and motion
//
// A skin is a palette and what moves behind the screens. Midnight is the look
// the interface has had from the start, and the default. Settings > Interface
// chooses the skin, an accent colour of one's own, the backdrop and how much
// the interface moves.

enum Backdrop { BackStill, BackAurora, BackWaves, BackSparks, BackHorizon, BackMatrix, BackCover, BackdropCount };
const char *const backdropNames[] = { "Still", "Aurora", "Waves", "Sparks", "Horizon", "Dot matrix", "Cover colours" };

struct Skin
{
	const char *name;
	ImU32 bgTop, bgBottom, bar, panel, panelHi, card, sheet, sheetHi, dim, faint, accent, warm;
	Backdrop backdrop;
};

const Skin skins[] = {
	// The first look: slate and blue.
	{ "Midnight", col::rgba(14, 19, 26), col::rgba(23, 30, 40), col::rgba(10, 13, 18, 235), col::rgba(30, 38, 49),
			col::rgba(41, 52, 66), col::rgba(36, 45, 58), col::rgba(18, 23, 31), col::rgba(24, 30, 40),
			col::rgba(160, 172, 186), col::rgba(105, 117, 131), col::rgba(26, 159, 255), col::rgba(255, 128, 48), BackStill },
	// Warm charcoal and the orange of the console's power light.
	{ "Ember", col::rgba(22, 15, 12), col::rgba(40, 25, 18), col::rgba(16, 11, 9, 235), col::rgba(49, 35, 28),
			col::rgba(68, 48, 38), col::rgba(58, 41, 33), col::rgba(28, 19, 16), col::rgba(38, 27, 22),
			col::rgba(200, 180, 168), col::rgba(140, 120, 108), col::rgba(236, 100, 20), col::rgba(255, 196, 84), BackAurora },
	// The memory card's screen: olive glass, and its dots behind.
	{ "Pocket LCD", col::rgba(13, 18, 13), col::rgba(24, 33, 23), col::rgba(9, 13, 9, 235), col::rgba(32, 43, 31),
			col::rgba(46, 60, 44), col::rgba(39, 51, 37), col::rgba(18, 25, 18), col::rgba(26, 35, 25),
			col::rgba(172, 188, 162), col::rgba(112, 129, 104), col::rgba(98, 148, 54), col::rgba(222, 204, 96), BackMatrix },
	// An arcade at night: violet, magenta and a floor that runs to the horizon.
	{ "Arcade", col::rgba(15, 9, 27), col::rgba(35, 16, 50), col::rgba(11, 7, 21, 235), col::rgba(45, 26, 63),
			col::rgba(62, 38, 86), col::rgba(53, 32, 74), col::rgba(23, 13, 35), col::rgba(33, 20, 48),
			col::rgba(194, 174, 214), col::rgba(130, 110, 152), col::rgba(224, 46, 138), col::rgba(255, 180, 40), BackHorizon },
	// For an OLED television: black, and little else lit.
	{ "Carbon", col::rgba(0, 0, 0), col::rgba(7, 7, 8), col::rgba(0, 0, 0, 235), col::rgba(22, 22, 24),
			col::rgba(38, 38, 42), col::rgba(28, 28, 31), col::rgba(11, 11, 12), col::rgba(19, 19, 21),
			col::rgba(172, 172, 178), col::rgba(110, 110, 116), col::rgba(212, 42, 58), col::rgba(255, 172, 64), BackStill },
};
constexpr int SkinCount = (int)(sizeof(skins) / sizeof(skins[0]));

// The accent colours one can choose in place of a skin's own.
struct Accent { const char *name; ImU32 colour; };
const Accent accents[] = {
	{ "The skin's own", 0 },
	{ "Blue", col::rgba(26, 159, 255) }, { "Orange", col::rgba(236, 100, 20) }, { "Green", col::rgba(52, 168, 96) },
	{ "Teal", col::rgba(0, 158, 164) }, { "Violet", col::rgba(126, 92, 240) }, { "Magenta", col::rgba(224, 46, 138) },
	{ "Red", col::rgba(212, 42, 58) },
};
constexpr int AccentCount = (int)(sizeof(accents) / sizeof(accents[0]));

const Skin& skin()
{
	return skins[std::clamp(ps5::options().skin, 0, SkinCount - 1)];
}

// The palette the screens draw with, from the options; cheap enough for every frame.
void applySkin()
{
	const Skin& s = skin();
	col::bgTop = s.bgTop; col::bgBottom = s.bgBottom; col::bar = s.bar;
	col::panel = s.panel; col::panelHi = s.panelHi; col::card = s.card;
	col::sheet = s.sheet; col::sheetHi = s.sheetHi; col::dim = s.dim; col::faint = s.faint;
	col::warm = s.warm;
	const int chosen = std::clamp(ps5::options().accent, 0, AccentCount - 1);
	col::accent = chosen == 0 ? s.accent : accents[chosen].colour;
	col::accentDark = mix(col::accent, col::rgba(0, 0, 0), 0.35f);
	col::accentGlow = alpha(col::accent, 70 / 255.f);
	const ps5::Options& o = ps5::options();
	if (o.highContrast)
	{
		col::bgTop = col::rgba(0, 0, 0); col::bgBottom = col::rgba(6, 6, 8);
		col::bar = col::rgba(0, 0, 0, 250); col::sheet = col::rgba(0, 0, 0); col::sheetHi = col::rgba(14, 14, 16);
		col::panel = col::rgba(16, 16, 18); col::panelHi = col::rgba(38, 38, 42); col::card = col::rgba(22, 22, 25);
		col::dim = col::rgba(222, 228, 235); col::faint = col::rgba(180, 188, 196);
	}
	// Okabe-Ito blue and orange stand for good and for warm, apart for every
	// kind of colour vision.
	col::good = o.colourBlind ? col::rgba(86, 180, 233) : col::rgba(92, 200, 120);
	if (o.colourBlind)
		col::warm = col::rgba(230, 159, 0);
}

Backdrop backdropChoice()
{
	const int chosen = ps5::options().backdrop;
	return chosen <= 0 || chosen > BackdropCount ? skin().backdrop : (Backdrop)(chosen - 1);
}

// How much moves: everything, only what answers the controller (no drifting
// backdrop, no entrances one by one, shorter fades), or nothing.
enum Motion { MotionFull, MotionReduced, MotionOff };
Motion motion()
{
	return (Motion)std::clamp(ps5::options().motion, 0, 2);
}

// The backdrop's clock: it stands still unless everything moves.
double driftTime()
{
	return motion() == MotionFull ? timeNow : 40.0;
}

float easeOut(float t)
{
	t = std::clamp(t, 0.f, 1.f);
	return 1.f - (1.f - t) * (1.f - t) * (1.f - t);
}

float easeInOut(float t)
{
	t = std::clamp(t, 0.f, 1.f);
	return t * t * (3.f - 2.f * t);
}

// The start-up animation (drawSplash, shown by the library the first time it
// is on): not begun, showing, leaving, over. There are four, and each start
// shows one of them: the one chosen in the settings, or one by chance. Each
// ends with its mark and name where the top bar has them, and the top bar
// leaves its own out until then: flight is under 1 while the animation still
// draws them.
enum SplashKind { SplashBirds, SplashDock, SplashComet, SplashShutter, SplashKinds };

struct SplashState
{
	enum { NotBegun, Showing, Leaving, Over } state = NotBegun;
	int kind = SplashBirds;
	double began = 0, leaving = 0;
	int frames = 0;
	bool sounded = false;	// its sound was started, with its clock
	bool skip = false;		// a button was pressed this frame: it ends early
	bool cut = false;		// it ended early (or there is less motion): it fades where it is
	float cutAt = 0;		// the moment of the animation it was cut at
	float flight = 1.f;
} splash;

// A disc of light, bright at its centre and gone at its edge.
void softDisc(ImDrawList *dl, float cx, float cy, float radius, ImU32 colour, int segments = 36)
{
	const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
	const ImU32 edge = colour & ~IM_COL32_A_MASK;
	dl->PrimReserve(segments * 3, segments + 1);
	const ImDrawIdx base = (ImDrawIdx)dl->_VtxCurrentIdx;
	dl->PrimWriteVtx(V(cx, cy), uv, colour);
	for (int i = 0; i < segments; i++)
	{
		const float angle = 2 * IM_PI * i / segments;
		dl->PrimWriteVtx(V(cx + std::cos(angle) * radius, cy + std::sin(angle) * radius), uv, edge);
	}
	for (int i = 0; i < segments; i++)
	{
		dl->PrimWriteIdx(base);
		dl->PrimWriteIdx((ImDrawIdx)(base + 1 + i));
		dl->PrimWriteIdx((ImDrawIdx)(base + 1 + (i + 1) % segments));
	}
}

// A quad with a colour at each corner (top left, top right, bottom right, bottom left).
void quad(ImDrawList *dl, ImVec2 a, ImVec2 b, ImVec2 c, ImVec2 d, ImU32 ca, ImU32 cb, ImU32 cc, ImU32 cd)
{
	const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
	dl->PrimReserve(6, 4);
	const ImDrawIdx base = (ImDrawIdx)dl->_VtxCurrentIdx;
	dl->PrimWriteVtx(a, uv, ca); dl->PrimWriteVtx(b, uv, cb); dl->PrimWriteVtx(c, uv, cc); dl->PrimWriteVtx(d, uv, cd);
	dl->PrimWriteIdx(base); dl->PrimWriteIdx((ImDrawIdx)(base + 1)); dl->PrimWriteIdx((ImDrawIdx)(base + 2));
	dl->PrimWriteIdx(base); dl->PrimWriteIdx((ImDrawIdx)(base + 2)); dl->PrimWriteIdx((ImDrawIdx)(base + 3));
}

// A number between 0 and 1 from a whole number, the same each time.
float chance(unsigned n)
{
	n = (n ^ 61u) ^ (n >> 16); n *= 9u; n ^= n >> 4; n *= 0x27d4eb2du; n ^= n >> 15;
	return (n & 0xffffff) / 16777216.f;
}

// The art behind the screens with "Cover colours": the focused game's cover,
// so enlarged that only its colours are left, the last one fading under it.
// Kept by the pictures' paths, their textures asked for each frame: a texture kept from one frame
// to the next is gone when the swapchain is made again (VSync changed), which deletes them all.
struct Ambient
{
	std::string now, before;
	float fade = 1;
} ambient;

void ambientArt(const std::string& path)
{
	if (path == ambient.now)
		return;
	ambient.before = ambient.now;
	ambient.now = path;
	ambient.fade = 0;
}

ImTextureID ambientTexture(const std::string& path)
{
	if (path.empty() || imguiDriver == nullptr)
		return ImTextureID();
	ImguiFileTexture tex(path);
	return tex.getId();
}

void imageFill(ImDrawList *dl, ImTextureID id, float x, float y, float w, float h, float r, ImU32 tint);

// What is behind every opaque screen: the skin's gradient, then its backdrop.
void drawBackdrop(ImDrawList *dl)
{
	gradientV(dl, 0, 0, W, H, col::bgTop, col::bgBottom);
	const float t = (float)driftTime();
	const ImU32 second = mix(col::accent, col::warm, 0.5f);
	switch (backdropChoice())
	{
	case BackStill:
	default:
		// A wash of light from the top left, as Big Picture's backdrop has.
		dl->AddCircleFilled(V(W * 0.12f, -260), 900 * S, alpha(col::accent, 10 / 255.f), 96);
		dl->AddCircleFilled(V(W * 0.12f, -260), 600 * S, alpha(col::accent, 10 / 255.f), 96);
		break;

	case BackAurora:
	{
		// Four lights that wander slowly and never line up twice.
		const ImU32 lights[4] = { col::accent, col::warm, second, col::accent };
		for (int i = 0; i < 4; i++)
		{
			const float px = W * (0.5f + 0.42f * std::sin(t * (0.050f + 0.013f * i) + i * 1.9f));
			const float py = H * (0.42f + 0.36f * std::sin(t * (0.037f + 0.011f * i) + i * 2.7f + 1.f));
			softDisc(dl, px, py, 760 + 140 * std::sin(t * 0.07f + i), alpha(lights[i], i == 1 ? 0.13f : 0.17f), 48);
		}
		break;
	}

	case BackWaves:
	{
		// Ribbons of light across the lower half, each on its own swell.
		const int steps = 48;
		for (int band = 0; band < 4; band++)
		{
			const ImU32 colour = band % 2 == 0 ? col::accent : second;
			const float baseY = H * (0.50f + 0.11f * band);
			auto height = [&](float x) {
				return baseY + 46 * std::sin(x * 0.0031f + t * (0.22f + 0.05f * band) + band * 1.7f)
						+ 24 * std::sin(x * 0.0072f - t * (0.15f + 0.03f * band) + band);
			};
			for (int i = 0; i < steps; i++)
			{
				const float x0 = W * i / steps, x1 = W * (i + 1) / steps;
				const float y0 = height(x0), y1 = height(x1);
				const ImU32 top = alpha(colour, 0.13f - 0.02f * band), none = colour & ~IM_COL32_A_MASK;
				quad(dl, V(x0, y0), V(x1, y1), V(x1, y1 + 300), V(x0, y0 + 300), top, top, none, none);
				dl->AddLine(V(x0, y0), V(x1, y1), alpha(colour, 0.30f - 0.05f * band), 2 * S);
			}
		}
		break;
	}

	case BackSparks:
	{
		// Motes rising at their own pace, the large ones slower and fainter.
		for (unsigned i = 0; i < 70; i++)
		{
			const float size = 6 + 46 * chance(i * 7 + 1) * chance(i * 7 + 2);
			const float speed = 26 - size * 0.4f;
			float y = std::fmod((H + 120) * chance(i * 7 + 3) - t * speed, H + 120);
			if (y < 0)
				y += H + 120;
			y -= 60;
			const float x = W * chance(i * 7 + 4) + 30 * std::sin(t * 0.3f + i);
			const ImU32 colour = i % 5 == 0 ? col::warm : i % 3 == 0 ? col::text : col::accent;
			softDisc(dl, x, y, size, alpha(colour, 0.10f + 0.16f * chance(i * 7 + 5)), 16);
		}
		break;
	}

	case BackHorizon:
	{
		// A floor of lines running to a horizon, and the glow where it ends.
		const float horizon = H * 0.56f, vx = W * 0.5f;
		softDisc(dl, vx, horizon, 620, alpha(col::accent, 0.20f), 48);
		softDisc(dl, vx, horizon, 260, alpha(col::warm, 0.16f), 32);
		gradientV(dl, 0, horizon, W, H - horizon, alpha(col::bgTop, 0.85f), alpha(col::bgBottom, 0.55f));
		for (int i = -14; i <= 14; i++)
		{
			const float bottom = vx + i * 260.f;
			dl->AddLine(V(vx + i * 6.f, horizon), V(bottom, H), alpha(col::accent, 0.26f), 2 * S);
		}
		const float phase = std::fmod(t * 0.35f, 1.f);
		for (int i = 0; i < 14; i++)
		{
			const float depth = (i + phase) / 14.f;			// 0 at the horizon
			const float y = horizon + (H - horizon) * depth * depth;
			dl->AddLine(V(0, y), V(W, y), alpha(col::accent, 0.06f + 0.26f * depth), 2 * S);
		}
		break;
	}

	case BackMatrix:
	{
		// The dots of a small screen, with a swell of light passing through them.
		const float pitch = 40;
		for (int row = 0; row * pitch < H; row++)
			for (int column = 0; column * pitch < W; column++)
			{
				const float wave = std::sin(column * 0.21f + row * 0.13f - t * 0.6f) * std::sin(row * 0.17f + t * 0.23f);
				const float lit = 0.028f + 0.075f * std::max(0.f, wave);
				const float x = column * pitch + 8, y = row * pitch + 8;
				dl->AddRectFilled(V(x, y), V(x + pitch - 14, y + pitch - 14), alpha(col::accent, lit));
			}
		break;
	}

	case BackCover:
	{
		const ImTextureID now = ambientTexture(ambient.now);
		// The fade waits for the cover's texture (a few are loaded a frame): it would end unseen.
		if (now != ImTextureID() || ambient.now.empty())
			ambient.fade = approach(ambient.fade, 1, 3);
		const ImTextureID before = ambient.fade < 0.99f ? ambientTexture(ambient.before) : ImTextureID();
		if (before != ImTextureID())
			imageFill(dl, before, -W * 0.25f, -H * 0.25f, W * 1.5f, H * 1.5f, 0, alpha(col::text, 0.30f * (1 - ambient.fade)));
		if (now != ImTextureID())
			imageFill(dl, now, -W * 0.25f, -H * 0.25f, W * 1.5f, H * 1.5f, 0, alpha(col::text, 0.30f * ambient.fade));
		else
			dl->AddCircleFilled(V(W * 0.12f, -260), 900 * S, alpha(col::accent, 14 / 255.f), 96);
		// Darker toward the bottom, where the shelves and the lists are read.
		gradientV(dl, 0, 0, W, H, alpha(col::bgTop, 0.25f), alpha(col::bgBottom, 0.80f));
		break;
	}
	}
}

// ---- transitions
//
// What is drawn between beginLayer and endLayer can fade, slide and grow as
// one piece: its vertices are moved and their alpha scaled once it is drawn.

struct Layer
{
	ImDrawList *dl;
	int from;
};

Layer beginLayer(ImDrawList *dl)
{
	return { dl, dl->VtxBuffer.Size };
}

void endLayer(const Layer& layer, float opacity, float dx = 0, float dy = 0, float scale = 1, float pivotX = 0, float pivotY = 0)
{
	if (opacity >= 0.999f && dx == 0 && dy == 0 && scale == 1)
		return;
	opacity = std::clamp(opacity, 0.f, 1.f);
	ImDrawList *dl = layer.dl;
	for (int i = layer.from; i < dl->VtxBuffer.Size; i++)
	{
		ImDrawVert& v = dl->VtxBuffer[i];
		v.pos.x = (pivotX + dx) * S + (v.pos.x - pivotX * S) * scale;
		v.pos.y = (pivotY + dy) * S + (v.pos.y - pivotY * S) * scale;
		const ImU32 a = (ImU32)(((v.col >> IM_COL32_A_SHIFT) & 0xff) * opacity);
		v.col = (v.col & ~IM_COL32_A_MASK) | (a << IM_COL32_A_SHIFT);
	}
}

// A screen coming in. screen names it: a new name, or frames without it,
// start its entrance again. The return is how far in it is, 0 to 1; side is
// the way it comes from (-1 the left, 1 the right, 0 neither).
struct Entrance
{
	int screen = -1;
	int frame = -10;
	double at = 0;
	float side = 0, next = 0;
} entrance;

float entered(int screen)
{
	const int frame = ImGui::GetFrameCount();
	if (screen != entrance.screen || frame > entrance.frame + 2)
	{
		entrance.screen = screen;
		entrance.at = timeNow;
		entrance.side = entrance.next;
		entrance.next = 0;
	}
	entrance.frame = frame;
	const float seconds = motion() == MotionFull ? 0.32f : motion() == MotionReduced ? 0.16f : 0.f;
	return seconds <= 0 ? 1.f : easeOut((float)(timeNow - entrance.at) / seconds);
}

// Ends a screen's layer at its entrance: faded, and slid from its side.
void endEntrance(const Layer& layer, float e)
{
	endLayer(layer, e, (1 - e) * 56 * entrance.side, entrance.side == 0 ? (1 - e) * 18 : 0);
}

// ------------------------------------------------------------- the mark
//
// The app's mark is a disc made of one line: it starts at the disc's left
// edge, winds in to the centre in two and a half turns, and winds out again
// to the right edge, so that its loops are the disc's grooves. The start-up
// animation draws that line, lets its turns out until it is straight, and
// coils it up again in the top bar (drawSplash). The design is PSFlyCast's
// own.

struct SpiralLine
{
	enum { Half = 220, Count = 2 * Half + 1 };
	ImVec2 at[Count];			// its points, on a disc of radius 1
	float piece[Count - 1];		// the length of each piece between two points,
	float heading[Count - 1];	// its direction (never jumping by a whole turn),
	float along[Count];			// and the length of the line up to each point
	float length;
	float straight;				// the direction the line has at the centre
};

const SpiralLine& spiralLine()
{
	static SpiralLine line;
	static bool made;
	if (made)
		return line;
	made = true;
	const float turns = 2.5f * 2 * IM_PI;
	for (int k = 0; k < SpiralLine::Count; k++)
	{
		const float u = (float)k / SpiralLine::Half - 1;
		const float angle = turns * std::fabs(u), r = std::fabs(u), side = u < 0 ? 1.f : -1.f;
		line.at[k] = ImVec2(side * r * std::cos(angle), side * r * std::sin(angle));
	}
	line.along[0] = 0;
	float before = 0;
	for (int k = 0; k < SpiralLine::Count - 1; k++)
	{
		const float dx = line.at[k + 1].x - line.at[k].x, dy = line.at[k + 1].y - line.at[k].y;
		float heading = std::atan2(dy, dx);
		if (k > 0)
		{
			while (heading - before > IM_PI)
				heading -= 2 * IM_PI;
			while (heading - before < -IM_PI)
				heading += 2 * IM_PI;
		}
		before = heading;
		line.heading[k] = heading;
		line.piece[k] = std::sqrt(dx * dx + dy * dy);
		line.along[k + 1] = line.along[k] + line.piece[k];
	}
	line.length = line.along[SpiralLine::Count - 1];
	// It crosses the centre almost level: let out, it is level.
	line.straight = std::round((line.heading[SpiralLine::Half - 1] + line.heading[SpiralLine::Half]) / 2 / IM_PI) * IM_PI;
	return line;
}

// The same line with its turns let out by e (0 the spiral, 1 a straight
// line), its middle staying where it is and every piece keeping its length.
void uncoil(float e, ImVec2 *out)
{
	const SpiralLine& line = spiralLine();
	const int mid = SpiralLine::Half;
	const float keep = 1 - std::clamp(e, 0.f, 1.f);
	out[mid] = ImVec2(0, 0);
	for (int k = mid; k < SpiralLine::Count - 1; k++)
	{
		const float a = line.straight + (line.heading[k] - line.straight) * keep;
		out[k + 1] = ImVec2(out[k].x + line.piece[k] * std::cos(a), out[k].y + line.piece[k] * std::sin(a));
	}
	for (int k = mid - 1; k >= 0; k--)
	{
		const float a = line.straight + (line.heading[k] - line.straight) * keep;
		out[k] = ImVec2(out[k + 1].x - line.piece[k] * std::cos(a), out[k + 1].y - line.piece[k] * std::sin(a));
	}
}

// Draws the line's points (the spiral's own, or uncoiled ones): on a disc
// `radius` large at (cx, cy), turned by `angle`, from the line's start up to
// `share` of its length, `width` wide with round ends.
void strokeSpiral(ImDrawList *dl, const ImVec2 *points, float cx, float cy, float radius, float angle, float share,
		ImU32 colour, float width, bool roundEnds = true)
{
	if (share <= 0 || (colour & IM_COL32_A_MASK) == 0)
		return;
	const SpiralLine& line = spiralLine();
	// A small one needs fewer of its points.
	const float pixels = radius * S;
	const int stride = pixels > 160 ? 1 : pixels > 60 ? 2 : 4;
	const float c = std::cos(angle), s = std::sin(angle);
	auto place = [&](const ImVec2& p) {
		return V(cx + (p.x * c - p.y * s) * radius, cy + (p.x * s + p.y * c) * radius);
	};
	const float until = line.length * std::min(share, 1.f);
	// The points on the screen. One that lies on the straight way between
	// its neighbours is left out, so a line let out straight is one piece.
	static ImVec2 path[SpiralLine::Count + 1];
	int count = 0;
	auto add = [&](const ImVec2& p) {
		if (count >= 2)
		{
			const ImVec2& a = path[count - 2], & b = path[count - 1];
			const float dx = p.x - a.x, dy = p.y - a.y, length = std::sqrt(dx * dx + dy * dy);
			if (length > 0 && std::fabs((b.x - a.x) * dy - (b.y - a.y) * dx) / length < 0.06f)
				count--;
		}
		path[count++] = p;
	};
	add(place(points[0]));
	int k = stride;
	for (; k < SpiralLine::Count && line.along[k] <= until; k += stride)
		add(place(points[k]));
	if (k < SpiralLine::Count)
	{
		// The line ends within this piece.
		const float from = line.along[k - stride];
		const float over = (until - from) / (line.along[k] - from);
		if (over > 0.01f)
		{
			const ImVec2& a = points[k - stride], & b = points[k];
			add(place(ImVec2(a.x + (b.x - a.x) * over, a.y + (b.y - a.y) * over)));
		}
	}
	const ImVec2 first = path[0], last = path[count - 1];
	dl->PathClear();
	for (int i = 0; i < count; i++)
		dl->PathLineTo(path[i]);
	dl->PathStroke(colour, 0, width * S);
	if (roundEnds)
	{
		dl->AddCircleFilled(first, width * S / 2, colour, 12);
		dl->AddCircleFilled(last, width * S / 2, colour, 12);
	}
}

// How wide the line is on a mark of a size: a small mark's is bolder for its
// size, so that it still reads in the top bar.
float markWidth(float radius)
{
	return radius * 0.0225f + 1.9f;
}

// The disc under the line: its body, lighter toward the hub, its rim and
// the hub.
void discBody(ImDrawList *dl, float cx, float cy, float radius, ImU32 line, ImU32 fill, float a)
{
	if (a <= 0)
		return;
	const float outer = radius * 1.14f;
	const int segments = radius * S > 120 ? 96 : 48;
	const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
	const ImU32 centre = alpha(fill, 0.30f * a), edge = alpha(fill, 0.10f * a);
	dl->PrimReserve(segments * 3, segments + 1);
	const ImDrawIdx base = (ImDrawIdx)dl->_VtxCurrentIdx;
	dl->PrimWriteVtx(V(cx, cy), uv, centre);
	for (int i = 0; i < segments; i++)
	{
		const float angle = 2 * IM_PI * i / segments;
		dl->PrimWriteVtx(V(cx + std::cos(angle) * outer, cy + std::sin(angle) * outer), uv, edge);
	}
	for (int i = 0; i < segments; i++)
	{
		dl->PrimWriteIdx(base);
		dl->PrimWriteIdx((ImDrawIdx)(base + 1 + i));
		dl->PrimWriteIdx((ImDrawIdx)(base + 1 + (i + 1) % segments));
	}
	const float rim = std::max(1.2f, radius * 0.013f) * S;
	dl->AddCircle(V(cx, cy), outer * S, alpha(line, 0.55f * a), segments, rim);
	dl->AddCircleFilled(V(cx, cy), radius * 0.085f * S, alpha(col::bgTop, a), 24);
	dl->AddCircle(V(cx, cy), radius * 0.085f * S, alpha(line, 0.55f * a), 24, rim);
}

// The mark, still and in one colour: on a game's card that has no art.
void discMark(ImDrawList *dl, float cx, float cy, float radius, ImU32 colour)
{
	discBody(dl, cx, cy, radius, colour, colour, 1.f);
	strokeSpiral(dl, spiralLine().at, cx, cy, radius, 0, 1, colour, markWidth(radius), false);
}

// The mark turns clockwise, one turn every five seconds. markEpoch is the
// moment its angle was 0. The start-up animation, which leaves the mark in
// the top bar already turning, sets both: the mark starts from standing
// still at markSpunAt, turns faster for a moment, and settles into its turn.
constexpr float MarkRate = 2 * IM_PI / 5;
constexpr float SpinRise = 0.25f, SpinFall = 0.9f, SpinExtra = 3.4f;
constexpr float SpinBoth = SpinRise * SpinFall / (SpinRise + SpinFall);
double markEpoch = 0, markSpunAt = -1e9;

// From a moment t on, the mark spins up: a turn that is 0 at t.
void spinMarkUpAt(double t)
{
	const float settled = -MarkRate * SpinRise + SpinExtra * SpinFall - SpinExtra * SpinBoth;
	markSpunAt = t;
	markEpoch = t - settled / MarkRate;
}

float markAngle()
{
	double angle = (timeNow - markEpoch) * MarkRate;
	const float x = (float)(timeNow - markSpunAt);
	if (x < 0)
		return 0;
	if (x < 30)
		angle += MarkRate * SpinRise * std::exp(-x / SpinRise) - SpinExtra * SpinFall * std::exp(-x / SpinFall)
				+ SpinExtra * SpinBoth * std::exp(-x / SpinBoth);
	return (float)std::fmod(angle, 2.0 * IM_PI);
}

// A picture of the user's own, <root>/logo.png, takes the mark's place when
// there is one, turning the same way.
ImTextureID customLogo()
{
	static double checkedAt = -100;
	static bool present;
	static std::string path;
	if (timeNow > checkedAt + 5)
	{
		checkedAt = timeNow;
		path = ps5::rootDir + "logo.png";
		struct stat st;
		present = stat(path.c_str(), &st) == 0 && st.st_size > 0;
	}
	if (!present)
		return ImTextureID();
	ImguiFileTexture picture(path);
	return picture.getId();
}

// The mark, alive: the disc and its line, turning.
void spinMark(ImDrawList *dl, float cx, float cy, float radius, float a = 1.f)
{
	if (a <= 0)
		return;
	const float turn = markAngle();
	const ImTextureID logo = customLogo();
	if (logo != ImTextureID())
	{
		// The picture, turned, over its shadow.
		const float r = radius * 1.25f;
		dl->AddCircleFilled(V(cx + r * 0.06f, cy + r * 0.12f), r * 0.92f * S, col::rgba(0, 0, 0, (int)(70 * a)), 48);
		ImVec2 corner[4];
		for (int i = 0; i < 4; i++)
		{
			const float angle = turn + IM_PI * (0.25f + 0.5f * i) + IM_PI;	// top left first
			corner[i] = V(cx + std::cos(angle) * r * 1.414f, cy + std::sin(angle) * r * 1.414f);
		}
		dl->AddImageQuad(logo, corner[0], corner[1], corner[2], corner[3], ImVec2(0, 0), ImVec2(1, 0), ImVec2(1, 1),
				ImVec2(0, 1), alpha(col::text, a));
		return;
	}
	discBody(dl, cx, cy, radius, col::text, col::accent, a);
	strokeSpiral(dl, spiralLine().at, cx, cy, radius, turn, 1, alpha(col::text, a), markWidth(radius));
}

// ------------------------------------------------------------ button glyphs

// The new interface's look, for the screens drawn here (bigpicture_newui.inc): its kit draws
// with the skin's colours on the list given.
void kitBegin(ImDrawList *dl);
pui::Host& kitHost();

enum class Glyph { Cross, Circle, Square, Triangle, L1, R1, L1R1, L2, R2, L2R2, R3, Options, TouchPad, DPadLR, DPadUD };

// A glyph's width as glyph() draws it, without drawing it.
float glyphWidth(Glyph g, float size = 34.f)
{
	switch (g)
	{
	case Glyph::L1: case Glyph::R1: case Glyph::L2: case Glyph::R2: case Glyph::R3: return size * 1.35f;
	case Glyph::L1R1: case Glyph::L2R2: return size * 1.35f * 2 + size * 0.2f;
	case Glyph::Options: return size * 1.1f;
	case Glyph::TouchPad: return size * 1.6f;
	default: return size;
	}
}

// A DualSense button, as the face buttons are printed: white symbol on a dark disc.
float glyph(ImDrawList *dl, Glyph g, float x, float cy, float size = 34.f)
{
	// With Circle confirms the hints' "choose" and "back" are the other way round.
	if (ps5::options().circleConfirms && (g == Glyph::Cross || g == Glyph::Circle))
		g = g == Glyph::Cross ? Glyph::Circle : Glyph::Cross;
	const float r = size / 2;
	const ImU32 bg = col::rgba(255, 255, 255, 33), fg = col::text;
	const float t = size * 0.075f;
	auto label = [&](const char *s, float w) {
		rect(dl, x, cy - r, w, size, bg, r * 0.55f);
		const ImVec2 ts = textSize(bold(), size * 0.5f, s);
		text(dl, bold(), size * 0.5f, x + (w - ts.x) / 2, cy - ts.y / 2, fg, s);
		return w;
	};
	switch (g)
	{
	case Glyph::L1: return label("L1", size * 1.35f);
	case Glyph::R1: return label("R1", size * 1.35f);
	case Glyph::L1R1:
	{
		// Both shoulder buttons, side by side.
		const float w = size * 1.35f, gap = size * 0.2f, x0 = x;
		label("L1", w);
		x += w + gap;
		label("R1", w);
		x = x0;
		return w * 2 + gap;
	}
	case Glyph::L2: return label("L2", size * 1.35f);
	case Glyph::R2: return label("R2", size * 1.35f);
	case Glyph::R3: return label("R3", size * 1.35f);
	case Glyph::L2R2:
	{
		const float w = size * 1.35f, gap = size * 0.2f, x0 = x;
		label("L2", w);
		x += w + gap;
		label("R2", w);
		x = x0;
		return w * 2 + gap;
	}
	case Glyph::Options:
	{
		rect(dl, x, cy - r * 0.8f, size * 1.1f, size * 0.8f, bg, r * 0.5f);
		for (int i = -1; i <= 1; i++)
			rect(dl, x + size * 0.3f, cy + i * size * 0.18f - t / 2, size * 0.5f, t, fg, t / 2);
		return size * 1.1f;
	}
	case Glyph::TouchPad:
	{
		rect(dl, x, cy - r * 0.75f, size * 1.6f, size * 1.5f, bg, r * 0.4f);
		outline(dl, x + size * 0.22f, cy - r * 0.45f, size * 1.16f, size * 0.9f, fg, r * 0.2f, t);
		return size * 1.6f;
	}
	case Glyph::DPadLR:
	case Glyph::DPadUD:
	{
		const float cx = x + r;
		dl->AddCircleFilled(V(cx, cy), r * S, bg);
		const float a = size * 0.16f;
		const bool lr = g == Glyph::DPadLR;
		for (int s : { -1, 1 })
		{
			const float ox = lr ? s * size * 0.22f : 0, oy = lr ? 0 : s * size * 0.22f;
			const ImVec2 tip = V(cx + ox + (lr ? s * a : 0), cy + oy + (lr ? 0 : s * a));
			const ImVec2 b1 = V(cx + ox + (lr ? -s * a * 0.4f : -a), cy + oy + (lr ? -a : -s * a * 0.4f));
			const ImVec2 b2 = V(cx + ox + (lr ? -s * a * 0.4f : a), cy + oy + (lr ? a : -s * a * 0.4f));
			dl->AddTriangleFilled(tip, b1, b2, fg);
		}
		return size;
	}
	default:
		break;
	}
	const float cx = x + r;
	dl->AddCircleFilled(V(cx, cy), r * S, bg);
	const float k = size * 0.22f;
	// The face buttons' symbols in the colours the pad has them (as the new interface's keys).
	switch (g)
	{
	case Glyph::Cross:
		dl->AddLine(V(cx - k, cy - k), V(cx + k, cy + k), col::rgba(126, 178, 255), t * S);
		dl->AddLine(V(cx - k, cy + k), V(cx + k, cy - k), col::rgba(126, 178, 255), t * S);
		break;
	case Glyph::Circle:
		dl->AddCircle(V(cx, cy), k * 1.15f * S, col::rgba(255, 112, 112), 0, t * S);
		break;
	case Glyph::Square:
		outline(dl, cx - k, cy - k, k * 2, k * 2, col::rgba(242, 140, 220), 0, t);
		break;
	case Glyph::Triangle:
		dl->AddTriangle(V(cx, cy - k * 1.15f), V(cx - k * 1.15f, cy + k * 0.85f), V(cx + k * 1.15f, cy + k * 0.85f),
				col::rgba(90, 222, 186), t * S);
		break;
	default:
		break;
	}
	return size;
}

struct Hint
{
	Glyph glyph;
	const char *label;
};

// The bottom bar: hints right-aligned, as on Steam's.
void hintBar(ImDrawList *dl, const std::vector<Hint>& hints)
{
	// The kit's hints, over a soft fade of the ground (no bar): Circle first, Cross last, as the
	// new screens have them (these lists are given the other way round).
	kitBegin(dl);
	const pui::Palette& p = pui::kit::palette();
	dl->AddRectFilledMultiColor(V(0, H - 130), V(W, H), alpha(p.bg2, 0), alpha(p.bg2, 0), alpha(p.bg2, 0.92f), alpha(p.bg2, 0.92f));
	pui::HintList list;
	for (auto it = hints.rbegin(); it != hints.rend(); ++it)
	{
		std::vector<const char *> keys;
		switch (it->glyph)
		{
		case Glyph::Cross: keys = { "cross" }; break;
		case Glyph::Circle: keys = { "circle" }; break;
		case Glyph::Square: keys = { "square" }; break;
		case Glyph::Triangle: keys = { "triangle" }; break;
		case Glyph::L1: keys = { "L1" }; break;
		case Glyph::R1: keys = { "R1" }; break;
		case Glyph::L1R1: keys = { "L1", "R1" }; break;
		case Glyph::L2: keys = { "L2" }; break;
		case Glyph::R2: keys = { "R2" }; break;
		case Glyph::L2R2: keys = { "L2", "R2" }; break;
		case Glyph::R3: keys = { "R3" }; break;
		case Glyph::Options: keys = { "OPTIONS" }; break;
		case Glyph::TouchPad: keys = { "TOUCH PAD" }; break;
		default: keys = { "dpad" }; break;
		}
		list.push_back({ keys, it->label });
	}
	pui::kit::hints(list, W - 84, H - 40);
}

// ------------------------------------------------------------------ input

// The console's own keyboard (ps5_ime.cpp) is up, and what its text is for.
// The pad is the keyboard's meanwhile.
enum KeyboardFor { KeyboardNone, KeyboardSearch, KeyboardAddress, KeyboardName, KeyboardRaUser, KeyboardRaPassword,
		KeyboardMemValue, KeyboardSplitName, KeyboardStartWhen, KeyboardSplitWhen,
		KeyboardNetPath, KeyboardNetUser, KeyboardNetPassword, KeyboardSettings, KeyboardCheatCode, KeyboardCheatName };
int keyboardFor = KeyboardNone;

struct Input
{
	bool up, down, left, right;
	bool accept, back, triangle, square, l1, r1, l2, r2, r3, options;
	int repeats;		// how many times in a row a held up or down has repeated (Crux2's): lists speed up
	int repeatsSide;	// and a held left or right: ranges speed up
	bool l2Pressed;		// L2 pressed this frame (l2 also repeats while held): for what must not repeat
};
Input in;

// Edge-triggered buttons, and directions that repeat while held (D-pad or
// left stick), as a TV interface's lists do.
double lastActivity = 0;		// when a button was last used (OLED care)

void readInput()
{
	const auto& pad = ps5::pad::player1();
	in = Input{};
	// Circle confirms (Settings > Controls, from OGBox): Circle chooses and Cross goes back, in
	// PSFlyCast's menus only; a game's own buttons stay as they are.
	const bool swap = ps5::options().circleConfirms;
	in.accept = pad.pressed & (swap ? ps5::pad::Circle : ps5::pad::Cross);
	in.back = pad.pressed & (swap ? ps5::pad::Cross : ps5::pad::Circle);
	in.triangle = pad.pressed & ps5::pad::Triangle;
	in.square = pad.pressed & ps5::pad::Square;
	in.l1 = pad.pressed & ps5::pad::L1;
	in.r1 = pad.pressed & ps5::pad::R1;
	in.r3 = pad.pressed & ps5::pad::R3;
	in.l2Pressed = pad.pressed & ps5::pad::L2;
	in.options = pad.pressed & ps5::pad::Options;
	if (pad.pressed || pad.buttons || std::fabs(pad.lx) > 0.3f || std::fabs(pad.ly) > 0.3f)
		lastActivity = timeNow;

	struct Repeat { double next = 0; bool held = false; int count = 0; };
	static Repeat rep[4];
	const bool held[4] = {
		(pad.buttons & ps5::pad::Up) || pad.ly < -0.55f,
		(pad.buttons & ps5::pad::Down) || pad.ly > 0.55f,
		(pad.buttons & ps5::pad::Left) || pad.lx < -0.55f,
		(pad.buttons & ps5::pad::Right) || pad.lx > 0.55f,
	};
	bool *out[4] = { &in.up, &in.down, &in.left, &in.right };
	for (int i = 0; i < 4; i++)
	{
		if (!held[i])
		{
			rep[i].held = false;
			rep[i].count = 0;
		}
		else if (!rep[i].held)
		{
			rep[i].held = true;
			rep[i].next = timeNow + 0.38;
			rep[i].count = 0;
			*out[i] = true;
		}
		else if (timeNow >= rep[i].next)
		{
			rep[i].next = timeNow + 0.075;
			rep[i].count++;
			*out[i] = true;
			// Up and down's for the lists, left and right's for the ranges: a long hold of one
			// does not speed the other's first press.
			int& count = i < 2 ? in.repeats : in.repeatsSide;
			count = std::max(count, rep[i].count);
		}
	}
	// The triggers step through a list's letters and pages: held, they step on (as Crux2's).
	static Repeat trig[2];
	const bool trigHeld[2] = { (pad.buttons & ps5::pad::L2) != 0, (pad.buttons & ps5::pad::R2) != 0 };
	bool *trigOut[2] = { &in.l2, &in.r2 };
	for (int i = 0; i < 2; i++)
	{
		if (!trigHeld[i])
			trig[i].held = false;
		else if (!trig[i].held)
		{
			trig[i].held = true;
			trig[i].next = timeNow + 0.40;
			*trigOut[i] = true;
		}
		else if (timeNow >= trig[i].next)
		{
			trig[i].next = timeNow + 0.18;
			*trigOut[i] = true;
		}
	}
	// The start-up animation takes the pad: any button ends it early, and
	// none reaches the library under it.
	if (splash.state == SplashState::Showing || splash.state == SplashState::Leaving)
	{
		splash.skip = pad.pressed != 0;
		in = Input{};
	}
	// So do the console's keyboard and Flycast's own message box (a game
	// that did not start), which is closed with Cross.
	if (keyboardFor != KeyboardNone || gui_error_shown())
		in = Input{};
	// Flycast's message box (a game that did not start, the emulator stopped): a boot log kept in
	// memory is written now, so there is one to send.
	static bool errorShown = false;
	if (gui_error_shown() && !errorShown)
		ps5::diag::keep("Flycast showed an error");
	errorShown = gui_error_shown();
	// The menu's sounds, one a frame: what the press is for, most telling first.
	using ps5::sound::Cue;
	if (in.accept)
		ps5::sound::cue(Cue::Select);
	else if (in.back)
		ps5::sound::cue(Cue::Back);
	else if (in.l1 || in.r1)
		ps5::sound::cue(Cue::Tab);
	else if (in.triangle || in.square || in.options || in.r3)
		ps5::sound::cue(Cue::Open);
	else if (in.up || in.down || in.left || in.right || in.l2 || in.r2)
		ps5::sound::cue(Cue::Move);
}

// ----------------------------------------------------------- frame set-up

// The menus' pace, for the boot log: a screen whose frames come late (more than 25 ms apart, or
// more than 8 ms of the interface's own work) is said, with how late, at most once in 5 seconds
// and 40 times a run. A screen just opened (after more than half a second without one) is not.
struct ScreenPace
{
	const char *id = "";
	std::chrono::steady_clock::time_point began, lastBegan;
	bool any = false;
	double toldAt = -10;
	int told = 0;
} pace;

void paceBegin(const char *id)
{
	using namespace std::chrono;
	const steady_clock::time_point now = steady_clock::now();
	const double gap = pace.any ? duration<double, std::milli>(now - pace.lastBegan).count() : 0;
	if (pace.any && gap > 25 && gap < 500 && std::strcmp(id, pace.id) == 0 && pace.told < 40 && timeNow > pace.toldAt + 5)
	{
		ps5::diag::mark("ui: a frame of %s came %.1f ms after the one before", id, gap);
		pace.toldAt = timeNow;
		pace.told++;
	}
	pace.id = id;
	pace.began = pace.lastBegan = now;
	pace.any = true;
}

void paceEnd()
{
	using namespace std::chrono;
	const double work = duration<double, std::milli>(steady_clock::now() - pace.began).count();
	if (work > 8 && pace.told < 40 && timeNow > pace.toldAt + 5)
	{
		ps5::diag::mark("ui: a frame of %s took %.1f ms of the interface's own work", pace.id, work);
		pace.toldAt = timeNow;
		pace.told++;
	}
}

ImDrawList *beginScreen(const char *id, bool opaque)
{
	paceBegin(id);
	const ImGuiIO& io = ImGui::GetIO();
	H = 1080.f * 100.f / (float)std::clamp(ps5::options().uiScale, 70, 130);
	S = io.DisplaySize.y / H;
	W = io.DisplaySize.x / S;
	timeNow = ImGui::GetTime();
	ps5::video::frame();
	readInput();

	// OLED care: the whole interface moves a few pixels in a slow loop.
	int oledX = 0, oledY = 0;
	ps5::oledShift((int)io.DisplaySize.y, oledX, oledY);
	ImGui::SetNextWindowPos(ImVec2((float)oledX, (float)oledY));
	ImGui::SetNextWindowSize(io.DisplaySize);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
	ImGui::Begin(id, nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoNav
			| ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoSavedSettings
			| ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollWithMouse);
	ImGui::PopStyleVar(2);
	ImDrawList *dl = ImGui::GetWindowDrawList();
	applySkin();
	ps5::border::setAccent(((col::accent >> 0) & 255) << 16 | ((col::accent >> 8) & 255) << 8 | ((col::accent >> 16) & 255));
	if (opaque)
		drawBackdrop(dl);
	// OLED care, full: left alone for two minutes, the screen dims and a small mark wanders over it.
	if (ps5::OledCare >= 2 && timeNow - lastActivity > 120.0)
	{
		const float k = (float)std::min(1.0, (timeNow - lastActivity - 120.0) / 20.0);
		ImDrawList *fg = ImGui::GetForegroundDrawList();
		fg->AddRectFilled(ImVec2(0, 0), io.DisplaySize, IM_COL32(0, 0, 0, (int)(170 * k)));
		const double t = timeNow * 0.02;
		const float mx = io.DisplaySize.x * (0.1f + 0.8f * (float)(0.5 + 0.5 * std::sin(t * 1.3)));
		const float my = io.DisplaySize.y * (0.1f + 0.8f * (float)(0.5 + 0.5 * std::sin(t * 0.9 + 1.0)));
		fg->AddCircleFilled(ImVec2(mx, my), 6.f * S, IM_COL32(120, 140, 170, (int)(90 * k)));
	}
	return dl;
}

void endScreen() {
	ImGui::End();
	paceEnd();
}

// --------------------------------------------------------------- top bar

// Where a game comes from: each is a tab of the library. Settings is the tab
// after them.
enum Source { Internal, Usb, Network, Disc, All };
constexpr int SourceCount = 5;
// The Home place of the top bar (a library tab is its Source).
constexpr int HomeId = 10;

// The places of the top bar are Home, Library and Disc; where a library's games are stored is a
// filter of the Library (the chips under it): All, Console, USB, Share.
struct TopTab
{
	int id;
	const char *icon;
	const char *name;
};

// Every stop of L1 / R1, left to right: Home, the Library's filters, the disc drive. Home is not
// there while a disc is chosen for a running game. USB only while USB drives are on in the settings.
std::vector<int> placeOrder(bool selectDisk)
{
	std::vector<int> order;
	if (!selectDisk)
		order.push_back(HomeId);
	order.push_back(All);
	order.push_back(Internal);
	if (ps5::options().usb)
		order.push_back(Usb);
	order.push_back(Network);
	if (ps5::options().discDrive)
		order.push_back(Disc);
	return order;
}

const char *filterName(int source)
{
	switch (source)
	{
	case All: return "All";
	case Internal: return "Console";
	case Usb: return "USB";
	case Network: return "Share";
	default: return "";
	}
}

// Which other tabs L1 / R1 go to from a screen; the rest are fainter. Not
// Settings while a disc is chosen; none from the in-game settings and from the
// loading screen.
enum class Reach { All, Sources, None };

void topBar(ImDrawList *dl, int active, bool inGame, Reach reach = Reach::All)
{
	// The new interface's look: no bar, the ground fading under the places; the places in a
	// frosted pill, the open one lit by the accent.
	kitBegin(dl);
	dl->AddRectFilledMultiColor(V(0, 0), V(W, 120), alpha(col::bgTop, 0.94f), alpha(col::bgTop, 0.94f), alpha(col::bgTop, 0),
			alpha(col::bgTop, 0));

	// The app: its mark and its name.
	if (splash.flight >= 1.f)
	{
		spinMark(dl, 76, 48, 22);
		text(dl, bold(), 34, 112, 28, col::text, "PSFlyCast");
	}

	// The places, switched with L1 / R1: Home, Library and Disc. Under Library, its filters: where
	// the games are stored.
	const bool inLibrary = active == All || active == Internal || active == Usb || active == Network;
	std::vector<TopTab> tabs{ { HomeId, ICON_FA_HOUSE, "Home" }, { All, ICON_FA_LAYER_GROUP, "Library" } };
	if (ps5::options().discDrive)
		tabs.push_back({ Disc, ICON_FA_COMPACT_DISC, "Disc" });
	const auto litTab = [&](const TopTab& tab) {
		return tab.id == HomeId ? active == HomeId : tab.id == Disc ? active == Disc : inLibrary;
	};
	float total = 0;
	std::vector<float> widths;
	for (const TopTab& tab : tabs)
	{
		const std::string label = std::string(tab.icon) + "   " + tab.name;
		widths.push_back(textSize(bold(), 24, label.c_str()).x + 52);
		total += widths.back() + 10;
	}
	float x = (W - total) / 2 + 5;
	glyph(dl, Glyph::L1, x - 60, 30, 28);
	rect(dl, x - 6, 2, total + 2, 56, alpha(col::panel, 0.78f), 28);
	outline(dl, x - 6, 2, total + 2, 56, col::rgba(255, 255, 255, 20), 28, 1.5f);
	// The pill under the open place slides to the next one.
	static float pillX = -1, pillW = 0;
	static int pillFrame = -10;
	{
		float at = x;
		for (size_t i = 0; i < tabs.size(); i++)
		{
			if (litTab(tabs[i]))
			{
				const bool fresh = pillX < 0 || ImGui::GetFrameCount() > pillFrame + 2 || motion() == MotionOff;
				pillX = fresh ? at : approach(pillX, at, 20);
				pillW = fresh ? widths[i] : approach(pillW, widths[i], 20);
				pillFrame = ImGui::GetFrameCount();
				pui::kit::shadow(pillX, 14, pillW, 44, 22, alpha(col::accent, 0.5f), 12);
				rect(dl, pillX, 8, pillW, 44, col::accent, 22);
			}
			at += widths[i] + 10;
		}
	}
	for (size_t i = 0; i < tabs.size(); i++)
	{
		const bool on = litTab(tabs[i]);
		const bool reachable = on || (tabs[i].id == HomeId ? reach == Reach::All : reach != Reach::None);
		const std::string label = std::string(tabs[i].icon) + "   " + tabs[i].name;
		text(dl, bold(), 24, x + 26, 14, on ? col::text : reachable ? col::dim : col::faint, label.c_str());
		x += widths[i] + 10;
	}
	glyph(dl, Glyph::R1, x + 8, 30, 28);
	if (inLibrary)
	{
		// The Library's filters, small, under the places.
		std::vector<int> filters{ All, Internal };
		if (ps5::options().usb)
			filters.push_back(Usb);
		filters.push_back(Network);
		float cw = 0;
		for (const int f : filters)
			cw += textSize(bold(), 19, filterName(f)).x + 30 + 8;
		float cx = (W - cw) / 2 + 4;
		for (const int f : filters)
		{
			const float w = textSize(bold(), 19, filterName(f)).x + 30;
			const bool on = active == f;
			rect(dl, cx, 62, w, 30, on ? col::accent : alpha(col::panel, 0.8f), 15);
			if (!on)
				outline(dl, cx, 62, w, 30, col::rgba(255, 255, 255, 20), 15, 1.f);
			text(dl, bold(), 19, cx + 15, 66, on ? kitHost().palette.onAccent : reach == Reach::None ? col::faint : col::dim,
					filterName(f));
			cx += w + 8;
		}
	}

	// The clock, and the pads.
	char clock[16] = "";
	const time_t t = time(nullptr);
	struct tm local;
	if (localtime_r(&t, &local) != nullptr)
		strftime(clock, sizeof(clock), "%H:%M", &local);
	const ImVec2 cs = textSize(bold(), 28, clock);
	text(dl, bold(), 28, W - 48 - cs.x, 36 - cs.y / 2, col::text, clock);
	// Under the clock: the version, the build number and the author, as Crux2 has them, so that a
	// photo of the screen says which build it is.
	{
		static const std::string stamp = "v" PS5_VERSION "  \xC2\xB7  build " + std::to_string(PS5_BUILD_NUMBER)
				+ "  \xC2\xB7  by Press5elect";
		const ImVec2 ss = textSize(regular(), 17, stamp.c_str());
		text(dl, regular(), 17, W - 48 - ss.x, 77 - ss.y / 2, col::dim, stamp.c_str());
	}
	const int pads = ps5::pad::connectedCount();
	std::string padText = std::string(ICON_FA_GAMEPAD) + (pads > 1 ? "  " + std::to_string(pads) : "");
	const ImVec2 ps = textSize(regular(), 28, padText.c_str());
	text(dl, regular(), 28, W - 48 - cs.x - 36 - ps.x, 48 - ps.y / 2, pads > 0 ? col::text : col::faint, padText.c_str());
	if (inGame)
	{
		const char *badge = ICON_FA_CIRCLE_PLAY "  Game running";
		const ImVec2 bs = textSize(regular(), 22, badge);
		const float bx = W - 48 - cs.x - 36 - ps.x - 36 - bs.x - 28;
		rect(dl, bx, 30, bs.x + 28, 36, alpha(col::good, 0.18f), 18);
		text(dl, regular(), 22, bx + 14, 48 - bs.y / 2, col::good, badge);
	}
}

// ---------------------------------------------------------------- library

struct Game
{
	GameMedia media;
	GameBoxart art;
	std::string title;
	Source source = Internal;
	bool disc = false;
	double artAskedAt = -10;
	// The user's or a downloaded cover, looked up once per covers generation.
	std::string cover;
	unsigned coverGeneration = 0;
	// A disc of a game with several (see the disc sets, below).
	std::string set;			// the set's key; empty for a game on its own
	int discOrder = 0;			// 1 for "Disc 1"
	int setSize = 0;			// the discs the library has of the set
	bool front = true;			// the disc that stands for the set when sets are grouped
	std::string fullTitle;		// with the disc: "Shenmue  ·  Disc 2"
	std::string setTitle;		// without: "Shenmue"
	// What the library keeps about it (updateMarks, below).
	bool favourite = false;
	bool hidden = false;
};

pui::Game puiGameOf(Game& g);

std::vector<Game> games;
size_t scannedCount = (size_t)-1;
std::vector<std::string> recentPaths;		// the games last played, the latest first

// ---- disc sets
//
// The discs of one game, by their file names: "Shenmue (USA) (Disc 1).chd" and
// "Shenmue (USA) (Disc 2).chd" are a set, as are "Game - CD1" and "Game - CD2".
// With "Group the discs of a game" on, the library shows a set as one entry,
// by the disc last played (the first disc until one was); Details chooses
// another disc. While a disc is being chosen for the running game, every disc
// is listed, the running game's own first.
std::map<std::string, std::vector<size_t>> discSets;	// key -> indexes into games, in disc order
std::map<std::string, std::string> frontChoice;			// key -> the disc chosen in Details, this run
bool setsDirty = true;
bool marksDirty = true;			// the games' favourite and hidden marks are to be read again
// Counts what the library's lists are made from changing: the games, the
// disc that stands for each set and the titles shown, the games last played,
// the favourites and the hidden games.
// The lists (buildShelves, buildFlat) are made again when it has moved, and
// not before: sorting a few thousand titles every frame cost several times
// what drawing the screen does.
unsigned libraryGeneration = 1;
bool setsGrouped = false;		// what the titles and fronts were last made for
// The disc in the drive of the running game.
std::string insertedPath;

bool grouping(bool selectDisk)
{
	return ps5::options().groupDiscs && !selectDisk;
}

// The disc number in a dump's name, and the name up to it. Taken: "Disc",
// "Disk", "CD" or "GD-ROM" at the start of a word, then a number or a letter
// A to D, alone ("Disc 2", "CD2", "Disk B") - and with its brackets and "of 4"
// when it has them.
bool splitDisc(const std::string& base, std::string& rest, int& order)
{
	auto alnum = [&](size_t i) { return i < base.size() && isalnum((unsigned char)base[i]); };
	for (size_t i = 0; i < base.size(); i++)
	{
		if (i > 0 && alnum(i - 1))
			continue;
		size_t at = std::string::npos;
		for (const char *word : { "disc", "disk", "cd", "gd-rom" })
			if (strncasecmp(base.c_str() + i, word, strlen(word)) == 0)
			{
				at = i + strlen(word);
				break;
			}
		if (at == std::string::npos)
			continue;
		while (at < base.size() && (base[at] == ' ' || base[at] == '_'))
			at++;
		size_t end = at;
		int number = 0;
		while (end < base.size() && isdigit((unsigned char)base[end]) && end - at < 2)
			number = number * 10 + (base[end++] - '0');
		if (end == at && at < base.size() && toupper((unsigned char)base[at]) >= 'A' && toupper((unsigned char)base[at]) <= 'D')
		{
			number = toupper((unsigned char)base[at]) - 'A' + 1;
			end = at + 1;
		}
		if (end == at || number == 0)
			continue;
		// " of 4", "of4"
		for (const char *of : { " of ", "of" })
			if (strncasecmp(base.c_str() + end, of, strlen(of)) == 0)
			{
				size_t count = end + strlen(of);
				const size_t digits = count;
				while (count < base.size() && isdigit((unsigned char)base[count]))
					count++;
				if (count > digits && !alnum(count))
				{
					end = count;
					break;
				}
			}
		if (alnum(end))
			continue;
		size_t from = i;
		if (i > 0 && (base[i - 1] == '(' || base[i - 1] == '[') && end < base.size()
				&& base[end] == (base[i - 1] == '(' ? ')' : ']'))
		{
			from = i - 1;
			end++;
		}
		// What comes before the tag is the game (and its region); what comes
		// after is the disc's own ("(Disc 4) (Passport)").
		rest = base.substr(0, from);
		while (!rest.empty() && (rest.back() == ' ' || rest.back() == '-' || rest.back() == '_'))
			rest.pop_back();
		order = number;
		return !rest.empty();
	}
	return false;
}

void findDiscSets()
{
	discSets.clear();
	for (size_t i = 0; i < games.size(); i++)
		if (!games[i].set.empty())
			discSets[games[i].set].push_back(i);
	for (auto it = discSets.begin(); it != discSets.end(); )
	{
		std::vector<size_t>& discs = it->second;
		std::sort(discs.begin(), discs.end(), [](size_t a, size_t b) { return games[a].discOrder < games[b].discOrder; });
		// A set is two discs or more, each number once: else its files are games of their own.
		bool distinct = discs.size() >= 2;
		for (size_t i = 1; i < discs.size(); i++)
			distinct = distinct && games[discs[i]].discOrder != games[discs[i - 1]].discOrder;
		if (!distinct)
		{
			for (size_t i : discs)
				games[i].set.clear();
			it = discSets.erase(it);
			continue;
		}
		for (size_t i : discs)
			games[i].setSize = (int)discs.size();
		++it;
	}
	setsDirty = true;
	marksDirty = true;
}

// Which disc stands for each set, and the titles the lists show: made again
// when the games, the last game played or the choice in Details changed, and
// when the library goes from its own lists to choosing a disc and back.
void updateDiscSets(bool selectDisk)
{
	const bool grouped = grouping(selectDisk);
	if (!setsDirty && grouped == setsGrouped)
		return;
	setsDirty = false;
	setsGrouped = grouped;
	libraryGeneration++;
	for (auto& [key, discs] : discSets)
	{
		size_t front = discs.front();
		const auto chosen = frontChoice.find(key);
		bool found = false;
		if (chosen != frontChoice.end())
			for (size_t i : discs)
				if (games[i].media.path == chosen->second)
				{
					front = i;
					found = true;
				}
		for (auto path = recentPaths.begin(); !found && path != recentPaths.end(); ++path)
			for (size_t i : discs)
				if (games[i].media.path == *path)
				{
					front = i;
					found = true;
					break;
				}
		for (size_t i : discs)
		{
			games[i].front = i == front;
			games[i].title = grouped ? games[i].setTitle : games[i].fullTitle;
		}
	}
}

// Left out of the library's own lists: a set's other discs.
bool hiddenDisc(const Game& g, bool selectDisk)
{
	return grouping(selectDisk) && !g.set.empty() && !g.front;
}

// ---- favourites and hidden games
//
// ps5_library.cpp keeps them, by the game's path. A game on several discs is
// one game: what is asked for one disc is asked for them all, and what one of
// them is, the set is, whether or not its discs are grouped. A hidden game is
// in none of the library's lists until "Show hidden games" is on in the
// Settings: it is then listed dimmed, so that its details can show it again.
unsigned marksGeneration;
int hiddenGames;		// how many there are, a set counted once

// The files a game is: its own, or every disc of its set.
std::vector<std::string> pathsOf(const Game& g)
{
	std::vector<std::string> paths;
	const auto set = g.set.empty() ? discSets.end() : discSets.find(g.set);
	if (set == discSets.end())
		paths.push_back(g.media.path);
	else
		for (size_t i : set->second)
			paths.push_back(games[i].media.path);
	return paths;
}

// The marks, read again when the games or what is kept about them changed.
void updateMarks()
{
	const unsigned generation = ps5::library::generation();
	if (!marksDirty && generation == marksGeneration)
		return;
	marksDirty = false;
	marksGeneration = generation;
	libraryGeneration++;
	hiddenGames = 0;
	for (Game& g : games)
	{
		const ps5::library::Entry kept = ps5::library::entry(g.media.path);
		g.favourite = kept.favourite;
		g.hidden = kept.hidden;
		hiddenGames += g.hidden && g.set.empty() ? 1 : 0;
	}
	for (const auto& [key, discs] : discSets)
	{
		bool favourite = false, hidden = false;
		for (size_t i : discs)
		{
			favourite = favourite || games[i].favourite;
			hidden = hidden || games[i].hidden;
		}
		for (size_t i : discs)
		{
			games[i].favourite = favourite;
			games[i].hidden = hidden;
		}
		hiddenGames += hidden ? 1 : 0;
	}
}

// Left out of a list: a set's other discs, and a hidden game. The running
// game's own discs are not, while one of them is chosen for it.
bool leftOut(const Game& g, bool selectDisk)
{
	if (hiddenDisc(g, selectDisk))
		return true;
	if (!g.hidden || ps5::options().showHidden)
		return false;
	if (selectDisk)
		for (const Game& running : games)
			if (running.media.path == insertedPath)
				return &running != &g && (g.set.empty() || g.set != running.set);
	return true;
}

Source sourceOf(const std::string& path)
{
	if (ps5::disc::isPath(path))
		return Disc;
	if (ps5::smb::isNetworkPath(path))
		return Network;
	// The title's own folder is "Console" wherever the title is installed (a homebrew store can
	// put it on a USB drive or extended storage).
	if (!ps5::rootDir.empty() && path.rfind(ps5::rootDir, 0) == 0)
		return Internal;
	// Extended storage (/mnt/ext0, /mnt/ext1) is with the USB drives.
	if (path.rfind("/mnt/usb", 0) == 0 || path.rfind("/mnt/ext", 0) == 0)
		return Usb;
	return Internal;
}

// The network games: a scanner of their own over the folders of network.cfg,
// and the list its last scan found, kept in <root>/data/network-games.txt.
// The list is shown without asking the share; a scan is run when the Network
// tab is opened and there is no list for these folders, and when the user asks
// (Square on the tab, "Scan for games").
struct NetworkLibrary
{
	GameScanner scanner;
	std::vector<GameMedia> games;
	bool loaded = false;		// the saved list was read
	bool known = false;			// there is a list (it may be empty) for these folders
	bool asked = false;			// the scan for a missing list was started this run
	bool wanted = false;		// a scan is to start
	bool scanning = false;
	unsigned failuresBefore = 0;
	bool unreachable = false;	// the last scan: the share did not answer, or not to the end
	std::string error;			// and what it said
	unsigned generation = 1;	// bumped when the list changes
} net;
unsigned shownNetGeneration;
unsigned shownDiscGeneration;

std::string networkListFile() {
	return ps5::rootDir + "data/network-games.txt";
}

std::vector<std::string> splitTabs(const std::string& line)
{
	std::vector<std::string> fields;
	size_t start = 0;
	for (;;)
	{
		const size_t tab = line.find('\t', start);
		fields.push_back(line.substr(start, tab == std::string::npos ? tab : tab - start));
		if (tab == std::string::npos)
			break;
		start = tab + 1;
	}
	return fields;
}

void loadNetworkList()
{
	FILE *f = fopen(networkListFile().c_str(), "r");
	if (f == nullptr)
		return;
	std::vector<GameMedia> list;
	bool sameFolders = false;
	char line[2048];
	while (fgets(line, sizeof(line), f) != nullptr)
	{
		std::string s(line);
		while (!s.empty() && (s.back() == '\n' || s.back() == '\r'))
			s.pop_back();
		const std::vector<std::string> fields = splitTabs(s);
		if (fields[0] == "folders")
			// A list made for other folders is no list.
			sameFolders = std::vector<std::string>(fields.begin() + 1, fields.end()) == ps5::smb::gameFolders();
		else if (fields[0] == "game" && fields.size() >= 6 && ps5::smb::isNetworkPath(fields[1]))
			list.push_back(GameMedia{ fields[3], fields[1], fields[2], fields[4], fields[5] == "1" });
	}
	fclose(f);
	if (!sameFolders)
		return;
	net.games = std::move(list);
	net.known = true;
	net.generation++;
}

void saveNetworkList()
{
	FILE *f = fopen(networkListFile().c_str(), "w");
	if (f == nullptr)
		return;
	fputs("folders", f);
	for (const std::string& folder : ps5::smb::gameFolders())
		fprintf(f, "\t%s", folder.c_str());
	fputc('\n', f);
	for (const GameMedia& m : net.games)
		fprintf(f, "game\t%s\t%s\t%s\t%s\t%d\n", m.path.c_str(), m.fileName.c_str(), m.name.c_str(),
				m.gameName.c_str(), m.arcade ? 1 : 0);
	fclose(f);
}

// Once a frame: starts the scan that was asked for, takes its result.
void networkTick(bool tabOpen)
{
	if (!net.loaded)
	{
		net.loaded = true;
		loadNetworkList();
	}
	const std::vector<std::string>& folders = ps5::smb::gameFolders();
	if (folders.empty())
		return;
	if (tabOpen && !net.known && !net.asked)
	{
		net.asked = true;
		net.wanted = true;
	}
	// A scan that was abandoned (a game was started) may still be waiting for
	// the share's answer: the next one starts when its thread has ended.
	if (net.wanted && !net.scanning && !net.scanner.alive())
	{
		net.wanted = false;
		net.scanning = true;
		net.unreachable = false;
		net.error.clear();
		ps5::smb::retryNow();
		ps5::smb::clearError();
		net.failuresBefore = ps5::smb::failures();
		net.scanner.folders = folders;
		net.scanner.refresh();
		net.scanner.fetch_game_list();
	}
	if (net.scanning && !net.scanner.alive())
	{
		net.scanning = false;
		if (!net.scanner.done())
			return;		// abandoned
		std::vector<GameMedia> found;
		{
			std::lock_guard<std::mutex> lock(net.scanner.get_mutex());
			found = net.scanner.get_game_list();
		}
		net.unreachable = ps5::smb::failures() != net.failuresBefore;
		net.error = ps5::smb::lastError();
		if (!net.unreachable)
		{
			// The whole of the folders was seen: this is the list, and it is kept.
			net.games = std::move(found);
			net.known = true;
			saveNetworkList();
			net.generation++;
		}
		else if (net.games.empty() && !found.empty())
		{
			// The share stopped answering half way and there was no list: what
			// was found is shown, and not kept as if it were everything.
			net.games = std::move(found);
			net.generation++;
		}
		// Otherwise the list of the last whole scan stays.
	}
}

// A scan of the network folders, when the user asks for one.
void scanNetwork()
{
	if (!ps5::smb::gameFolders().empty() && !net.scanning)
		net.wanted = true;
}
bool recentLoaded;

std::string recentFile() {
	return ps5::rootDir + "data/recent.txt";
}

// A path saved under another run's root is read under this run's
// (ps5::underRoot, which the library's own file shares).
using ps5::underRoot;

void loadRecents()
{
	if (recentLoaded)
		return;
	recentLoaded = true;
	libraryGeneration++;
	FILE *f = fopen(recentFile().c_str(), "r");
	if (f == nullptr)
		return;
	char line[1024];
	while (fgets(line, sizeof(line), f) != nullptr)
	{
		std::string s(line);
		while (!s.empty() && (s.back() == '\n' || s.back() == '\r'))
			s.pop_back();
		if (!s.empty())
			recentPaths.push_back(underRoot(s));
	}
	fclose(f);
}

void saveRecents()
{
	FILE *f = fopen(recentFile().c_str(), "w");
	if (f == nullptr)
		return;
	for (const auto& p : recentPaths)
		fprintf(f, "%s\n", p.c_str());
	fclose(f);
}

std::string lowerExt(const std::string& path)
{
	std::string e = get_file_extension(path);
	for (char& c : e)
		c = (char)tolower((unsigned char)c);
	return e;
}

// The games whose cover is asked of the libretro collection: Dreamcast discs, as images or in an
// archive (.zip, .7z, .rar holding a disc image, which the scanner lists as not arcade).
bool collectionCovers(const Game& g)
{
	if (g.media.arcade || g.media.path.empty())
		return false;
	if (g.disc)
		return true;
	const std::string e = lowerExt(g.media.path);
	return e == "zip" || e == "7z" || e == "rar";
}

// A game's name as shown: its file name without the extension and without the
// dump's tags, "Re-Volt (USA) (En,Fr,De).chd" -> "Re-Volt"; a disc number stays.
std::string cleanTitle(const std::string& name)
{
	std::string base = name;
	const std::string e = lowerExt(name);
	for (const char *known : { "chd", "gdi", "cdi", "cue", "zip", "7z", "bin", "lst", "dat", "elf", "iso", "m3u" })
		if (e == known)
			base = get_file_basename(name);
	std::string out, disc;
	for (size_t i = 0; i < base.size(); i++)
	{
		const char c = base[i];
		if (c == '(' || c == '[')
		{
			const size_t end = base.find(c == '(' ? ')' : ']', i);
			if (end == std::string::npos)
				break;
			const std::string tag = base.substr(i + 1, end - i - 1);
			if (tag.rfind("Disc ", 0) == 0 || tag.rfind("Disk ", 0) == 0 || tag.rfind("GD-ROM ", 0) == 0)
				disc = tag;
			i = end;
			continue;
		}
		out += c == '_' ? ' ' : c;
	}
	while (!out.empty() && (out.back() == ' ' || out.back() == '-'))
		out.pop_back();
	while (!out.empty() && out.front() == ' ')
		out.erase(out.begin());
	size_t pos;
	while ((pos = out.find("  ")) != std::string::npos)
		out.erase(pos, 1);
	if (out.empty())
		return base;
	if (!disc.empty())
		out += "  ·  " + disc;
	return out;
}

// The pictures in the covers folder, by name in lower case. Each game's three possible files were
// looked for on the drawing thread, for the whole library when its list changed and for every game
// on screen whenever a download arrived.
struct
{
	std::unordered_map<std::string, std::string> byName;
	unsigned generation = 0;
	double listedAt = -100;
} coverFiles;

std::string lowerCase(std::string s)
{
	for (char& c : s)
		c = (char)tolower((unsigned char)c);
	return s;
}

void listCovers()
{
	coverFiles.generation = ps5::covers::generation();
	coverFiles.listedAt = timeNow;
	coverFiles.byName.clear();
	const std::string folder = ps5::folders::coversPrefix();
	if (DIR *dir = opendir(folder.c_str()))
	{
		while (const dirent *entry = readdir(dir))
			coverFiles.byName.emplace(lowerCase(entry->d_name), folder + entry->d_name);
		closedir(dir);
	}
}

// A game's picture there, by its file name without the extension; none: empty.
std::string coverFile(const std::string& base)
{
	for (const char *ext : { ".png", ".jpg", ".jpeg" })
		if (const auto it = coverFiles.byName.find(lowerCase(base) + ext); it != coverFiles.byName.end())
			return it->second;
	return "";
}

// The games of every source: the scanner's (the games folder, the USB
// folders) and the network list. True when the list was made again.
bool refreshGames(bool networkOpen)
{
	networkTick(networkOpen);
	GameScanner& sc = scanner();
	sc.fetch_game_list();
	std::lock_guard<std::mutex> lock(sc.get_mutex());
	const auto& list = sc.get_game_list();
	const unsigned discGeneration = ps5::options().discDrive ? ps5::disc::generation() : 0;
	// A scan may end with as many games as were shown and others among them (a drive changed):
	// their paths are compared the frame a scan is seen ended (not every frame while it runs,
	// with the scanner's lock held, nor when idle). shownPaths is those of the list last shown.
	static bool wasScanning = false;
	static size_t shownPaths = 0;
	const bool scanning = sc.busy() || !sc.done();
	auto hashPaths = [&list] {
		size_t hash = 0;
		for (const auto& m : list)
			hash = hash * 31 + std::hash<std::string>()(m.path);
		return hash;
	};
	const bool ended = wasScanning && !scanning;
	const size_t paths = ended ? hashPaths() : shownPaths;
	wasScanning = scanning;
	if (list.size() == scannedCount && paths == shownPaths && net.generation == shownNetGeneration
			&& discGeneration == shownDiscGeneration)
		return false;
	scannedCount = list.size();
	shownPaths = ended ? paths : hashPaths();
	shownNetGeneration = net.generation;
	shownDiscGeneration = discGeneration;
	games.clear();
	auto add = [](const GameMedia& m) {
		Game g;
		g.media = m;
		g.source = sourceOf(m.path);
		// An arcade set is listed as "file.zip (Its Full Name)": the name is the title.
		g.title = m.arcade && !m.gameName.empty() && m.gameName != get_file_basename(m.fileName)
				? m.gameName : cleanTitle(m.fileName.empty() ? m.name : m.fileName);
		const std::string e = lowerExt(m.path);
		g.disc = !m.path.empty() && (e == "gdi" || e == "chd" || e == "cdi" || e == "cue");
		g.fullTitle = g.setTitle = g.title;
		std::string rest;
		if (g.disc && !m.arcade && splitDisc(get_file_basename(m.fileName.empty() ? m.name : m.fileName), rest, g.discOrder))
		{
			// A set is of one source and one dump: the name's other tags stay in the key.
			g.set = std::to_string((int)g.source) + "\n" + rest;
			for (char& c : g.set)
				c = (char)tolower((unsigned char)c);
			g.setTitle = cleanTitle(rest);
		}
		games.push_back(g);
	};
	for (const auto& m : list)
		if (!m.device && !ps5::smb::isNetworkPath(m.path))
			add(m);
	for (const auto& m : net.games)
		add(m);
	if (ps5::options().discDrive)
		for (const ps5::disc::Info& d : ps5::disc::list())
			if (d.playable)
			{
				GameMedia m;
				m.name = d.title;
				m.path = d.path;
				m.fileName = ps5::disc::fileName(d.path);
				add(m);
				games.back().title = games.back().fullTitle = games.back().setTitle = d.title;
			}
	findDiscSets();
	// Every game's cover is asked for now, in the list's order, not only those on screen, as
	// OGBox does it (OGBox by Press5elect): the covers arrive in the background while the
	// library is browsed. The downloader asks each game once and skips those it found nothing for.
	listCovers();
	if (ps5::options().covers)
		for (const Game& g : games)
		{
			if (!collectionCovers(g))
				continue;
			const std::string base = get_file_basename(g.media.fileName);
			if (coverFile(base).empty())
				ps5::covers::request(base, g.title);
		}
	return true;
}

// Box art and the game's details are looked up lazily, for the games on
// screen, and again until they have arrived. A local game's disc is read for
// its ID and picture; a network game's is not (core/ui/boxart/boxart.cpp: the
// share is left alone), and it is looked up online by name.
void ensureArt(Game& g)
{
	const bool complete = g.art.scraped || (!config::FetchBoxart && g.art.parsed);
	if (g.media.path.empty() || (complete && !g.art.busy))
		return;
	// Not every frame: the look-up takes a lock.
	if (timeNow < g.artAskedAt + 0.5)
		return;
	g.artAskedAt = timeNow;
	g.art = boxart().getBoxartAndLoad(g.media);
}

// A cover in <root>/covers/<file name without extension>.png or .jpg - the
// user's own, or a downloaded one - wins over the picture read from the disc.
// Looked up once, and again when a download arrives; a disc game with none is
// asked for (shell/ps5/ps5_covers.cpp).
const std::string& userCover(Game& g)
{
	// (Downloads can arrive many a second: the folder is listed once a second at the most.)
	if (coverFiles.generation != ps5::covers::generation() && timeNow >= coverFiles.listedAt + 1)
		listCovers();
	if (g.coverGeneration == coverFiles.generation)
		return g.cover;
	g.coverGeneration = coverFiles.generation;
	const std::string base = get_file_basename(g.media.fileName);
	g.cover = coverFile(base);
	if (g.cover.empty() && collectionCovers(g))
		ps5::covers::request(base, !g.art.name.empty() ? g.art.name : g.title);
	return g.cover;
}

// The game's cover's path: the player's own, else the box art found for it.
std::string coverPath(Game& g)
{
	ensureArt(g);
	std::string path = userCover(g);
	if (path.empty())
		path = g.art.boxartPath;
	return path;
}

ImTextureID coverTexture(Game& g)
{
	const std::string path = coverPath(g);
	if (path.empty())
		return ImTextureID();
	ImguiFileTexture tex(path);
	return tex.getId();
}

// The image cropped to fill the rectangle, its centre kept.
void imageFill(ImDrawList *dl, ImTextureID id, float x, float y, float w, float h, float r, ImU32 tint = col::text)
{
	float ar = imguiDriver != nullptr ? imguiDriver->getAspectRatio(id) : 1.f;
	if (ar <= 0.f)
		ar = 1.f;
	const float boxAr = w / h;
	ImVec2 uv0(0, 0), uv1(1, 1);
	if (ar > boxAr)
	{
		const float k = boxAr / ar;
		uv0.x = (1 - k) / 2;
		uv1.x = 1 - uv0.x;
	}
	else
	{
		const float k = ar / boxAr;
		uv0.y = (1 - k) / 2;
		uv1.y = 1 - uv0.y;
	}
	dl->AddImageRounded(id, V(x, y), V(x + w, y + h), uv0, uv1, tint, r * S);
}

// The image cropped to fill the rectangle, drawn as a grid whose vertex
// alphas are ax[i] * ay[j] * k: art that fades into the backdrop with no seam.
void imageFade(ImDrawList *dl, ImTextureID id, float x, float y, float w, float h, float k,
		const float (&xs)[3], const float (&ax)[3], const float (&ys)[3], const float (&ay)[3])
{
	float ar = imguiDriver != nullptr ? imguiDriver->getAspectRatio(id) : 1.f;
	if (ar <= 0.f)
		ar = 1.f;
	const float boxAr = w / h;
	ImVec2 uv0(0, 0), uv1(1, 1);
	if (ar > boxAr) { const float c = boxAr / ar; uv0.x = (1 - c) / 2; uv1.x = 1 - uv0.x; }
	else { const float c = ar / boxAr; uv0.y = (1 - c) / 2; uv1.y = 1 - uv0.y; }
	dl->PushTexture(id);
	dl->PrimReserve(4 * 6, 9);
	const ImDrawIdx base = (ImDrawIdx)dl->_VtxCurrentIdx;
	for (int j = 0; j < 3; j++)
		for (int i = 0; i < 3; i++)
			dl->PrimWriteVtx(V(x + w * xs[i], y + h * ys[j]),
					ImVec2(uv0.x + (uv1.x - uv0.x) * xs[i], uv0.y + (uv1.y - uv0.y) * ys[j]),
					alpha(col::text, k * ax[i] * ay[j]));
	for (int j = 0; j < 2; j++)
		for (int i = 0; i < 2; i++)
		{
			const ImDrawIdx a = base + j * 3 + i;
			dl->PrimWriteIdx(a); dl->PrimWriteIdx(a + 1); dl->PrimWriteIdx(a + 4);
			dl->PrimWriteIdx(a); dl->PrimWriteIdx(a + 4); dl->PrimWriteIdx(a + 3);
		}
	dl->PopTexture();
}

// A card for a game with no art: its title on a tinted gradient, with the mark.
void placeholder(ImDrawList *dl, const Game& g, float x, float y, float w, float h, float r)
{
	unsigned hash = 2166136261u;
	for (char c : g.title)
		hash = (hash ^ (unsigned char)c) * 16777619u;
	const float hue = (hash % 360) / 360.f;
	float cr, cg, cb;
	ImGui::ColorConvertHSVtoRGB(hue, 0.55f, 0.42f, cr, cg, cb);
	const ImU32 top = ImGui::ColorConvertFloat4ToU32(ImVec4(cr, cg, cb, 1.f));
	rect(dl, x, y, w, h, col::card, r);
	dl->AddRectFilledMultiColor(V(x, y), V(x + w, y + h * 0.75f), alpha(top, 0.9f), alpha(top, 0.6f), alpha(top, 0.f), alpha(top, 0.f));
	discMark(dl, x + w * 0.5f, y + h * 0.36f, w * 0.17f, col::rgba(255, 255, 255, 84));
	const float size = std::max(18.f, w * 0.085f);
	dl->PushClipRect(V(x + 12, y), V(x + w - 12, y + h), true);
	const ImVec2 ts = textSize(bold(), size, g.title.c_str(), w - 32);
	text(dl, bold(), size, x + 16, y + h - 16 - std::min(ts.y, h * 0.45f), col::text, g.title.c_str(), w - 32);
	dl->PopClipRect();
}

void drawCover(ImDrawList *dl, Game& g, float x, float y, float w, float h, float r, float lift)
{
	// Drop shadow.
	rect(dl, x + 6, y + 12, w, h, col::rgba(0, 0, 0, (int)(70 + 60 * lift)), r);
	const ImTextureID id = coverTexture(g);
	if (id != ImTextureID())
	{
		rect(dl, x, y, w, h, col::card, r);
		imageFill(dl, id, x, y, w, h, r);
	}
	else
		placeholder(dl, g, x, y, w, h, r);
	// A sheen on the top edge.
	dl->AddRectFilledMultiColor(V(x, y), V(x + w, y + h * 0.18f), col::rgba(255, 255, 255, (int)(18 + 20 * lift)),
			col::rgba(255, 255, 255, (int)(18 + 20 * lift)), 0, 0);
	// A set shown as one entry: how many discs it has.
	if (setsGrouped && g.setSize > 1 && w >= 140)
	{
		const float size = std::clamp(w * 0.075f, 16.f, 22.f);
		const std::string label = std::string(ICON_FA_COMPACT_DISC) + "  " + std::to_string(g.setSize);
		const ImVec2 ls = textSize(bold(), size, label.c_str());
		const float bw = ls.x + size * 1.2f, bh = size * 1.8f;
		rect(dl, x + w - bw - 10, y + 10, bw, bh, alpha(col::bar, 0.92f), bh / 2);
		text(dl, bold(), size, x + w - bw - 10 + (bw - ls.x) / 2, y + 10 + (bh - ls.y) / 2, col::text, label.c_str());
	}
}

// What the library marks on a cover in its lists: a star on a favourite (in
// the grid; the shelves have a shelf of them), and a hidden game that is
// listed after all is dimmed, under an eye struck through.
void coverMarks(ImDrawList *dl, const Game& g, float x, float y, float w, float h, float r, bool star)
{
	if (g.hidden)
		rect(dl, x, y, w, h, alpha(col::bgTop, 0.64f), r);
	const float size = std::clamp(w * 0.075f, 16.f, 22.f), bh = size * 1.8f;
	float bx = x + 10;
	auto badge = [&](const char *icon, ImU32 colour) {
		const ImVec2 is = textSize(regular(), size, icon);
		const float bw = std::max(bh, is.x + size);
		rect(dl, bx, y + 10, bw, bh, alpha(col::bar, 0.92f), bh / 2);
		text(dl, regular(), size, bx + (bw - is.x) / 2, y + 10 + (bh - is.y) / 2, colour, icon);
		bx += bw + 6;
	};
	if (star && g.favourite)
		badge(ICON_FA_STAR, col::warm);
	if (g.hidden)
		badge(ICON_FA_EYE_SLASH, col::text);
}

struct Shelf
{
	std::string name;
	std::vector<size_t> items;	// indexes into games
	int focus = 0;
	float scroll = 0;	// in cards, animated
	float focusAnim = -1;	// where the focus ring is, on its way to focus
};

// The library as one tab shows it. Each tab keeps its own (the shelf, the
// focus, the scroll), put aside while another is open.
struct LibraryState
{
	int source = Internal;
	std::vector<Shelf> shelves;
	int shelf = 0;
	float shelfAnim = 0;
	bool details = false;
	float detailsAnim = 0;
	float heroFade = 1;
	std::string heroPath;
	// The grid and list views: every game of the tab, by title.
	std::vector<size_t> flat;
	int flatFocus = 0;
	std::string flatPath;	// the focused game, which survives a new scan
	float flatScroll = 0;	// grid: rows; list: rows
	// Where the focus is in the grid (a column and a row) and in the list (a
	// row), on its way to the focused game.
	float ringColumn = -1, ringRow = 0, listRow = -1;
	// What the shelves and the flat list were last made for (listsKey).
	size_t shelvesKey = 0, flatKey = 0;
	// The letter L2 / R2 last jumped to, shown for a moment.
	char letter = 0;
	double letterAt = -10;
} lib;
LibraryState otherTabs[SourceCount];
bool sourceChosen;
// The Home place is showing in place of the library (the top bar's first place).
bool homeActive = false;
// A game's page asked for from Home: opened once the library has it in focus.
std::string openDetailsFor;
// The Library's focus goes to the game played last: when PSFlyCast starts, and when a game is
// left. Asked for here, done once the lists have the game (a scan may still be finding it), and
// given up at the first button, so that the focus never moves under the player's hand.
bool focusLastPlayed = true;
int openDetailsTries = 0;

// Whether a game of this source is in what the library shows: All shows every place the games are
// stored but the disc drive, which has a place of its own.
bool inSource(int source)
{
	return lib.source == All ? source != Disc : source == lib.source;
}

// The place the top bar lights: Home, or the library's filter.
int activePlace()
{
	return homeActive ? HomeId : lib.source;
}

// What the library is searched for (R3 and the console's keyboard): the games
// whose title has every word of it, in any tab. Empty: every game.
std::string librarySearch;
std::vector<std::string> searchWords;		// its words, in small letters

std::string trimmed(const std::string& given)
{
	const size_t from = given.find_first_not_of(" \t\r\n");
	if (from == std::string::npos)
		return "";
	return given.substr(from, given.find_last_not_of(" \t\r\n") - from + 1);
}

std::string lowered(std::string words)
{
	for (char& c : words)
		c = (char)tolower((unsigned char)c);
	return words;
}

void setSearch(const std::string& given)
{
	librarySearch = trimmed(given);
	searchWords.clear();
	std::string word;
	for (const char c : lowered(librarySearch) + " ")
		if (c == ' ')
		{
			if (!word.empty())
				searchWords.push_back(word);
			word.clear();
		}
		else
			word += c;
	// From the first of what is found, in this tab and the others.
	lib.shelf = 0;
	lib.flatFocus = 0;
	lib.flatPath.clear();
	lib.flatScroll = 0;
	for (LibraryState& other : otherTabs)
	{
		other.shelf = 0;
		other.flatFocus = 0;
		other.flatPath.clear();
		other.flatScroll = 0;
	}
}

std::string searchShelfName()
{
	return "Search: " + librarySearch;
}
// The game on the loading screen.
std::string loadingPath, loadingTitle;

void switchSource(int source)
{
	if (source == lib.source)
		return;
	{
		const std::vector<int> order = placeOrder(false);
		const auto at = [&](int id) { return (int)(std::find(order.begin(), order.end(), id) - order.begin()); };
		entrance.next = at(source) > at(lib.source) ? 1.f : -1.f;
	}
	otherTabs[lib.source] = lib;
	lib = otherTabs[source];
	lib.source = source;
	lib.details = false;
	lib.detailsAnim = 0;
	lib.heroPath.clear();
	ps5::options().source = source;
	ps5::saveOptions();
}

// The tab the library opens on: the one last open, if it is still there.
void chooseSource()
{
	if (!sourceChosen)
	{
		sourceChosen = true;
		lib.source = std::clamp(ps5::options().source, 0, SourceCount - 1);
		// The library opens on Home unless it is chosen to open on itself.
		homeActive = ps5::options().startPage == 0;
	}
	if (lib.source == Usb && !ps5::options().usb)
		switchSource(Internal);
	if (lib.source == Disc && !ps5::options().discDrive)
		switchSource(Internal);
}

const char *regionText(u32 r);

enum View { Shelves, Grid, List };

View view()
{
	return (View)std::clamp(ps5::options().view, 0, 2);
}

// What the open tab's lists depend on, as one number.
size_t listsKey(bool selectDisk)
{
	size_t key = libraryGeneration;
	key = key * 31 + (size_t)lib.source;
	key = key * 31 + (selectDisk ? 1 : 0);
	key = key * 31 + (grouping(selectDisk) ? 1 : 0);
	key = key * 31 + (ps5::options().showHidden ? 1 : 0);
	if (selectDisk)
		key = key * 31 + std::hash<std::string>()(insertedPath);
	key = key * 31 + std::hash<std::string>()(librarySearch);
	return key;
}

bool matchesSearch(const Game& g)
{
	if (searchWords.empty())
		return true;
	const std::string title = lowered(g.title + " " + g.setTitle);
	for (const std::string& word : searchWords)
		if (title.find(word) == std::string::npos)
			return false;
	return true;
}

void buildFlat(bool selectDisk)
{
	const size_t key = listsKey(selectDisk);
	if (key == lib.flatKey)
		return;
	lib.flatKey = key;
	lib.flat.clear();
	for (size_t i = 0; i < games.size(); i++)
		if (inSource(games[i].source) && (!selectDisk || games[i].disc) && !leftOut(games[i], selectDisk)
				&& matchesSearch(games[i]))
			lib.flat.push_back(i);
	std::sort(lib.flat.begin(), lib.flat.end(), [](size_t a, size_t b) {
		return strcasecmp(games[a].title.c_str(), games[b].title.c_str()) < 0;
	});
	// The focus stays on its game when the list changes around it.
	if (!lib.flatPath.empty())
		for (size_t i = 0; i < lib.flat.size(); i++)
			if (games[lib.flat[i]].media.path == lib.flatPath)
				lib.flatFocus = (int)i;
	lib.flatFocus = std::clamp(lib.flatFocus, 0, std::max(0, (int)lib.flat.size() - 1));
}

// The letter a game is filed under: its title's first letter, '#' for a digit.
char letterOf(const Game& g)
{
	for (char c : g.title)
		if (isalnum((unsigned char)c))
			return isdigit((unsigned char)c) ? '#' : (char)toupper((unsigned char)c);
	return '#';
}

// L2 and R2 in a list sorted by title: R2 goes to the first game of the next
// letter, L2 to the first of this letter and, from there, of the one before.
int letterJump(const std::vector<size_t>& items, int focus, int direction)
{
	const int n = (int)items.size();
	if (n == 0)
		return 0;
	focus = std::clamp(focus, 0, n - 1);
	auto letter = [&](int i) { return letterOf(games[items[i]]); };
	int to = focus;
	if (direction > 0)
	{
		while (to < n - 1 && letter(to) == letter(focus))
			to++;
		if (letter(to) == letter(focus))
			to = n - 1;		// the last letter: its last game
	}
	else
	{
		while (to > 0 && letter(to - 1) == letter(focus))
			to--;
		if (to == focus && to > 0)
		{
			to--;
			while (to > 0 && letter(to - 1) == letter(to))
				to--;
		}
	}
	lib.letter = letter(to);
	lib.letterAt = timeNow;
	return to;
}

// The focus follows the game from one view to the next.
void focusPath(const std::string& path)
{
	// The lists may be older than the games (Home asks while the Library is not drawn, after a
	// scan changed the games): an index past them is passed over, and they are made again later.
	lib.flatPath = path;
	for (size_t i = 0; i < lib.flat.size(); i++)
		if (lib.flat[i] < games.size() && games[lib.flat[i]].media.path == path)
			lib.flatFocus = (int)i;
	for (size_t si = 0; si < lib.shelves.size(); si++)
		for (size_t i = 0; i < lib.shelves[si].items.size(); i++)
			if (lib.shelves[si].items[i] < games.size() && games[lib.shelves[si].items[i]].media.path == path
					&& (lib.shelves[si].name != "Recently played" || lib.shelves.size() == 1))
			{
				lib.shelf = (int)si;
				lib.shelves[si].focus = (int)i;
			}
}

// The focus, put back on a game after the lists changed around it: on the
// shelf it was on if the game is still there (the other shelves keep their
// own focus), else where focusPath has it. False when no list has the game
// any more.
bool refocus(const std::string& path, const std::string& shelf)
{
	bool listed = false;
	for (size_t i : lib.flat)
		listed = listed || games[i].media.path == path;
	for (const Shelf& sh : lib.shelves)
		for (size_t i : sh.items)
			listed = listed || games[i].media.path == path;
	if (!listed)
		return false;
	for (size_t si = 0; si < lib.shelves.size(); si++)
		if (lib.shelves[si].name == shelf)
			for (size_t i = 0; i < lib.shelves[si].items.size(); i++)
				if (games[lib.shelves[si].items[i]].media.path == path)
				{
					lib.shelf = (int)si;
					lib.shelves[si].focus = (int)i;
					lib.flatPath = path;
					for (size_t at = 0; at < lib.flat.size(); at++)
						if (games[lib.flat[at]].media.path == path)
							lib.flatFocus = (int)at;
					return true;
				}
	focusPath(path);
	return true;
}

std::string platformText(const Game& g)
{
	return g.media.arcade ? "ARCADE" : "DREAMCAST";
}

std::string metaText(Game& g)
{
	std::string meta;
	if (*regionText(g.art.region))
		meta = regionText(g.art.region);
	if (!g.art.releaseDate.empty())
		meta += (meta.empty() ? "" : "   ·   ") + g.art.releaseDate;
	// A set shown as one entry: which of its discs this is.
	if (setsGrouped && g.setSize > 1)
		meta += (meta.empty() ? "" : "   ·   ") + ("Disc " + std::to_string(g.discOrder) + " of " + std::to_string(g.setSize));
	return meta;
}

void buildShelves(bool selectDisk)
{
	loadRecents();
	updateDiscSets(selectDisk);
	updateMarks();
	const size_t key = listsKey(selectDisk);
	if (key == lib.shelvesKey)
		return;
	lib.shelvesKey = key;
	std::vector<Shelf> shelves;
	if (!librarySearch.empty())
	{
		// One shelf: what was found, by title.
		Shelf found{ searchShelfName() };
		for (size_t i = 0; i < games.size(); i++)
			if (inSource(games[i].source) && (!selectDisk || games[i].disc) && !leftOut(games[i], selectDisk)
					&& matchesSearch(games[i]))
				found.items.push_back(i);
		std::sort(found.items.begin(), found.items.end(), [](size_t a, size_t b) {
			return strcasecmp(games[a].title.c_str(), games[b].title.c_str()) < 0;
		});
		if (!found.items.empty())
			shelves.push_back(found);
		for (const auto& old : lib.shelves)
			if (!shelves.empty() && old.name == shelves[0].name)
			{
				shelves[0].focus = std::clamp(old.focus, 0, (int)shelves[0].items.size() - 1);
				shelves[0].scroll = old.scroll;
				shelves[0].focusAnim = old.focusAnim;
			}
		lib.shelves = std::move(shelves);
		lib.shelf = 0;
		return;
	}
	if (!selectDisk)
	{
		Shelf recent{ "Recently played" };
		for (const auto& path : recentPaths)
			for (size_t i = 0; i < games.size(); i++)
				if (games[i].media.path == path && inSource(games[i].source))
				{
					// A set is there once, by the disc that stands for it.
					size_t shown = i;
					if (hiddenDisc(games[i], selectDisk))
						for (size_t disc : discSets[games[i].set])
							if (games[disc].front)
								shown = disc;
					if (!leftOut(games[shown], selectDisk)
							&& std::find(recent.items.begin(), recent.items.end(), shown) == recent.items.end())
						recent.items.push_back(shown);
				}
		if (!recent.items.empty())
			shelves.push_back(recent);
		// The favourites, by title: the tab's Dreamcast and arcade games alike.
		Shelf favourites{ "Favourites" };
		for (size_t i = 0; i < games.size(); i++)
			if (games[i].favourite && inSource(games[i].source) && !leftOut(games[i], selectDisk))
				favourites.items.push_back(i);
		std::sort(favourites.items.begin(), favourites.items.end(), [](size_t a, size_t b) {
			return strcasecmp(games[a].title.c_str(), games[b].title.c_str()) < 0;
		});
		if (!favourites.items.empty())
			shelves.push_back(favourites);
	}
	else
	{
		// The running game's own discs first, in their order.
		Shelf own{ "This game's discs" };
		for (const Game& g : games)
			if (g.media.path == insertedPath && !g.set.empty() && inSource(g.source))
				own.items = discSets[g.set];
		if (!own.items.empty())
			shelves.push_back(own);
	}
	Shelf all{ selectDisk ? "Choose a disc" : "All games" };
	Shelf arcade{ "Arcade" };
	for (size_t i = 0; i < games.size(); i++)
	{
		if (!inSource(games[i].source) || (selectDisk && !games[i].disc) || leftOut(games[i], selectDisk))
			continue;
		if (!selectDisk && games[i].media.arcade)
			arcade.items.push_back(i);
		else
			all.items.push_back(i);
	}
	for (Shelf *shelf : { &all, &arcade })
		std::sort(shelf->items.begin(), shelf->items.end(), [](size_t a, size_t b) {
			return strcasecmp(games[a].title.c_str(), games[b].title.c_str()) < 0;
		});
	if (!all.items.empty())
		shelves.push_back(all);
	if (!arcade.items.empty())
		shelves.push_back(arcade);
	// Keep the focus where it was.
	for (auto& s : shelves)
		for (const auto& old : lib.shelves)
			if (old.name == s.name)
			{
				s.focus = std::clamp(old.focus, 0, std::max(0, (int)s.items.size() - 1));
				s.scroll = old.scroll;
				s.focusAnim = old.focusAnim;
			}
	lib.shelves = std::move(shelves);
	lib.shelf = std::clamp(lib.shelf, 0, std::max(0, (int)lib.shelves.size() - 1));
}

// A network disc being inserted: off this thread, which the share must not
// hold up (its NAS may be waking), behind the loading screen.
struct DiscSwap
{
	std::future<void> task;
	bool active = false;
	bool cancelling = false;
	bool fromQuickMenu = false;		// asked for in the quick menu: it is where a cancel or failure returns
} discSwap;

// stateSlot: the state the game starts from (0-based), or -1 for a fresh start.
void stopCardSync();		// bigpicture_cards.inc

// The folder save states are written in (Settings > Games and saves > Folders) is not there: a
// drive pulled out. A game does not start on PSFlyCast's own folder unasked, or its saves would
// look gone until the drive is back. Said yes once, it is not asked again until the next start.
struct FolderAsk
{
	bool open = false;
	std::string acceptedFor;	// the folder that was said yes to going without
	std::string path;			// the game
	std::string folder;			// the one that is not there
	int slot = -1;
} folderAsk;

void launch(Game& g, bool selectDisk, int stateSlot = -1)
{
	// One network disc at a time: the one going in is waited for (discSwapScreen).
	if (selectDisk && discSwap.active)
	{
		ps5::sound::cue(ps5::sound::Cue::Refuse);
		return;
	}
	// (A game that is running is restarted on the folders it started with: no question there.)
	if (!selectDisk && !game_started)
	{
		// Flycast is handed the folders as they are now (a drive plugged in or pulled out since).
		ps5::applyFolders();
		const ps5::folders::Resolved folders = ps5::folders::resolveNow(ps5::folders::States);
		if (folders.askFirst && !folders.missing.empty() && folders.missing[0] != folderAsk.acceptedFor)
		{
			folderAsk.open = true;
			folderAsk.path = g.media.path;
			folderAsk.folder = folders.missing[0];
			folderAsk.slot = stateSlot;
			return;
		}
	}
	// The memory cards' sync makes no change here once the game has them (bigpicture_cards.inc).
	stopCardSync();
	ps5::pad::menuBuzz(0.7f, 180);	// the start's buzz (OGBox's, PSWin's)
	ensureArt(g);
	loadingPath = g.media.path;
	loadingTitle = g.title.empty() ? get_file_basename(g.media.fileName) : g.title;
	// The share is the game's from here on: a scan in progress gives way.
	if (g.source == Network)
		net.scanner.abandon();
	insertedPath = g.media.path;
	if (selectDisk && g.source == Network)
	{
		ps5::smb::beginLoad();
		discSwap.active = true;
		discSwap.cancelling = false;
		discSwap.fromQuickMenu = false;
		const std::string path = g.media.path;
		discSwap.task = std::async(std::launch::async, [path] { emu.insertGdrom(path); });
		return;
	}
	if (selectDisk)
	{
		try {
			emu.insertGdrom(g.media.path);
			gui_setState(GuiState::Closed);
		} catch (const FlycastException& e) {
			gui_error(e.what());
		}
		return;
	}
	// The library's video ends with the library.
	ps5::video::stop();
	::settings.content.title = loadingTitle;
	ps5::games::loadStateAtStart(stateSlot);
	if (g.source == Network)
		ps5::smb::beginLoad();
	else
		ps5::smb::forgetImages();
	gameStarted(g.media.path);
	gui_start_game(g.media.path);
}

// Cross on a game: launch, or first the question of where it was left (further down).
void playGame(Game& g, bool selectDisk);

// ---- a forwarder's request
//
// `--rom <path or name>` (ps5::launchRequest) starts a game once the library
// has found the games: a full path, a path from the title's folder, or the
// game's name (its title, or its file's name with or without the extension;
// a part of a title counts when only one game has it). `--exit-after-game`
// closes the title when that game is closed. A game that is not found says so.
void forwarderTick(bool selectDisk)
{
	static enum { Waiting, Running, Done } state = Waiting;
	static double began = -1;
	static bool sawGame = false;
	const ps5::LaunchRequest& req = ps5::launchRequest;
	if (state == Done || (req.rom.empty() && !req.exitAfterGame))
		return;
	if (began < 0)
		began = timeNow;
	if (state == Running)
	{
		if (game_started)
			sawGame = true;
		else if (sawGame)
		{
			state = Done;
			if (req.exitAfterGame)
			{
				ps5::diag::mark("launch: the game was closed; --exit-after-game closes the title");
				dc_exit();
			}
		}
		return;
	}
	if (req.rom.empty() || game_started || selectDisk)
	{
		state = Done;
		return;
	}
	auto exists = [](const std::string& path) {
		struct stat st;
		return stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode);
	};
	auto lower = [](std::string text) {
		for (char& c : text)
			c = (char)tolower((unsigned char)c);
		return text;
	};
	auto start = [&](const std::string& path) {
		ps5::diag::mark("launch: --rom starts %s", path.c_str());
		state = Running;
		for (Game& g : games)
			if (g.media.path == path)
			{
				launch(g, false);
				return;
			}
		loadingPath = path;
		loadingTitle = get_file_basename(path);
		insertedPath = path;
		gui_start_game(path);
	};
	// A path that is there needs no wait for the scans.
	if (!req.rom.empty() && req.rom[0] == '/' && exists(req.rom))
		return start(req.rom);
	if (exists(ps5::rootDir + req.rom))
		return start(ps5::rootDir + req.rom);
	// A name: after the games folders (and the share, if there is one) were looked through.
	const bool looking = !scanner().done() || net.scanning || net.wanted;
	if (looking && timeNow - began < 90)
		return;
	const std::string wanted = lower(req.rom);
	const Game *exact = nullptr;
	std::vector<const Game *> partial;
	for (const Game& g : games)
	{
		const std::string file = lower(g.media.fileName);
		const std::string bare = lower(get_file_basename(g.media.fileName));
		if (lower(g.title) == wanted || file == wanted || bare == wanted)
		{
			exact = &g;
			break;
		}
		if (lower(g.title).find(wanted) != std::string::npos || file.find(wanted) != std::string::npos)
			partial.push_back(&g);
	}
	if (exact == nullptr && partial.size() == 1)
		exact = partial[0];
	if (exact != nullptr)
		return start(exact->media.path);
	state = Done;
	ps5::diag::mark("launch: --rom \"%s\": no game found (%d games looked through)", req.rom.c_str(), (int)games.size());
	gui_error(partial.empty() ? "No game found for \"" + req.rom + "\"."
			: "More than one game fits \"" + req.rom + "\": the name is not enough to tell which.");
}

const char *regionText(u32 r)
{
	static std::string s;
	s.clear();
	if (r & GameBoxart::USA) s += "USA ";
	if (r & GameBoxart::EUROPE) s += "Europe ";
	if (r & GameBoxart::JAPAN) s += "Japan ";
	if (!s.empty())
		s.pop_back();
	return s.c_str();
}

// A tab with no games: what it shows, and what to do about it.
void emptyLibrary(ImDrawList *dl, bool selectDisk)
{
	const std::string root = shownRoot();
	std::string title, body, foot = "Press Square to scan again.";
	bool busy = false;
	if (!librarySearch.empty())
	{
		title = "No game here matches";
		body = "\"" + librarySearch + "\"\n\nThe titles of this tab's games were searched for every word of it.\n"
				"L1 and R1 look in the other tabs.";
		foot = "Press R3 to search for something else, or Circle to show every game.";
	}
	else if (lib.source == Network)
	{
		const std::vector<std::string>& folders = ps5::smb::gameFolders();
		std::string named;
		for (const std::string& folder : folders)
			named += (named.empty() ? "" : "\n") + folder.substr(6);
		if (folders.empty())
		{
			title = "No network share yet";
			body = "PSFlyCast reads games from an SMB share (Windows sharing, a NAS).\n"
					"Name the folder in\n" + root + "network.cfg\n\n"
					"path = 192.168.1.10/Share/Folder\n"
					"user = guest\n"
					"password =";
			foot = "Then start PSFlyCast again.";
		}
		else if (net.scanning || net.wanted)
		{
			busy = true;
			title = "Looking for games on the share";
			const std::string doing = ps5::smb::status().text;
			body = named + "\n\n" + (doing.empty() ? "Reading the folders..." : doing + "\nA NAS that let its disks sleep takes a while to answer.");
			foot = "";
		}
		else if (!net.error.empty())
		{
			title = net.unreachable ? "The share did not answer" : "The folder could not be read";
			body = named + "\n\n" + net.error;
			foot = "Press Square to try again.";
		}
		else
		{
			title = selectDisk ? "No disc images on the share" : "No games on the share";
			body = named + "\n\nDisc images: .chd  .gdi  .cdi  .cue     Arcade: .zip  .7z";
		}
	}
	else if (lib.source == Disc)
	{
		title = "No disc in a drive";
		const std::string reason = ps5::disc::noDriveReason();
		if (!reason.empty())
		{
			title = "No disc drive found";
			body = reason;
		}
		else
		{
			for (const ps5::disc::Info& d : ps5::disc::list())
			{
				if (d.onUsb == false)
					continue;
				body += (body.empty() ? "" : "\n\n") + (d.drive.empty() ? d.device : d.drive) + ": " + d.state;
				if (!d.problem.empty())
					body += "\n" + d.problem;
			}
			if (body.empty())
				body = "Insert a Dreamcast disc.";
		}
		foot = "The drive is looked at every two seconds.";
	}
	else if (lib.source == Usb)
	{
		if (!ps5::elevated)
		{
			title = "USB drives are not available";
			body = "PSFlyCast leaves its sandbox to read USB drives, and that takes elfldr "
					"running on the console (port 9021) when PSFlyCast starts.";
			foot = "Start elfldr, then start PSFlyCast again.";
		}
		else if (ps5::usbDirs.empty())
		{
			title = "No game folder on a USB drive";
			body = "Put your games in a folder named\nflycast, dreamcast, dc, naomi, atomiswave or arcade\n"
					"at the top of the drive.\n\nDisc images: .chd  .gdi  .cdi  .cue     Arcade: .zip  .7z";
			foot = "Press Square to look again.";
		}
		else
		{
			title = selectDisk ? "No disc images on the USB drive" : "No games on the USB drive";
			for (const std::string& dir : ps5::usbDirs)
				body += (body.empty() ? "" : "\n") + dir;
			body += "\n\nDisc images: .chd  .gdi  .cdi  .cue     Arcade: .zip  .7z";
		}
	}
	else
	{
		title = selectDisk ? "No disc images found" : "Your library is empty";
		body = "Copy your games to\n" + root + "games/\n"
				"or add a folder in Settings > Games and saves > Folders.\n\n"
				"Disc images: .chd  .gdi  .cdi  .cue     Arcade: .zip  .7z\n"
				"BIOS files (optional, recommended): " + root + "bios/\n"
				"Covers (optional): " + root + "covers/<game file name>.png";
	}
	const float w = 1100, h = 460;
	const float x = (W - w) / 2, y = 250;
	rect(dl, x, y, w, h, col::panel, 24);
	spinMark(dl, x + 120, y + 130, 52);
	if (busy)
	{
		// An arc going round the mark while the share is asked.
		const float turn = (float)timeNow * 3.2f;
		dl->PathClear();
		dl->PathArcTo(V(x + 120, y + 130), 74 * S, turn, turn + IM_PI * 0.7f, 24);
		dl->PathStroke(col::accent, 0, 6 * S);
	}
	text(dl, bold(), 46, x + 220, y + 80, col::text, title.c_str());
	text(dl, regular(), 28, x + 220, y + 150, col::dim, body.c_str(), w - 280);
	text(dl, regular(), 24, x + 220, y + h - 64, col::faint, foot.c_str());
}

// ---- the details panel: the game, its description, and what can be done
// with it before it starts - play, start from a saved state, options of its
// own, cheats - and Manage: a favourite or not, hidden or not, its cover, and
// how long it was played.

// A game's ID, under which Flycast keeps its own options and its cheats are
// kept: the one learned when it last ran, else a local disc's product number
// as the scraper read it. Empty for a network or arcade game not started yet.
std::string gameIdOf(const Game& g)
{
	const std::string known = ps5::games::knownId(g.media.path);
	if (!known.empty())
		return known;
	// Not the generic "T0000": Flycast takes the volume's name for that one when it runs.
	if (g.disc && !g.media.arcade && g.source != Network && g.art.uniqueId != "T0000" && g.art.uniqueId != "T0000M")
		return g.art.uniqueId;
	return "";
}

// The options a game can have of its own: Flycast's per-game settings, a
// section of emu.cfg named after the game's ID with one entry for each option
// that differs from the Settings.
//
// One table for three screens, so that none of them lacks what another has:
// the Settings (the value for every game), Details > Options in the library
// (a game's own values, written to its section) and the quick menu's "Game
// options" (the running game's own values: in effect at once, and written to
// its section when the page is left).
struct GameOption
{
	// Own: a Flycast option that only a game has here (the Settings do not
	// show it): what is right for one game and wrong for the rest.
	enum Category { Video, Audio, System, Controls, Patch, Own };
	const char *label;
	const char *desc;
	// In a game's section of emu.cfg: the option's section, a dot, its name.
	// Null for what is not a Flycast option and is the same for every game
	// (the controller's vibration and dead zone).
	const char *key;
	bool isBool;
	std::vector<const char *> names;
	std::vector<int> values;
	Category category;
	bool nextStart;					// a running game takes it the next time it starts
	std::function<int()> get;		// the value in effect
	std::function<void(int)> set;
	int step = 0;					// a range (a slider in the Settings): its step
	const char *unit = "";
	// A game patch (ps5_patches.cpp): its kind. Offered for the games that
	// have one, and never in the Settings: it is a game's or nobody's.
	const char *patch = nullptr;
	// A choice made of several of the emulator's options (transparency sorting
	// is the renderer, how it sorts and its layers): those options, and for
	// each choice the value of each, or Any where the choice leaves it alone.
	// The values of such an option are the choices' indices.
	struct Part
	{
		const char *key;
		bool isBool;
		std::function<int()> get;
		std::function<void(int)> set;
	};
	static constexpr int Any = INT_MIN;
	std::vector<Part> parts;
	std::vector<std::vector<int>> combos;
	// The choice shown when the parts' values are none of the combos (-1: none
	// of them, shown as the number).
	int unmatched = -1;
	// Values no longer offered that players' settings still have, and the one each is now.
	std::vector<std::pair<int, int>> retired;
	// Of a combined choice: makes the parts' values what they come to, before a choice is looked for.
	void (*comesTo)(std::vector<int>& values) = nullptr;
	// Of a combined choice whose parts have rows of their own as well: what a part becomes when a
	// choice that sets it is left for one that does not (Any: it stays). A game keeps its own value of
	// a part that its choice leaves alone.
	std::vector<int> left;
};

std::shared_ptr<GamepadDevice> pad1();

// A range of numbers, each a choice.
GameOption range(const char *label, const char *desc, const char *key, int low, int high, int step, const char *unit,
		GameOption::Category category, std::function<int()> get, std::function<void(int)> set)
{
	static std::deque<std::string> names;		// kept: the options point at them
	GameOption o{ label, desc, key, false, {}, {}, category, false, std::move(get), std::move(set), step, unit };
	for (int v = low; v <= high; v += step)
	{
		names.push_back(std::to_string(v) + unit);
		o.names.push_back(names.back().c_str());
		o.values.push_back(v);
	}
	return o;
}

template<typename T>
GameOption onOff(const char *label, const char *desc, const char *key, T& opt, GameOption::Category category,
		bool nextStart = false)
{
	GameOption o{ label, desc, key, true, { "Off", "On" }, { 0, 1 }, category, nextStart };
	o.get = [&opt] { return opt.get() ? 1 : 0; };
	o.set = [&opt](int v) { opt.set(v != 0); };
	return o;
}

template<typename T>
GameOption pick(const char *label, const char *desc, const char *key, std::vector<const char *> names,
		std::vector<int> values, T& opt, GameOption::Category category, bool nextStart = false)
{
	GameOption o{ label, desc, key, false, std::move(names), std::move(values), category, nextStart };
	o.get = [&opt] { return (int)opt.get(); };
	o.set = [&opt](int v) { opt.set((std::decay_t<decltype(opt.get())>)v); };
	return o;
}

// A choice some of whose values are no longer offered (GameOption::retired).
GameOption retire(GameOption o, std::vector<std::pair<int, int>> values)
{
	o.retired = std::move(values);
	o.get = [get = o.get, retired = o.retired] {
		const int value = get();
		for (const auto& [old, now] : retired)
			if (old == value)
				return now;
		return value;
	};
	return o;
}

// A game patch's switch: kept in the running game's section of emu.cfg (where
// Details > Options keeps it for a game that is not running).
GameOption patchSwitch(const char *label, const char *desc, const char *key, const char *kind)
{
	GameOption o{ label, desc, key, true, { "Off", "On" }, { 0, 1 }, GameOption::Patch, true };
	o.patch = kind;
	o.get = [key] { return config::loadBool(::settings.content.gameId, key, false) ? 1 : 0; };
	o.set = [key](int v) {
		const std::string& id = ::settings.content.gameId;
		if (id.empty())
			return;
		if (v != 0)
			config::saveBool(id, key, true);
		else
			config::deleteEntry(id, key);
	};
	return o;
}

// What only a game can have, and is no patch from the list: kept like a
// patch's switch, in the game's section of emu.cfg. The first choice is off.
GameOption ownChoice(const char *label, const char *desc, const char *key, std::vector<const char *> names,
		std::vector<int> values)
{
	GameOption o{ label, desc, key, false, std::move(names), std::move(values), GameOption::Patch, true };
	const int off = o.values[0];
	o.get = [key, off] { return config::loadInt(::settings.content.gameId, key, off); };
	o.set = [key, off](int v) {
		const std::string& id = ::settings.content.gameId;
		if (id.empty())
			return;
		if (v != off)
			config::saveInt(id, key, v);
		else
			config::deleteEntry(id, key);
	};
	return o;
}

template<typename T>
GameOption::Part part(const char *key, T& opt)
{
	using V = std::decay_t<decltype(opt.get())>;
	return { key, std::is_same_v<V, bool>, [&opt] { return (int)opt.get(); }, [&opt](int v) { opt.set((V)v); } };
}

// Which choice the parts' values make: of those whose values they all have, the one that says the most.
int comboOf(const GameOption& option, std::vector<int> values)
{
	if (option.comesTo != nullptr)
		option.comesTo(values);
	int best = option.unmatched;
	int bestSaid = -1;
	for (size_t c = 0; c < option.combos.size(); c++)
	{
		bool same = true;
		int said = 0;
		for (size_t i = 0; i < values.size() && same; i++)
			if (option.combos[c][i] != GameOption::Any)
			{
				same = option.combos[c][i] == values[i];
				said++;
			}
		if (same && said > bestSaid)
		{
			best = (int)c;
			bestSaid = said;
		}
	}
	return best;
}

// The choice the parts' values in effect make.
std::function<int()> choiceInEffect(const GameOption& option)
{
	return [option] {
		std::vector<int> values;
		for (const GameOption::Part& part : option.parts)
			values.push_back(part.get());
		return comboOf(option, values);
	};
}

// One choice over several options (GameOption::parts).
GameOption combined(const char *label, const char *desc, std::vector<const char *> names,
		std::vector<GameOption::Part> parts, std::vector<std::vector<int>> combos, GameOption::Category category)
{
	GameOption o{ label, desc, parts[0].key, false, std::move(names), {}, category, false };
	for (size_t c = 0; c < combos.size(); c++)
		o.values.push_back((int)c);
	o.parts = std::move(parts);
	o.combos = std::move(combos);
	const GameOption copy = o;
	o.get = choiceInEffect(o);
	o.set = [copy](int choice) {
		if (choice < 0 || choice >= (int)copy.combos.size())
			return;
		for (size_t i = 0; i < copy.parts.size(); i++)
			if (copy.combos[choice][i] != GameOption::Any)
				copy.parts[i].set(copy.combos[choice][i]);
	};
	return o;
}

// The four options that make a game look as the Dreamcast drew it, as one
// switch: on when all four have the console's values (accurate mipmaps,
// 16-bit colour, the flicker filter, the game's own texture filtering).
// Turning it off gives the four back the values they had when it was turned
// on, or the usual ones (no accurate mipmaps, 32-bit colour, no flicker filter,
// linear filtering) when it was not turned on here. A game's own choice is
// kept as its four values, those of "On" or the usual ones.
GameOption originalLook()
{
	GameOption o = combined("Original look",
			"Show games as the Dreamcast drew them: its texture filtering and mipmaps, 16-bit colour with dither, and the flicker filter in TV modes.",
			{ "Off", "On" },
			{ part("config.rend.AccurateMipmaps", config::AccurateMipmaps),
					part("config.rend.Original16BitColour", config::Original16Bit),
					part("config.rend.FlickerFilter", config::FlickerFilter),
					part("config.rend.TextureFiltering", config::TextureFiltering) },
			{ { 0, 0, 0, 2 }, { 1, 1, 1, 0 } }, GameOption::Video);
	o.isBool = true;
	o.unmatched = 0;		// any other values: off
	auto original = [] {
		return config::AccurateMipmaps && config::Original16Bit && config::FlickerFilter && config::TextureFiltering == 0;
	};
	// The values before it was turned on.
	static int before[4] = { 0, 0, 0, 2 };
	o.get = [original] { return original() ? 1 : 0; };
	o.set = [original](int v) {
		if (v != 0)
		{
			if (!original())
			{
				before[0] = config::AccurateMipmaps ? 1 : 0;
				before[1] = config::Original16Bit ? 1 : 0;
				before[2] = config::FlickerFilter ? 1 : 0;
				before[3] = config::TextureFiltering;
			}
			config::AccurateMipmaps.set(true);
			config::Original16Bit.set(true);
			config::FlickerFilter.set(true);
			config::TextureFiltering.set(0);
		}
		else if (original())
		{
			// Values that were the original look themselves give the usual ones.
			const bool same = before[0] && before[1] && before[2] && before[3] == 0;
			config::AccurateMipmaps.set(!same && before[0] != 0);
			config::Original16Bit.set(!same && before[1] != 0);
			config::FlickerFilter.set(!same && before[2] != 0);
			config::TextureFiltering.set(same ? 2 : before[3]);
		}
	};
	return o;
}

// "4.5x" for 2160 lines.
std::string timesNative(int lines)
{
	char text[16];
	snprintf(text, sizeof(text), "%gx", lines / 480.);
	return text;
}

const char *internalResolutionWords()
{
	const std::string lines = std::to_string(ps5::screenLines());
	static const std::string words = "Internal render resolution. Higher is better, but more demanding on the GPU. Native is the Dreamcast's own 640 x 480. "
			"Your Output resolution has " + lines + " lines: " + timesNative(ps5::screenLines())
			+ " draws exactly those, and every size above it makes the picture cleaner still (Anti-aliasing's SSAA choices).";
	return words.c_str();
}

// Every way of smoothing edges, one at a time or together where that helps: SMAA over the finished
// picture (ps5_aa.h), MSAA as the 3D shapes are drawn (rend/vulkan/drawer.cpp), and SSAA, the whole
// picture drawn larger than the screen and brought down with a filter (ps5_supersampling.h).
GameOption antiAliasing()
{
	namespace ss = ps5::supersampling;
	constexpr int Any = GameOption::Any;
	constexpr int PerTriangle = (int)RenderType::Vulkan;
	enum { Msaa, Smaa, Sorting, Size, Filter };
	static const std::pair<ss::Preset, const char *> presets[] = { { ss::Performance, "SSAA Performance" },
			{ ss::Balanced, "SSAA Balanced" }, { ss::Quality, "SSAA Quality" }, { ss::Smooth, "SSAA Smooth" },
			{ ss::Ultra, "SSAA Ultra" } };
	static std::string labels[std::size(presets)];

	std::vector<const char *> names = { "Off", "SMAA", "MSAA 2x", "MSAA 2x + SMAA", "MSAA 4x", "MSAA 4x + SMAA" };
	std::vector<std::vector<int>> combos = {
		{ 1, 0, Any, Any, Any }, { 1, 1, Any, Any, Any },
		{ 2, 0, PerTriangle, Any, Any }, { 2, 1, PerTriangle, Any, Any },
		{ 4, 0, PerTriangle, Any, Any }, { 4, 1, PerTriangle, Any, Any },
	};
	const int firstSsaa = (int)combos.size();
	for (size_t i = 0; i < std::size(presets); i++)
	{
		const int lines = ss::linesFor(presets[i].first, ps5::screenLines());
		labels[i] = std::string(presets[i].second) + " (" + timesNative(lines) + ")";
		names.push_back(labels[i].c_str());
		combos.push_back({ 1, 0, Any, lines, ss::filterFor(presets[i].first) });
	}
	GameOption o = combined("Anti-aliasing",
			"Smooths jagged edges. SMAA: over the finished picture, light. MSAA: 3D edges as they are drawn, textures stay sharp; switches Transparency sorting to Per-triangle. SSAA: draws everything larger, then shrinks it. The cleanest and the heaviest; sets Internal resolution.",
			std::move(names),
			{ part("config.rend.MultiSampling", config::MultiSampling), part("ps5.SMAA", ps5::aa::Smaa),
					part("config.pvr.rend", config::RendererType), part("config.rend.Resolution", config::RenderResolution),
					part("ps5.Downsampling", ps5::aa::Downsampling) },
			std::move(combos), GameOption::Video);
	// Per-pixel sorting draws without MSAA, whatever its setting says.
	o.comesTo = [](std::vector<int>& values) {
		if (values[Sorting] != PerTriangle)
			values[Msaa] = 1;
	};
	o.left = { Any, Any, Any, ps5::screenLines(), 0 };
	o.get = choiceInEffect(o);
	// SSAA and MSAA give back the size and the sorting there were before them.
	o.set = [get = o.get, choose = o.set, parts = o.parts, left = o.left, firstSsaa](int v) {
		static int size = 0, filter = 0, sorting = -1;
		const auto isSsaa = [&](int choice) { return choice >= firstSsaa; };
		const auto isMsaa = [&](int choice) { return choice >= 2 && choice < firstSsaa; };
		const int now = get();
		if (v == now)
			return;
		if (isSsaa(v) && !isSsaa(now))
		{
			size = parts[Size].get();
			filter = parts[Filter].get();
		}
		else if (!isSsaa(v) && isSsaa(now))
		{
			parts[Size].set(size != 0 ? size : left[Size]);
			parts[Filter].set(size != 0 ? filter : left[Filter]);
		}
		if (isMsaa(v) && !isMsaa(now))
			sorting = parts[Sorting].get();
		else if (!isMsaa(v) && isMsaa(now) && sorting >= 0)
			parts[Sorting].set(sorting);
		choose(v);
	};
	return o;
}

// The graphics chip's (rend/vulkan/texture_enhancer.h), or xBRZ on the processor, for drawn 2D art: it
// also does textures whose picture keeps changing, such as a sprite's.
GameOption textureUpscaling()
{
	constexpr int Any = GameOption::Any;
	GameOption o = combined("Texture upscaling",
			"Redraw the game's textures larger. Edge-keeping: smoother, cleaner edges, at little cost. Real-ESRGAN: a trained network that also redraws the detail; uses more of the GPU. xBRZ: for hand-drawn 2D games only; uses the CPU.",
			{ "Off", "Edge-keeping", "Real-ESRGAN", "xBRZ (2D pixel art)" },
			{ part("config.rend.TextureUpscaleGpu", config::TextureUpscaleGpu), part("config.rend.TextureUpscale2", config::TextureUpscale),
					part("config.rend.MaxFilteredTextureSize", config::MaxFilteredTextureSize) },
			{ { 0, 1, Any }, { 1, Any, Any }, { 2, Any, Any }, { 0, 4, 256 } }, GameOption::Video);
	o.unmatched = 3;		// xBRZ at another size, from when that had rows of its own: it stays as it was
	o.get = choiceInEffect(o);
	return o;
}

const std::vector<GameOption>& gameOptions()
{
	using G = GameOption;
	static const std::vector<GameOption> rows = {
		patchSwitch("60 FPS patch", "Modify the game so that it runs at 60 frames per second. Disable it if the game runs too fast or glitches.",
				"ps5.patch.60fps", "60fps"),
		patchSwitch("Widescreen patch",
				"Modify the game so that it draws a 16:9 picture itself. For games that Widescreen game patches does not support.",
				"ps5.patch.widescreen", "widescreen"),
		ownChoice("Object draw distance",
				"Draw objects and enemies from further away. Supported games only. Experimental: higher values may slow down or break the game.",
				"ps5.drawdist", { "Off", "1.5x", "2x", "3x", "5x" }, { 100, 150, 200, 300, 500 }),

		originalLook(),
		combined("Transparency sorting",
				"Per-triangle: fast but may produce graphical glitches. Per-strip: faster but may produce graphical glitches. Per-pixel: slower but accurate.",
				{ "Per-triangle", "Per-strip", "Per-pixel" },
				{ part("config.pvr.rend", config::RendererType), part("config.rend.PerStripSorting", config::PerStripSorting) },
				{ { (int)RenderType::Vulkan, 0 }, { (int)RenderType::Vulkan, 1 }, { (int)RenderType::Vulkan_OIT, G::Any } },
				G::Video),
		// Flycast's own "Maximum Layers", 8 to 128. For some games Flycast
		// itself sets a number that is none of these (core/emulator.cpp): it
		// is shown as that number (oddValue).
		pick("Per-pixel layers",
				"Maximum number of transparent layers. May need to be increased for some complex scenes. Decreasing it may improve performance.",
				"config.rend.PerPixelLayers", { "8", "16", "32", "64", "96", "128" }, { 8, 16, 32, 64, 96, 128 },
				config::PerPixelLayers, G::Video),
		pick("Internal resolution", internalResolutionWords(), "config.rend.Resolution",
				{ "Native (480p)", "2x (960p)", "2.25x (1080p)", "3x (1440p)", "4x (1920p)", "4.5x (2160p)", "5x (2400p)",
						"6x (2880p)", "7x (3360p)", "8x (3840p)", "9x (4320p)", "10x (4800p)" },
				{ std::begin(ps5::supersampling::Sizes), std::end(ps5::supersampling::Sizes) }, config::RenderResolution, G::Video),
		antiAliasing(),
		retire(pick("Screen upscaling", "How a picture smaller than the screen is stretched to it. Off is the closest to the game; CAS and FSR 1 (soft) are crisper; FSR 1 (sharp) and NIS sharpen most, and add grain. Sharp bilinear keeps pixels square, for 2D games up to 2x. Scanlines and CRT imitate an old TV.",
				"ps5.Upscaling", { "Off", "CAS", "FSR 1 (soft)", "FSR 1 (sharp)", "NIS", "Sharp bilinear", "Scanlines", "CRT" },
				{ ps5::UpscalingOff, ps5::UpscalingCas, ps5::UpscalingFsrSoft, ps5::UpscalingFsrSharp, ps5::UpscalingNis,
						ps5::UpscalingSharpBilinear, ps5::UpscalingScanlines, ps5::UpscalingCrt },
				ps5::Upscaling, G::Video), { { ps5::UpscalingFsr, ps5::UpscalingFsrSoft } }),
		pick("Sharpening", "How strongly NIS, a choice of Screen upscaling, sharpens.", "ps5.Sharpening", { "Soft", "Normal", "Sharp" }, { 0, 1, 2 },
				ps5::Sharpening, G::Video),
		onOff("Widescreen", "Draw geometry outside of the normal 4:3 aspect ratio. May produce graphical glitches in the revealed areas.", "config.rend.WideScreen",
				config::Widescreen, G::Video),
		[] {
			// Flycast's own settings grey this out with "Super widescreen" and
			// grey out "Horizontal stretching" with this. Neither is among
			// these options (a television is never wider than 16:9), so the
			// first rule is kept here, for an emu.cfg that has super widescreen
			// on: it is then not turned on.
			GameOption o = onOff("Stretch to fill",
					"Stretch the picture to fill the entire screen.",
					"config.rend.StretchToFill", config::StretchToFill, GameOption::Video);
			o.set = [](int v) { config::StretchToFill.set(v != 0 && !config::SuperWidescreen); };
			return o;
		}(),
		[] {
			// Flycast greys out stretching to fill with this one, so one turns the other off.
			GameOption o = onOff("Super widescreen",
					"Use the full width of the screen when its aspect ratio is greater than 16:9. Requires Widescreen. Not compatible with integer scaling.",
					"config.rend.SuperWideScreen", config::SuperWidescreen, GameOption::Video);
			o.set = [](int v) {
				config::SuperWidescreen.set(v != 0);
				if (v != 0)
					config::StretchToFill.set(false);
			};
			return o;
		}(),
		range("Horizontal stretching",
				"Stretch the screen horizontally. 100% is the original width; 133% fills a 16:9 screen.",
				"config.rend.ScreenStretching", 100, 150, 1, "%", G::Video,
				[] { return (int)config::ScreenStretching.get(); },
				[](int v) { config::ScreenStretching.set(v); }),
		onOff("Rotate screen 90 degrees",
				"Rotate the screen 90 degrees counterclockwise, for vertical arcade games. Upscaling filters are disabled while it is on.",
				"config.rend.Rotate90", config::Rotate90, G::Video),
		onOff("Fog", "Enable fog effects",
				"config.rend.Fog", config::Fog, G::Video),
		onOff("Shadows (modifier volumes)", "Enable modifier volumes, usually used for shadows",
				"config.rend.ModifierVolumes", config::ModifierVolumes, G::Video),
		onOff("Translucent depth mask",
				"Fixes translucent polygons drawn behind objects they should be in front of, in a few games. Leave it disabled for most games.",
				"config.rend.TranslucentPolygonDepthMask", config::TranslucentPolygonDepthMask, G::Video),
		onOff("Fix edge bleeding in upscaled pictures",
				"Helps with texture bleeding case when upscaling. Disabling it can help if pixels are warping when upscaling in 2D games.",
				"config.rend.FixUpscaleBleedingEdge", config::FixUpscaleBleedingEdge, G::Video),
		onOff("Widescreen game patches", "Modify the game so that it displays in 16:9 anamorphic format and use horizontal screen stretching. Only some games are supported.",
				"config.rend.WidescreenGameHacks", config::WidescreenGameHacks, G::Video, true),
		pick("Anisotropic filtering", "Higher values make textures viewed at oblique angles look sharper, but are more demanding on the GPU. This option only has a visible impact on mipmapped textures.", "config.rend.AnisotropicFiltering",
				{ "Off", "2x", "4x", "8x", "16x" }, { 1, 2, 4, 8, 16 }, config::AnisotropicFiltering, G::Video),
		pick("Texture filtering", "Game default uses the game's own texture filtering. Nearest gives a crisper look, Linear a smoother one; forcing either may cause rendering issues.", "config.rend.TextureFiltering",
				{ "Game default", "Nearest (pixelated)", "Linear (smooth)" }, { 0, 1, 2 }, config::TextureFiltering,
				G::Video),
		onOff("Accurate mipmaps", "Choose mipmap levels the way the Dreamcast does, for the original look. When disabled, levels are blended and textures look sharper.",
				"config.rend.AccurateMipmaps", config::AccurateMipmaps, G::Video),
		onOff("Original 16-bit colour", "Render 16-bit colour with the console's dithering, as games originally looked. When disabled, colours are smooth 32-bit.",
				"config.rend.Original16BitColour", config::Original16Bit, G::Video),
		onOff("Flicker filter", "Apply the console's vertical softening in TV modes. When disabled, lines are sharper but may shimmer.",
				"config.rend.FlickerFilter", config::FlickerFilter, G::Video),
		textureUpscaling(),
		onOff("Custom textures", "Load custom/high-res textures from data/textures/<game id>.",
				"config.rend.CustomTextures", config::CustomTextures, G::Video),
		pick("Texture dump",
				"Dump the textures a game loads as PNG files, to be redrawn and loaded back with Custom textures. 2D is menus, HUD and sprites; 3D is the rest. Experimental.",
				"ps5.TextureDump", { "Off", "2D and 3D", "2D only", "3D only" },
				{ ps5::texdump::ModeOff, ps5::texdump::ModeAll, ps5::texdump::Mode2D, ps5::texdump::Mode3D },
				ps5::texdump::Mode, G::Video, true),
		pick("Dump textures to",
				"Where dumped textures are saved, in a folder for each game. Console storage uses the texdump folder; a writable USB drive or the network share use PSFlyCast/Texture dumps.",
				"ps5.TextureDumpTo", { "Console storage", "USB drive", "Network share" },
				{ ps5::texdump::ToInternal, ps5::texdump::ToUsb, ps5::texdump::ToNetwork }, ps5::texdump::Where,
				G::Video, true),
		onOff("Skip changing textures", "Skip dumping video (YUV) and already updated textures",
				"config.rend.DumpUniqueTextures", config::DumpUniqueTextures, G::Video),
		onOff("Mipmaps", "When enabled, textures use smaller versions of themselves when they appear farther away, which reduces shimmering. Disable it if textures look wrong.",
				"config.rend.UseMipmaps", config::UseMipmaps, G::Video),
		pick("Automatic frame skipping", "Normal: skip a frame when the GPU and CPU are both running slow. Maximum: skip a frame when the GPU is running slow.", "config.pvr.AutoSkipFrame",
				{ "Off", "Normal", "Maximum" }, { 0, 1, 2 }, config::AutoSkipFrame, G::Video),
		onOff("Scale vertex position",
				"Helps with texture corruption and depth issues on AMD GPUs, such as the PS5's (Flycast called it native depth interpolation). A few games draw better with it disabled.",
				"config.rend.ScaleVertexPosition", config::ScaleVertexPos, G::Video),
		onOff("Full framebuffer emulation",
				"Fully accurate VRAM framebuffer emulation. Helps games that directly access the framebuffer for special effects. Very slow and incompatible with upscaling and wide screen.",
				"config.rend.EmulateFramebuffer", config::EmulateFramebuffer, G::Video),
		onOff("Copy rendered textures to VRAM", "Copy rendered-to textures back to VRAM. Slower but accurate",
				"config.rend.RenderToTextureBuffer", config::RenderToTextureBuffer, G::Video),
		onOff("Delay frame swapping", "Useful to avoid flashing screen or glitchy videos. Not recommended on slow platforms",
				"config.rend.DelayFrameSwapping", config::DelayFrameSwapping, G::Video),
		onOff("Show frame rate", "Show on-screen frame/sec counter", "config.rend.ShowFPS", config::ShowFPS, G::Video),
		// Flycast's overlay (core/rend/vulkan/overlay.cpp): each memory card's
		// 48 x 32 dots at 288 x 192 pixels of a 4K screen, three quarters opaque,
		// 24 pixels from its corner. The first controller's card has the top
		// left corner, the second controller's the top right.
		onOff("Memory card screen", "Show the VMU LCD screens while in-game",
				"config.rend.FloatVMUs", config::FloatVMUs, G::Video),
		pick("Beside the picture",
				"What fills the screen beside a 4:3 picture. The picture's light blurs it outwards; Carried on mirrors its edges. My picture uses borders/<game ID>.png or default.png.",
				"ps5.SidePicture", { "Black", "The picture's light", "Gradient", "My picture", "Carried on" }, { 0, 1, 2, 3, 4 },
				ps5::SidePicture, G::Video),
		range("Frame skipping", "Number of frames to skip between two actually rendered frames", "config.ta.skip", 0, 5, 1, "", G::Video,
				[] { return (int)config::SkipFrame.get(); }, [](int v) { config::SkipFrame.set(v); }),
		range("Memory card screen size", "Size of the VMU screen shown while in-game.", "ps5.VmuScreenSize",
				50, 300, 10, "%", G::Video, [] { return (int)ps5::VmuScreenSize; }, [](int v) { ps5::VmuScreenSize.set(v); }),
		onOff("Integer scaling", "Scales the output by the maximum integer multiple allowed by the display resolution.", "config.rend.IntegerScale",
				config::IntegerScale, G::Video),
		onOff("Smooth scaling", "Scales the output with linear interpolation. Will use nearest neighbor interpolation otherwise. Disable with integer scaling.", "config.rend.LinearInterpolation",
				config::LinearInterpolation, G::Video),
		pick("Film grain", "Add a fine, moving film grain over the picture, strongest in the mid-tones.",
				"ps5.FilmGrain", { "Off", "Light", "Medium", "Strong" }, { 0, 1, 2, 3 }, ps5::FilmGrain, G::Video),
		range("Brightness", "Adjust the picture brightness. 100% is the original.", "ps5.Brightness", 50, 150, 5, "%", G::Video,
				[] { return (int)ps5::Brightness; }, [](int v) { ps5::Brightness.set(v); }),
		range("Contrast", "Adjust the picture contrast. 100% is the original.", "ps5.Contrast", 50, 150, 5, "%", G::Video,
				[] { return (int)ps5::Contrast; }, [](int v) { ps5::Contrast.set(v); }),
		range("Colour", "Adjust colour saturation. 0% is black and white; 100% is the original.", "ps5.Saturation", 0, 150, 5, "%",
				G::Video, [] { return (int)ps5::Saturation; }, [](int v) { ps5::Saturation.set(v); }),
		range("Gamma", "Adjust gamma. Higher values brighten the shadows; 100% is the original.", "ps5.Gamma", 50, 150, 5, "%", G::Video,
				[] { return (int)ps5::Gamma; }, [](int v) { ps5::Gamma.set(v); }),
		// Pictures made in between the game's own (ps5_framegen.cpp).
		// Light makes one between two of the game's; Full one for every present that would repeat a picture.
		pick("Frame generation",
				"Generate frames in between the game's own. Light adds one, Full as many as fit. Experimental.",
				"ps5.FrameGeneration", { "Off", "Light", "Full" }, { 0, 1, 2 }, ps5::FrameGeneration, G::Video),
		pick("Generation method",
				"How generated frames are made. PSFlyCast's own tracks how each part moved; AMD FSR3 optical flow keeps text and the HUD still; MihawkGen uses a small trained network.",
				"ps5.FrameGenMethod", { "PSFlyCast's own", "AMD FSR3 optical flow", "MihawkGen" }, { 0, 1, 2 },
				ps5::FrameGenMethod, G::Video),
		onOff("Show the movement",
				"Debug view for AMD FSR3 optical flow: generated frames show motion in colour (grey still, green moving, red and blue edges). Not meant for playing.",
				"ps5.FrameGenDebug", ps5::FrameGenDebug, G::Video),
		// The software model of the Dreamcast's graphics chip (core/rend/soft):
		// it takes the place of the graphics processor from the next frame.
		onOff("Software renderer",
				"Render each pixel on the CPU the way the Dreamcast's graphics chip did. Slower, and limited to 480p. Experimental.",
				"ps5.SoftwareRenderer", ps5::SoftwareRenderer, G::Video),
		combined("Frame pacing",
				"Synchronizes the frame rate with the screen refresh rate. Sync to display is the smoothest and lets the sound follow the TV; VSync keeps the exact sound rate.",
				{ "Sync to display", "VSync", "Off" },
				{ part("config.rend.vsync", config::VSync), part("ps5.SyncToDisplay", ps5::SyncToDisplay) },
				{ { 1, 1 }, { 1, 0 }, { 0, G::Any } }, G::Video),

		range("Volume", "Adjust the emulator's audio level", "config.aica.Volume", 0, 100, 5, "%", G::Audio,
				[] { return (int)config::AudioVolume.get(); },
				[](int v) { config::AudioVolume.set(v); config::AudioVolume.calcDbPower(); }),
		onOff("DSP emulation", "Enable emulation of the Dreamcast's audio DSP (digital signal processor). Improves the accuracy of generated sound, but increases performance requirements.",
				"config.aica.DSPEnabled", config::DSPEnabled, G::Audio),
		pick("Audio buffer", "Sets the maximum audio latency. A larger buffer stops crackling when a game runs slow, but delays the sound a little.",
				"config.aica.BufferSize", { "32 ms", "64 ms", "96 ms", "128 ms", "192 ms", "256 ms" },
				{ 1411, 2822, 4233, 5644, 8467, 11289 }, config::AudioBufferSize, G::Audio),
		// The console's own sound setting, which games read from its system
		// settings when they start (core/hw/flashrom).
		pick("Sound output", "Stereo or mono, as set in the Dreamcast's system settings. Games that follow it play in mono when set to Mono.",
				"config.Dreamcast.SoundMono", { "Stereo", "Mono" }, { 0, 1 }, config::SoundMono, G::Audio, true),
		onOff("VMU sounds", "Play VMU beeps when enabled.", "audio.VmuSound", config::VmuSound, G::Audio),
		pick("VMU sound plays in",
				"Where VMU beeps play: the TV, the speaker of the controller whose VMU beeps, or both. The controller speaker is experimental.",
				"ps5.VmuSoundOutput", { "The TV", "The controller", "TV and controller" }, { 0, 1, 2 },
				ps5::VmuSoundOutput, G::Audio),

		range("Vibration", "Rumble power", nullptr, 0, 100, 10, "%", G::Controls,
				[] { auto p = pad1(); return p ? p->get_rumble_power() : 100; },
				[](int v) { if (auto p = pad1()) p->set_rumble_power(v); }),
		range("Stick dead zone", "Minimum deflection to register as input", nullptr, 0, 40, 2, "%", G::Controls,
				[] { auto p = pad1(); return p ? (int)std::lround(p->get_dead_zone() * 100) : 10; },
				[](int v) { if (auto p = pad1()) p->set_dead_zone(v / 100.f); }),
		pick("Left stick as D-pad",
				"The left stick also works as the D-pad. Automatic enables it for arcade games without an analog stick.",
				"ps5.StickAsDpad", { "Automatic", "On", "Off" },
				{ ps5::pad::StickDpadAuto, ps5::pad::StickDpadOn, ps5::pad::StickDpadOff }, ps5::pad::StickAsDpad,
				G::Controls),
		pick("Turbo button",
				"Repeatedly press the chosen button while it is held, for games that need rapid pressing.",
				"ps5.TurboButtons", { "Off", "Cross", "Circle", "Square", "Triangle", "L1", "R1", "Cross and Square", "L1 and R1" },
				{ 0, ps5::pad::Cross, ps5::pad::Circle, ps5::pad::Square, ps5::pad::Triangle, ps5::pad::L1, ps5::pad::R1,
						ps5::pad::Cross | ps5::pad::Square, ps5::pad::L1 | ps5::pad::R1 },
				ps5::pad::TurboButtons, G::Controls),
		pick("Turbo speed", "How many times a second a turbo button is pressed.",
				"ps5.TurboRate", { "7 a second", "10 a second", "15 a second" }, { 0, 1, 2 }, ps5::pad::TurboRate, G::Controls),
		pick("Controller slot 2", "The device in the controller's second slot. Rumble needs the rumble pack. Microphone uses the DualSense's microphone in games that support it. Experimental.",
				"input.device1.2", { "Rumble pack", "Memory card", "Microphone" }, { (int)MDT_PurupuruPack, (int)MDT_SegaVMU, (int)MDT_Microphone },
				config::MapleExpansionDevices[0][1], G::Controls, true),
		range("Microphone volume", "Volume of the DualSense microphone when it acts as the Dreamcast microphone. 50% matches the original microphone's level; the game's own volume still applies.", "ps5.MicVolume", 10, 200, 10, "%",
				G::Controls, [] { return (int)ps5::MicVolume; }, [](int v) { ps5::MicVolume.set(v); }),
		pick("Controller slot 1", "The device in the controller's first slot, usually the memory card the game saves to. Microphone uses the DualSense's microphone.",
				"input.device1.1", { "Memory card", "Rumble pack", "Microphone", "Nothing" },
				{ (int)MDT_SegaVMU, (int)MDT_PurupuruPack, (int)MDT_Microphone, (int)MDT_None },
				config::MapleExpansionDevices[0][0], G::Controls, true),
		pick("Peripherals",
				"As the game says plugs in what the game's disc lists: a light gun in port A, a keyboard or a mouse in a free port, and a microphone, a vibration pack or a memory card in the controller's second slot.",
				"ps5.Peripherals", { "As chosen here", "As the game says" },
				{ ps5::pad::PeripheralsAsSettings, ps5::pad::PeripheralsFromGame }, ps5::pad::Peripherals, G::Controls, true),
		onOff("Own memory card for each game",
				"When enabled, each game has its own VMU on port 1 of controller A.",
				"config.PerGameVmu", config::PerGameVmu, G::System, true),
		pick("Player 2 memory card", "The device in the second controller's first slot.",
				"input.device2.1", { "Memory card", "Rumble pack", "Nothing" },
				{ (int)MDT_SegaVMU, (int)MDT_PurupuruPack, (int)MDT_None },
				config::MapleExpansionDevices[1][0], G::Controls, true),
		pick("Player 3 memory card", "The device in the third controller's first slot.",
				"input.device3.1", { "Memory card", "Rumble pack", "Nothing" },
				{ (int)MDT_SegaVMU, (int)MDT_PurupuruPack, (int)MDT_None },
				config::MapleExpansionDevices[2][0], G::Controls, true),
		pick("Player 4 memory card", "The device in the fourth controller's first slot.",
				"input.device4.1", { "Memory card", "Rumble pack", "Nothing" },
				{ (int)MDT_SegaVMU, (int)MDT_PurupuruPack, (int)MDT_None },
				config::MapleExpansionDevices[3][0], G::Controls, true),
		pick("Controller profile",
				"Use the controller alone, with the right stick as a mouse, or as a mouse and keyboard with PC-style FPS keys; or one of your own profiles. Experimental.",
				"ps5.PadProfile", { "Controller", "Controller and mouse", "Mouse and keyboard, WASD", "Mouse and keyboard, arrows", "Custom 1", "Custom 2", "Custom 3", "Custom 4" },
				{ 0, 1, 2, 3, 4, 5, 6, 7 }, ps5::pad::PadProfile, G::Controls, true),
		range("Mouse speed", "Mouse speed at full right-stick deflection. 1 moves a step every ten frames, 10 one per frame, 20 five per frame. Games turn far per step, so start low.", "ps5.PadMouseSpeed", 1, 20, 1, "",
				G::Controls, [] { return (int)ps5::pad::PadMouseSpeed; }, [](int v) { ps5::pad::PadMouseSpeed.set(v); }),
		pick("Mouse movement",
				"Move the mouse with the right stick, by turning the controller, or with both. Motion aiming speed and smoothing apply to turning.",
				"ps5.PadMouseSource", { "Right stick", "Motion", "Both" },
				{ ps5::pad::MouseFromStick, ps5::pad::MouseFromMotion, ps5::pad::MouseFromBoth }, ps5::pad::PadMouseSource, G::Controls),
		range("Right stick dead zone", "Minimum right-stick deflection to register as input, on top of the stick's own dead zone. Increase it if the stick drifts.",
				"ps5.PadMouseDeadZone", 0, 60, 5, "%", G::Controls, [] { return (int)ps5::pad::PadMouseDeadZone; },
				[](int v) { ps5::pad::PadMouseDeadZone.set(v); }),
		pick("Right stick response",
				"How stick deflection becomes movement. Precise is finer near the centre, for aiming; Aggressive is quicker there; S-curve is slower at both ends.",
				"ps5.PadMouseCurve", { "Linear", "Precise", "Aggressive", "S-curve" },
				{ ps5::pad::CurveLinear, ps5::pad::CurvePrecise, ps5::pad::CurveAggressive, ps5::pad::CurveS },
				ps5::pad::PadMouseCurve, G::Controls),
		range("Right stick smoothing", "Blend in part of the previous frame's input to soften jitter and sudden jumps. 0% disables it.",
				"ps5.PadSmoothing", 0, 90, 10, "%", G::Controls, [] { return (int)ps5::pad::PadSmoothing; },
				[](int v) { ps5::pad::PadSmoothing.set(v); }),
		pick("Right stick left and right", "Normal, inverted or disabled.",
				"ps5.PadAxisX", { "Normal", "Inverted", "Off" },
				{ ps5::pad::AxisNormal, ps5::pad::AxisInverted, ps5::pad::AxisOff }, ps5::pad::PadAxisX, G::Controls),
		pick("Right stick up and down", "Normal, inverted (pushing up looks down) or disabled.",
				"ps5.PadAxisY", { "Normal", "Inverted", "Off" },
				{ ps5::pad::AxisNormal, ps5::pad::AxisInverted, ps5::pad::AxisOff }, ps5::pad::PadAxisY, G::Controls),
		onOff("Right stick turns like the left stick",
				"Add the right stick's horizontal movement to the left stick, so games without second-stick support turn with it. Use it instead of the mouse. Experimental.",
				"ps5.PadRightTurns", ps5::pad::PadRightTurns, G::Controls),
		onOff("Right stick as the triggers",
				"The right stick's horizontal movement presses the L and R triggers, for games that turn the camera with them. L2 and R2 still work. Not available while the right stick is the mouse.",
				"ps5.PadRightTriggers", ps5::pad::PadRightTriggers, G::Controls),
		pick("Controller type",
				"Standard is the Dreamcast controller. Second stick also reports the right stick, which only software written for it reads. Experimental.",
				"ps5.PadType", { "Standard", "Second stick" }, { ps5::pad::PadTypeStandard, ps5::pad::PadTypeSecondStick },
				ps5::pad::PadType, G::Controls, true),
		pick("Port A", "The device in port A: a controller, a light gun, or the Twin Stick, with the left stick and D-pad as its left lever and the right stick as its right.",
				"input.device1", { "Controller", "Light gun", "Twin Stick" }, { (int)MDT_SegaController, (int)MDT_LightGun, (int)MDT_TwinStick },
				config::MapleMainDevices[0], G::Own, true),
		pick("Light gun aiming",
				"Aim the light gun with the left stick, the touch pad, or by turning the controller. Touch the pad to recentre motion aiming.",
				"ps5.LightGunAim", { "Left stick", "Touch pad", "Motion" },
				{ ps5::pad::AimStick, ps5::pad::AimTouch, ps5::pad::AimMotion }, ps5::pad::LightGunAim, G::Controls),
		pick("Motion aiming direction", "Swap directions if the gun moves the wrong way when the controller turns.",
				"ps5.MotionAimDirection", { "As it is", "Left and right swapped", "Up and down swapped", "Both swapped" },
				{ 0, 1, 2, 3 }, ps5::pad::MotionAimDirection, G::Controls),
		range("Motion aiming speed", "How far the gun or the mouse moves when the controller turns. At 100% the gun crosses the screen in about 40 degrees.",
				"ps5.MotionAimSpeed", 20, 300, 10, "%", G::Controls, [] { return (int)ps5::pad::MotionAimSpeed; },
				[](int v) { ps5::pad::MotionAimSpeed.set(v); }),
		pick("Motion aiming smoothing", "Steady the aim when the controller is held still, while fast turns stay quick. Higher is steadier but a little slower.",
				"ps5.MotionAimSmoothing", { "Off", "Low", "Medium", "High" }, { 0, 1, 2, 3 }, ps5::pad::MotionAimSmoothing, G::Controls),
		combined("Light gun crosshair", "Show where each gun points: white for player 1, then red, green and pink.",
				{ "Off", "On" },
				{ part("config.rend.CrossHairColor1", config::CrosshairColor[0]),
						part("config.rend.CrossHairColor2", config::CrosshairColor[1]),
						part("config.rend.CrossHairColor3", config::CrosshairColor[2]),
						part("config.rend.CrossHairColor4", config::CrosshairColor[3]) },
				{ { 0, 0, 0, 0 }, { (int)0xC0FFFFFF, (int)0xC00000FF, (int)0xC000FF00, (int)0xC0FF00FF } }, G::Controls),

		pick("Region", "BIOS region", "config.Dreamcast.Region",
				{ "Japan", "USA", "Europe", "Follow the game" }, { 0, 1, 2, 3 }, config::Region, G::System, true),
		pick("Language", "The language as configured in the Dreamcast BIOS", "config.Dreamcast.Language",
				{ "Japanese", "English", "German", "French", "Spanish", "Italian", "Follow the game" },
				{ 0, 1, 2, 3, 4, 5, 6 }, config::Language, G::System, true),
		pick("Broadcast", "TV broadcasting standard for non-VGA modes", "config.Dreamcast.Broadcast",
				{ "NTSC", "PAL", "PAL-M", "PAL-N", "Follow the game" }, { 0, 1, 2, 3, 4 }, config::Broadcast, G::System,
				true),
		pick("Video cable", "Video connection type. VGA gives the sharpest picture; some games require TV.", "config.Dreamcast.Cable",
				{ "VGA", "RGB", "TV (composite)" }, { 0, 2, 3 }, config::Cable, G::System, true),
		onOff("Built-in BIOS", "Force high-level BIOS emulation instead of dc_boot.bin. A real BIOS is more compatible.", "config.UseReios",
				config::UseReios, G::System, true),
		onOff("Fast disc loading", "Speeds up GD-ROM loading. Inaccurate: a few games need it disabled.", "config.FastGDRomLoad",
				config::FastGDRomLoad, G::System),
		onOff("CPU recompiler", "Use the dynamic recompiler. Recommended in most cases", "config.Dynarec.Enabled",
				config::DynarecEnabled, G::System),
		[] {
			// The Dreamcast's processor, slower or faster than the real one's 200 MHz.
			GameOption o = pick("CPU clock",
					"Change the SH4 main CPU clock from the default 200 MHz. Overclocking may increase the frame rate for some games. Use with caution.",
					"config.Sh4Clock",
					{ "100 MHz (half)", "150 MHz", "200 MHz (standard)", "220 MHz (+10%, the hardware mod)",
						"240 MHz (+20%, the hardware mod)", "250 MHz", "300 MHz", "350 MHz", "400 MHz (double)" },
					{ 100, 150, 200, 220, 240, 250, 300, 350, 400 }, config::Sh4Clock, GameOption::System);
			o.set = [](int v) {
				config::Sh4Clock.set(v);
				// The code already translated was timed for the old clock.
				if (game_started && emu.getSh4Executor() != nullptr)
					emu.getSh4Executor()->ResetCache();
			};
			return o;
		}(),
		onOff("Arcade free play", "Configure NAOMI and Atomiswave games in Free Play mode.",
				"config.ForceFreePlay", config::ForceFreePlay, G::System),
		onOff("32 MB of memory", "Enables 32MB RAM Mod for Dreamcast. May affect compatibility", "config.Dreamcast.RamMod32MB", config::RamMod32MB, G::System, true),
		onOff("Auto save state", "Save the state of the game when stopping", "config.Dreamcast.AutoSaveState",
				config::AutoSaveState, G::System),
		onOff("Auto load state", "Load the last saved state of the game when starting", "config.Dreamcast.AutoLoadState",
				config::AutoLoadState, G::System),
	};
	return rows;
}

// The options offered for a game file: without the patches it has none of,
// and for Details > Options (saved) without what is not kept per game.
// The controller's own settings of a game (the profile, the right stick, turbo, the slots, the
// light gun): the quick menu's Controls page, and the Controls area of Game options (in game
// and in game details).
bool isControlOption(const GameOption& option)
{
	if (option.category == GameOption::Controls)
		return true;
	return option.key != nullptr && strncmp(option.key, "input.device", 12) == 0;
}

std::vector<GameOption> optionsFor(const std::string& fileName, bool saved, bool controls)
{
	std::vector<GameOption> rows;
	for (const GameOption& option : gameOptions())
	{
		if (saved && option.key == nullptr)
			continue;
		if (!controls && isControlOption(option))
			continue;
		if (option.patch != nullptr && !ps5::patches::has(fileName, option.patch))
			continue;
		rows.push_back(option);
	}
	// The features of the mods that are for this game, after the patches.
	for (const ps5::mods::Entry& feature : ps5::mods::forFile(fileName))
		rows.push_back(patchSwitch(feature.label, feature.description, feature.key, nullptr));
	return rows;
}

// An option's section and name in emu.cfg, from its key.
std::pair<std::string, std::string> optionEntry(const std::string& key)
{
	const size_t dot = key.find('.');
	return { key.substr(0, dot), key.substr(dot + 1) };
}

// The value the Settings have for one of the options of a combined choice.
int partSettingsValue(const GameOption::Part& part)
{
	const int now = part.get();
	const auto [section, name] = optionEntry(part.key);
	return part.isBool ? (config::loadBool(section, name, now != 0) ? 1 : 0) : config::loadInt(section, name, now);
}

// The value the Settings have for an option (the one in effect may be the
// running game's own).
int settingsValue(const GameOption& option)
{
	if (option.category == GameOption::Patch)
		return option.values[0];	// the Settings have none of these: one that is on is the game's own
	if (!option.parts.empty())
	{
		std::vector<int> values;
		for (const GameOption::Part& part : option.parts)
			values.push_back(partSettingsValue(part));
		return comboOf(option, values);
	}
	const int now = option.get();
	if (option.key == nullptr)
		return now;
	const auto [section, name] = optionEntry(option.key);
	return option.isBool ? (config::loadBool(section, name, now != 0) ? 1 : 0) : config::loadInt(section, name, now);
}

int choiceOf(const GameOption& option, int value)
{
	for (size_t i = 0; i < option.values.size(); i++)
		if (option.values[i] == value)
			return (int)i;
	for (const auto& [old, now] : option.retired)
		if (old == value)
			return choiceOf(option, now);
	if (option.step > 0)
	{
		// A value between two steps of a range: the nearer one.
		int nearest = 0;
		for (size_t i = 1; i < option.values.size(); i++)
			if (std::abs(option.values[i] - value) < std::abs(option.values[nearest] - value))
				nearest = (int)i;
		return nearest;
	}
	return -1;
}

// What is shown for a value that is none of an option's choices: the number,
// and for the per-pixel layers whose number it is.
std::string oddValue(const GameOption& option, int value)
{
	if (option.key != nullptr && !strcmp(option.key, "config.rend.PerPixelLayers"))
		return std::to_string(value) + " (Flycast's, for this game)";
	return std::to_string(value);
}

// An option Flycast renamed: a game's value under the old key still counts (Flycast reads it
// when the new one is missing), and is cleared or replaced with it.
const char *oldKeyOf(const char *key)
{
	if (key != nullptr && !strcmp(key, "config.rend.ScaleVertexPosition"))
		return "config.rend.NativeDepthInterpolation";
	return nullptr;
}

// Which choice a game has for an option; -1 when it follows the Settings.
int gameOptionChoice(const std::string& id, const GameOption& option)
{
	const std::vector<std::string> entries = config::getEntries(id);
	if (!option.parts.empty())
	{
		// Its own where the game has any of the options; the Settings' for the rest.
		bool own = false;
		std::vector<int> values;
		for (const GameOption::Part& part : option.parts)
		{
			if (std::find(entries.begin(), entries.end(), part.key) == entries.end())
				values.push_back(partSettingsValue(part));
			else
			{
				own = true;
				values.push_back(part.isBool ? (config::loadBool(id, part.key, false) ? 1 : 0) : config::loadInt(id, part.key, 0));
			}
		}
		if (!own || option.left.empty())
			return own ? comboOf(option, values) : -1;
		// (A part the choice leaves alone is another row's.)
		const int choice = comboOf(option, values);
		for (size_t i = 0; i < option.parts.size(); i++)
			if ((choice < 0 || option.combos[choice][i] != GameOption::Any)
					&& std::find(entries.begin(), entries.end(), option.parts[i].key) != entries.end())
				return choice;
		return -1;
	}
	const char *key = option.key;
	if (std::find(entries.begin(), entries.end(), key) == entries.end())
	{
		key = oldKeyOf(option.key);
		if (key == nullptr || std::find(entries.begin(), entries.end(), key) == entries.end())
			return -1;
	}
	return choiceOf(option, option.isBool ? (config::loadBool(id, key, false) ? 1 : 0) : config::loadInt(id, key, 0));
}

// A game's own value for an option, gone: it follows the Settings again.
void clearGameOption(const std::string& id, const GameOption& option)
{
	const int choice = option.left.empty() ? -1 : gameOptionChoice(id, option);
	for (size_t i = 0; i < option.parts.size(); i++)
		if (option.left.empty() || (choice >= 0 && option.combos[choice][i] != GameOption::Any))
			config::deleteEntry(id, option.parts[i].key);
	if (option.parts.empty())
	{
		config::deleteEntry(id, option.key);
		if (const char *old = oldKeyOf(option.key))
			config::deleteEntry(id, old);
	}
}

void setGameOptionChoice(const std::string& id, const GameOption& option, int choice)
{
	if (!option.parts.empty())
	{
		clearGameOption(id, option);
		if (choice < 0 || choice >= (int)option.combos.size())
			return;
		for (size_t i = 0; i < option.parts.size(); i++)
		{
			const int value = option.combos[choice][i];
			if (value == GameOption::Any)
				continue;
			if (option.parts[i].isBool)
				config::saveBool(id, option.parts[i].key, value != 0);
			else
				config::saveInt(id, option.parts[i].key, value);
		}
		// The Settings' value of a part this choice leaves alone may be another choice's.
		if (!option.left.empty() && gameOptionChoice(id, option) != choice)
			for (size_t i = 0; i < option.parts.size(); i++)
				if (option.combos[choice][i] == GameOption::Any && option.left[i] != GameOption::Any)
					config::saveInt(id, option.parts[i].key, option.left[i]);
		return;
	}
	if (const char *old = oldKeyOf(option.key))
		config::deleteEntry(id, old);
	if (choice < 0)
		config::deleteEntry(id, option.key);
	else if (option.isBool)
		config::saveBool(id, option.key, option.values[choice] != 0);
	else
		config::saveInt(id, option.key, option.values[choice]);
}

// The value a game that is not running plays with: its own, or the Settings'.
int storedGameValue(const std::string& id, const GameOption& option)
{
	const std::vector<std::string> entries = config::getEntries(id);
	const auto has = [&](const char *key) { return key != nullptr && std::find(entries.begin(), entries.end(), key) != entries.end(); };
	if (!option.parts.empty())
	{
		std::vector<int> values;
		for (const GameOption::Part& part : option.parts)
			values.push_back(!has(part.key) ? partSettingsValue(part)
					: part.isBool ? (config::loadBool(id, part.key, false) ? 1 : 0) : config::loadInt(id, part.key, 0));
		return comboOf(option, values);
	}
	const char *key = has(option.key) ? option.key : has(oldKeyOf(option.key)) ? oldKeyOf(option.key) : nullptr;
	if (key == nullptr)
		return settingsValue(option);
	const int value = option.isBool ? (config::loadBool(id, key, false) ? 1 : 0) : config::loadInt(id, key, 0);
	// (An old value that has another name now, a number between two steps; else as it is.)
	const int choice = choiceOf(option, value);
	return choice < 0 ? value : option.values[choice];
}

// Kept in the game's section of emu.cfg only where it differs from the Settings, as Flycast keeps
// the running game's.
void setStoredGameValue(const std::string& id, const GameOption& option, int value)
{
	clearGameOption(id, option);
	if (storedGameValue(id, option) != value)
		setGameOptionChoice(id, option, choiceOf(option, value));
}

enum DetailsPage { PageActions, PageStates, PageOptions, PageCheats, PageManage };
// The rows of Manage.
enum { ManageFavourite, ManageHide, ManageCover, ManageTime, ManageLast, ManageRows };

// The rows of a Cheats page (game details, the quick menu): the same hints on both.
enum class CheatRow { File, Download, AddCode, Page, Cheat, NotUsableCount, NotUsable };

pui::HintList cheatHints(CheatRow row, bool downloaded, bool notUsableShown)
{
	pui::HintList hints = { { { "circle" }, "Back" } };
	switch (row)
	{
	case CheatRow::File:
		hints.push_back({ { "dpad" }, "File" });
		hints.push_back({ { "cross" }, "Next file" });
		break;
	case CheatRow::Download:
		hints.push_back({ { "cross" }, downloaded ? "Update" : "Download" });
		break;
	case CheatRow::AddCode:
		hints.push_back({ { "cross" }, "Type a code" });
		break;
	case CheatRow::Page:
		hints.push_back({ { "cross" }, "Use this page" });
		break;
	case CheatRow::Cheat:
		hints.push_back({ { "cross" }, "On / off" });
		break;
	case CheatRow::NotUsableCount:
		hints.push_back({ { "cross" }, notUsableShown ? "Hide" : "Show" });
		break;
	case CheatRow::NotUsable:
		break;
	}
	return hints;
}

// What a Cheats page with no cheats listed says (no file, a file with none Flycast can use).
const char *cheatsEmptyText(bool noFiles, bool fileChosen, bool canDownload)
{
	if (noFiles)
		return canDownload ? "No cheat files in the cheats folder. Download this game's from GameHacking.org above."
				: "No cheat files in the cheats folder.";
	if (fileChosen)
		return "This file has no cheats Flycast can use. Left and right go through the files: the closest names come first.";
	return "No file chosen. Left and right go through the files: the closest names come first.";
}

struct DetailsState
{
	int page = PageActions;
	int action = 0;				// Play, Load state, Options, Cheats, Manage
	int row = 0;				// in a page's list
	float scroll = 0;
	// The game the panel is for and the shelf it was opened on: a favourite
	// made or a game hidden changes the lists under it.
	std::string path;
	std::string shelf;
	std::string gameId;
	// How long the game was played and when last (Unix time, 0 for never), a
	// set's discs together; whether it was started by a build that kept neither.
	uint64_t seconds = 0;
	int64_t lastPlayed = 0;
	bool startedBefore = false;
	// What its cover is (ps5::covers::current), asked again when a cover changed.
	int cover = ps5::covers::Automatic;
	bool coverSure = true;
	unsigned coverGeneration = 0;
	std::vector<std::pair<int, time_t>> states;		// slot, when saved
	int deleteArmed = -1;	// the states page's row whose Triangle asked to delete it (from OGBox)
	// The cheats page.
	std::vector<std::string> cheatFiles;	// closest names first
	int cheatFile = -1;						// index in cheatFiles; -1 for none
	bool cheatFileKept = false;				// the choice is saved (not just the closest name)
	std::vector<std::string> cheatNames;
	std::vector<bool> cheatOn;
	std::vector<ps5::cheatrows::Row> cheatRows;	// a code's parts as one row, in name order
	bool cheatNotUsable = false;			// the codes that are not cheats listed (else one row says how many)
} det;

void loadCheatList()
{
	det.cheatNames.clear();
	det.cheatOn.clear();
	det.cheatRows.clear();
	if (det.cheatFile >= 0)
		det.cheatNames = ps5::cheats::descriptions(det.cheatFiles[det.cheatFile]);
	// The codes typed in for the game come after its file's, whichever it is (none too).
	for (const std::string& name : ps5::cheats::typedNames(det.gameId))
		if (std::find(det.cheatNames.begin(), det.cheatNames.end(), name) == det.cheatNames.end())
			det.cheatNames.push_back(name);
	const std::vector<std::string> on = ps5::cheats::enabled(det.gameId);
	for (const std::string& name : det.cheatNames)
		det.cheatOn.push_back(std::find(on.begin(), on.end(), name) != on.end());
	det.cheatRows = ps5::cheatrows::rows(det.cheatNames);
}

// "3 h 12 min", "12 min"; "less than a minute" for less.
std::string playTimeText(uint64_t seconds)
{
	const uint64_t minutes = seconds / 60;
	if (minutes == 0)
		return "less than a minute";
	if (minutes < 60)
		return std::to_string(minutes) + " min";
	return std::to_string(minutes / 60) + " h " + std::to_string(minutes % 60) + " min";
}

// "4 Oct 2026"
std::string dayText(int64_t when)
{
	const time_t t = (time_t)when;
	struct tm local;
	if (localtime_r(&t, &local) == nullptr)
		return "";
	static const char *const months[] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
	return std::to_string(local.tm_mday) + " " + months[local.tm_mon] + " " + std::to_string(local.tm_year + 1900);
}

// The quiet line under the cover: "Played 3 h 12 min  ·  last on 4 Oct 2026".
std::string playedLine()
{
	if (det.lastPlayed == 0 && det.seconds == 0)
		return det.startedBefore ? "Played before play time was kept" : "Not played yet";
	std::string line = "Played " + playTimeText(det.seconds);
	if (det.lastPlayed != 0)
		line += "  \xc2\xb7  last on " + dayText(det.lastPlayed);
	return line;
}

const char *coverChoiceName(int choice)
{
	switch (choice)
	{
	case ps5::covers::Boxart: return "Box art";
	case ps5::covers::Title: return "Title screen";
	case ps5::covers::Snap: return "In game";
	case ps5::covers::Own: return "Yours";
	default: return "Automatic";
	}
}
// Its cheat file: the one chosen, else the closest name, as the game's start would pick.
void detailsCheatFile(const Game& g)
{
	det.cheatFiles = ps5::cheats::candidates(g.media.fileName);
	det.cheatFile = -1;
	std::string file = det.gameId.empty() ? std::string() : ps5::cheats::chosen(det.gameId);
	det.cheatFileKept = !file.empty();
	if (file.empty())
		file = ps5::cheats::closest(g.media.fileName);
	for (size_t i = 0; i < det.cheatFiles.size(); i++)
		if (det.cheatFiles[i] == file)
			det.cheatFile = (int)i;
	loadCheatList();
}

// Cheats from GameHacking.org for a Dreamcast disc of the library, its game not running.
bool detailsDownload(const Game& g)
{
	return g.disc && !g.media.arcade;
}

ps5::gamehacking::Game detailsGhGame(const Game& g)
{
	ps5::gamehacking::Game h;
	h.fileName = g.media.fileName;
	h.path = g.media.path;
	h.title = g.title;
	h.gameId = det.gameId;
	h.local = g.source != Network;
	return h;
}


void openDetails(Game& g)
{
	ensureArt(g);
	lib.details = true;
	det = DetailsState();
	det.path = g.media.path;
	if (view() == Shelves && !lib.shelves.empty())
		det.shelf = lib.shelves[std::clamp(lib.shelf, 0, (int)lib.shelves.size() - 1)].name;
	for (const std::string& path : pathsOf(g))
	{
		const ps5::library::Entry kept = ps5::library::entry(path);
		det.seconds += kept.seconds;
		det.lastPlayed = std::max(det.lastPlayed, kept.lastPlayed);
		det.startedBefore = det.startedBefore || std::find(recentPaths.begin(), recentPaths.end(), path) != recentPaths.end();
	}
	det.gameId = gameIdOf(g);
	// The states saved for this game, by Flycast's own file names.
	const std::string base = get_file_basename(g.media.fileName);
	for (int slot = 0; slot < 10; slot++)
	{
		struct stat st;
		if (stat(ps5::folders::stateFile(base + (slot > 0 ? "_" + std::to_string(slot) : "") + ".state").c_str(), &st) == 0)
			det.states.emplace_back(slot, st.st_mtime);
	}
	detailsCheatFile(g);
}

void saveCheatChoice()
{
	// The file first (it forgets which cheats were on), then those.
	if (!det.cheatFileKept)
	{
		ps5::cheats::choose(det.gameId, det.cheatFile < 0 ? "" : det.cheatFiles[det.cheatFile]);
		det.cheatFileKept = true;
	}
	std::vector<std::string> on;
	for (size_t i = 0; i < det.cheatNames.size(); i++)
		if (det.cheatOn[i])
			on.push_back(det.cheatNames[i]);
	ps5::cheats::setEnabled(det.gameId, on);
}

void openCover(Game& g);
void openGameSettingsOf(const Game& g);

void detailsInput(Game& g, bool selectDisk)
{
	if (selectDisk)
	{
		if (in.back || in.triangle)
			lib.details = false;
		else if (in.accept)
		{
			lib.details = false;
			launch(g, true);
		}
		return;
	}
	// A download from the Cheats page that has ended with codes: its file made and chosen for the game.
	if (detailsDownload(g) && !ps5::gamehacking::busy())
	{
		const std::string made = ps5::gamehacking::finish(detailsGhGame(g));
		if (!made.empty())
		{
			if (det.gameId.empty())
			{
				// Kept with the game: its cheats are listed when its details are opened again.
				det.gameId = ps5::gamehacking::learnedId(detailsGhGame(g));
				ps5::games::learnedId(g.media.path, det.gameId);
			}
			detailsCheatFile(g);
			os_notify(ps5::gamehacking::note(detailsGhGame(g)).c_str(), 4000);
		}
	}
	const bool hasId = !det.gameId.empty();
	switch (det.page)
	{
	case PageActions:
		if (in.left && det.action > 0) det.action--;
		if (in.right && det.action < 4) det.action++;
		if (in.square && setsGrouped && g.setSize > 1)
		{
			// The set's next disc: it stands for the set from here, and the
			// panel is its own (its states; its options and cheats, where the
			// discs do not share an ID).
			const std::vector<size_t>& discs = discSets[g.set];
			size_t at = 0;
			for (size_t i = 0; i < discs.size(); i++)
				if (&games[discs[i]] == &g)
					at = i;
			Game& next = games[discs[(at + 1) % discs.size()]];
			frontChoice[next.set] = next.media.path;
			setsDirty = true;
			lib.flatPath = next.media.path;
			const int action = det.action;
			openDetails(next);
			det.action = action;
			return;
		}
		if (in.back || in.triangle)
			lib.details = false;
		else if (in.accept)
		{
			det.row = 0;
			det.scroll = 0;
			if (det.action == 0)
			{
				lib.details = false;
				playGame(g, false);
			}
			else if (det.action == 1)
			{
				if (!det.states.empty())
					det.page = PageStates;
			}
			else if (det.action == 2 && hasId)
				openGameSettingsOf(g);
			else
				det.page = det.action == 2 ? PageOptions : det.action == 3 ? PageCheats : PageManage;
		}
		break;
	case PageStates:
	{
		const int n = (int)det.states.size();
		if (in.up && det.row > 0) det.row--;
		if (in.down && det.row < n - 1) det.row++;
		if (in.up || in.down || in.back || in.accept)
			det.deleteArmed = -1;
		if (in.back)
			det.page = PageActions;
		else if (in.accept && n > 0)
		{
			lib.details = false;
			launch(g, false, det.states[std::clamp(det.row, 0, n - 1)].first);
		}
		else if (in.triangle && n > 0)
		{
			// Triangle once asks, Triangle again on the same slot deletes it (OGBox 1.0.0's).
			const int row = std::clamp(det.row, 0, n - 1);
			if (det.deleteArmed != row)
				det.deleteArmed = row;
			else
			{
				const int slot = det.states[row].first;
				const std::string file = ps5::folders::stateFile(get_file_basename(g.media.fileName)
						+ (slot > 0 ? "_" + std::to_string(slot) : "") + ".state");
				const bool gone = ::remove(file.c_str()) == 0 || errno == ENOENT;
				ps5::diag::mark("states: slot %d of %s %s", slot + 1, get_file_basename(g.media.fileName).c_str(),
						gone ? "deleted" : "could not be deleted");
				det.deleteArmed = -1;
				if (gone)
				{
					det.states.erase(det.states.begin() + row);
					det.row = std::clamp(det.row, 0, std::max(0, (int)det.states.size() - 1));
					os_notify("State deleted", 2000);
					if (det.states.empty())
						det.page = PageActions;
				}
				else
					os_notify("The state could not be deleted", 3000);
			}
		}
		break;
	}
	case PageOptions:		// (A game with no ID yet: the page says why it has none; the others open the Settings for one game.)
		if (in.back)
			det.page = PageActions;
		break;
	case PageCheats:
	{
		// The rows: the file (a game with an ID); Download or Update (a Dreamcast disc); the pages to
		// choose from; the cheats, a code's parts as one row.
		const bool gh = detailsDownload(g);
		const ps5::gamehacking::Game gg = detailsGhGame(g);
		const bool working = gh && ps5::gamehacking::busy();
		const int fileRows = hasId ? 1 : 0;
		const int ghAt = fileRows;
		const int choicesAt = ghAt + (gh ? 1 : 0);
		const size_t choiceCount = gh && !working ? ps5::gamehacking::choices(gg).size() : 0;
		const int cheatsAt = choicesAt + (int)choiceCount;
		const size_t notCheats = gh ? ps5::gamehacking::notUsable(gg).size() : 0;
		const int notUsableAt = cheatsAt + (hasId ? (int)det.cheatRows.size() : 0);
		const int n = notUsableAt + (notCheats == 0 ? 0 : 1 + (det.cheatNotUsable ? (int)notCheats : 0));
		det.row = std::clamp(det.row, 0, std::max(0, n - 1));	// rows gone (a download's pages)
		if (in.up && det.row > 0) det.row--;
		if (in.down && det.row < n - 1) det.row++;
		if (in.l2) det.row = std::max(0, det.row - 8);
		if (in.r2) det.row = std::min(std::max(0, n - 1), det.row + 8);
		if (in.back)
			det.page = PageActions;
		else if (gh && det.row == ghAt)
		{
			if (in.accept && !working)
			{
				if (ps5::gamehacking::downloaded(gg))
					ps5::gamehacking::update(gg);
				else
				{
					ps5::gamehacking::start(gg);
					detailsCheatFile(g);	// a file downloaded before is chosen at once
				}
			}
		}
		else if (gh && det.row >= choicesAt && det.row < cheatsAt)
		{
			if (in.accept && !working)
				ps5::gamehacking::choose(gg, (size_t)(det.row - choicesAt));
		}
		else if (hasId && det.row == 0)
		{
			int next = det.cheatFile;
			if (in.left) next--;
			if (in.right || in.accept) next++;
			next = std::clamp(next, -1, (int)det.cheatFiles.size() - 1);
			if (next != det.cheatFile)
			{
				det.cheatFile = next;
				ps5::cheats::choose(det.gameId, next < 0 ? "" : det.cheatFiles[next]);
				det.cheatFileKept = true;
				loadCheatList();
			}
		}
		else if (notCheats > 0 && det.row == notUsableAt)
		{
			if (in.accept || in.left || in.right)
				det.cheatNotUsable = !det.cheatNotUsable;
		}
		else if (hasId && (in.accept || in.left || in.right) && det.row >= cheatsAt
				&& det.row - cheatsAt < (int)det.cheatRows.size())
		{
			// Every part of the code on, or every part off.
			const ps5::cheatrows::Row& r = det.cheatRows[(size_t)(det.row - cheatsAt)];
			bool any = false;
			for (size_t i : r.parts)
				any = any || (i < det.cheatOn.size() && det.cheatOn[i]);
			for (size_t i : r.parts)
				if (i < det.cheatOn.size())
					det.cheatOn[i] = !any;
			saveCheatChoice();
		}
		break;
	}
	case PageManage:
		if (in.up && det.row > 0) det.row--;
		if (in.down && det.row < ManageRows - 1) det.row++;
		if (in.back)
			det.page = PageActions;
		else if (in.accept && det.row == ManageFavourite)
			ps5::library::setFavourite(pathsOf(g), !g.favourite);
		else if (in.accept && det.row == ManageHide)
			// The lists are made again after this: the library closes the
			// panel of a game that has left them.
			ps5::library::setHidden(pathsOf(g), !g.hidden);
		else if (in.accept && det.row == ManageCover)
			openCover(g);
		break;
	}
}

// A game's page (Triangle in the library): drawn by the new interface (pui::drawPage) from what
// the details know (det), over the whole screen. detailsInput has the pad.
void detailsPanel(ImDrawList *dl, Game& g, float t, bool selectDisk)
{
	using Line = pui::kit::Line;
	kitBegin(dl);
	pui::PageView p;
	p.open = t;
	p.game = puiGameOf(g);
	{
		std::string overview = !g.art.overview.empty() ? g.art.overview
				: g.art.busy ? "Looking for a description..."
				: !config::FetchBoxart ? "No description: Fetch Box Art is off in Settings > Games and Saves."
				: "No description available.";
		if (overview.size() > 700)
			overview = cutBytes(overview, 700) + "...";
		p.game.about = overview;
		p.game.file = g.media.fileName;
	}
	std::string meta;
	if (*regionText(g.art.region))
		meta = regionText(g.art.region);
	if (!g.art.releaseDate.empty())
		meta += (meta.empty() ? "" : "  \xc2\xb7  ") + g.art.releaseDate;
	if (!selectDisk)
		meta += (meta.empty() ? "" : "  \xc2\xb7  ") + playedLine();
	p.game.line = meta;
	const std::string id = !det.gameId.empty() ? det.gameId : g.art.uniqueId;
	if (selectDisk)
	{
		p.actions = { { ICON_FA_COMPACT_DISC, "Insert Disc" } };
		p.action = 0;
		p.hints = { { { "circle" }, "Back" }, { { "cross" }, "Insert" } };
		if (!id.empty())
			p.facts.push_back({ "ID", id });
		pui::drawPage(kitHost(), p, dl);
		return;
	}
	p.actions = { { ICON_FA_PLAY, "Play" }, { ICON_FA_CLOCK_ROTATE_LEFT, "Load state" }, { ICON_FA_SLIDERS, "Game options" },
			{ ICON_FA_BOLT, "Cheats" }, { ICON_FA_GEAR, "Manage" } };
	p.enabled = { true, !det.states.empty(), true, true, true };
	p.action = det.action;
	p.inList = det.page != PageActions;
	if (setsGrouped && g.setSize > 1)
		for (size_t disc : discSets[g.set])
		{
			if (&games[disc] == &g)
				p.disc = (int)p.discs.size();
			p.discs.push_back("Disc " + std::to_string(games[disc].discOrder));
		}
	// The facts of the overview.
	{
		std::string time = det.seconds == 0 && det.lastPlayed == 0 ? "None yet" : playTimeText(det.seconds);
		time[0] = (char)toupper((unsigned char)time[0]);
		p.facts.push_back({ "Played", time });
		p.facts.push_back({ "Last played", det.lastPlayed != 0 ? dayText(det.lastPlayed) : det.startedBefore ? "Before it was kept" : "Never" });
		p.facts.push_back({ "Save states", det.states.empty() ? "None" : std::to_string(det.states.size()) });
		// As the quick menu's Cheats entry says it: a code of several parts counted once.
		if (!det.gameId.empty())
		{
			int on = 0;
			for (const ps5::cheatrows::Row& r : det.cheatRows)
			{
				bool any = false;
				for (size_t i : r.parts)
					any = any || (i < det.cheatOn.size() && det.cheatOn[i]);
				on += any ? 1 : 0;
			}
			p.facts.push_back({ "Cheats", det.cheatRows.empty() ? "None" : on == 0 ? "Off" : std::to_string(on) + " on" });
		}
		if (!id.empty())
			p.facts.push_back({ "ID", id });
	}
	if (det.page == PageActions)
	{
		if (det.action == 1 && det.states.empty())
			p.note = "No saved state for this game yet: save one from the quick menu while playing.";
		if (setsGrouped && g.setSize > 1)
			p.hints = { { { "circle" }, "Back" }, { { "square" }, "Next disc" }, { { "dpad" }, "Choose" }, { { "cross" }, "Select" } };
		else
			p.hints = { { { "circle" }, "Back" }, { { "dpad" }, "Choose" }, { { "cross" }, "Select" } };
		pui::drawPage(kitHost(), p, dl);
		return;
	}

	const char *names[] = { "", "Start from a saved state", "Game options", "Cheats", "Manage" };
	p.listTitle = names[det.page];
	if ((det.page == PageOptions || (det.page == PageCheats && !detailsDownload(g))) && det.gameId.empty())
	{
		p.empty = "Start this game once first. PSFlyCast keeps a game's own options and cheats under the ID it reads from the "
				"game when it runs, and this one has not run yet.";
		p.hints = { { { "circle" }, "Back" } };
		pui::drawPage(kitHost(), p, dl);
		return;
	}
	if (det.page == PageManage && det.coverGeneration != ps5::covers::generation())
	{
		// Asked of the files once, and again when a cover changed: not every frame.
		det.coverGeneration = ps5::covers::generation();
		const std::string base = get_file_basename(g.media.fileName);
		det.cover = ps5::covers::current(base);
		// A .png in the covers folder that nothing is noted about is the
		// user's, or one an earlier build downloaded (which kept no notes):
		// the row does not say whose. "Change cover" finds out.
		det.coverSure = det.cover != ps5::covers::Own || ps5::covers::ownFile(base) != ps5::folders::coversPrefix() + base + ".png";
	}
	if (det.page == PageStates)
	{
		for (int i = 0; i < (int)det.states.size(); i++)
		{
			const auto& [slot, when] = det.states[i];
			Line l;
			l.icon = ICON_FA_FLOPPY_DISK;
			l.label = "Slot " + std::to_string(slot + 1);
			if (det.deleteArmed == i)
			{
				l.value = "Triangle again to delete";
				l.valueColour = col::warm;
			}
			else
				l.value = timeToShortDateTimeString(when);
			p.lines.push_back(l);
		}
		p.hints = { { { "circle" }, "Back" }, { { "triangle" }, "Delete" }, { { "dpad" }, "Slot" }, { { "cross" }, "Start from it" } };
	}
	else if (det.page == PageCheats)
	{
		const bool hasId = !det.gameId.empty();
		const bool gh = detailsDownload(g);
		const ps5::gamehacking::Game gg = detailsGhGame(g);
		const bool working = gh && ps5::gamehacking::busy();
		if (hasId)
		{
			Line file;
			file.icon = ICON_FA_FOLDER_OPEN;
			file.label = "Cheat file";
			file.value = det.cheatFile < 0 ? "None" : det.cheatFiles[det.cheatFile].substr(0, det.cheatFiles[det.cheatFile].size() - 4);
			file.kind = Line::Choice;
			p.lines.push_back(file);
		}
		const int ghAt = hasId ? 1 : 0;
		int choicesAt = ghAt;
		if (gh)
		{
			Line l;
			l.icon = ICON_FA_DOWNLOAD;
			l.label = ps5::gamehacking::downloaded(gg) ? "Update cheats from GameHacking.org" : "Download cheats from GameHacking.org";
			l.value = working ? "Working..." : "";
			p.lines.push_back(l);
			choicesAt++;
			if (!working)
				for (const std::string& c : ps5::gamehacking::choices(gg))
				{
					Line r;
					r.icon = ICON_FA_DOWNLOAD;
					r.label = c;
					r.value = "Use this page";
					p.lines.push_back(r);
				}
		}
		const int cheatsAt = (int)p.lines.size();
		if (hasId)
			for (const ps5::cheatrows::Row& r : det.cheatRows)
			{
				Line l;
				l.label = r.label;
				l.kind = Line::Toggle;
				for (size_t i : r.parts)
					l.on = l.on || (i < det.cheatOn.size() && det.cheatOn[i]);
				p.lines.push_back(l);
			}
		// The codes that are not cheats: one row that lists them when chosen, as in the quick menu.
		const int notUsableAt = (int)p.lines.size();
		const std::vector<std::string> notUsable = gh ? ps5::gamehacking::notUsable(gg) : std::vector<std::string>();
		if (!notUsable.empty())
		{
			Line l;
			l.icon = ICON_FA_CIRCLE_INFO;
			l.label = std::to_string(notUsable.size()) + (notUsable.size() == 1 ? " code is not a cheat Flycast can use"
					: " codes are not cheats Flycast can use");
			l.value = det.cheatNotUsable ? "Hide" : "Show";
			p.lines.push_back(l);
			if (det.cheatNotUsable)
				for (const std::string& why : notUsable)
				{
					Line w;
					w.icon = ICON_FA_CIRCLE_INFO;
					w.label = "Not a cheat: " + why;
					p.lines.push_back(w);
				}
		}
		std::string note = gh ? ps5::gamehacking::note(gg) : std::string();
		if (!note.empty())
			p.note = note;
		else if (!hasId)
			p.note = "Download this game's cheats from GameHacking.org above. Its own cheat file and which cheats are on are "
					"kept under the ID read from the disc.";
		else if (det.cheatRows.empty())
			p.note = cheatsEmptyText(det.cheatFiles.empty(), det.cheatFile >= 0, gh);
		const CheatRow kind = !hasId || det.row != 0 ? (gh && det.row == ghAt ? CheatRow::Download
				: det.row < cheatsAt ? (det.row >= choicesAt ? CheatRow::Page : CheatRow::File)
				: det.row < notUsableAt ? CheatRow::Cheat : det.row == notUsableAt ? CheatRow::NotUsableCount : CheatRow::NotUsable)
				: CheatRow::File;
		p.hints = cheatHints(kind, gh && ps5::gamehacking::downloaded(gg), det.cheatNotUsable);
	}
	else
	{
		std::string time = det.seconds == 0 && det.lastPlayed == 0 ? "None yet" : playTimeText(det.seconds);
		time[0] = (char)toupper((unsigned char)time[0]);
		const auto add = [&](const char *icon, const char *label, Line::Kind kind, const std::string& value, bool on = false) {
			Line l;
			l.icon = icon;
			l.label = label;
			l.kind = kind;
			l.value = value;
			l.on = on;
			p.lines.push_back(l);
		};
		// In the order of ManageFavourite, ManageHide, ManageCover, ManageTime, then the last played.
		add(ICON_FA_STAR, "Favourite", Line::Toggle, "", g.favourite);
		add(g.hidden ? ICON_FA_EYE : ICON_FA_EYE_SLASH, g.hidden ? "Show in the library again" : "Hide from the library", Line::Opens, "");
		add(ICON_FA_IMAGE, "Change cover", Line::Opens, det.coverSure ? coverChoiceName(det.cover) : "");
		add(ICON_FA_CLOCK, "Time played", Line::Info, time);
		add(ICON_FA_CLOCK_ROTATE_LEFT, "Last played", Line::Info,
				det.lastPlayed != 0 ? dayText(det.lastPlayed) : det.startedBefore ? "Before play time was kept" : "Never");
		while ((int)p.lines.size() > ManageRows)
			p.lines.pop_back();
		// What the focused row is about.
		const bool set = setsGrouped && g.setSize > 1;
		switch (det.row)
		{
		case ManageFavourite:
			p.note = "A favourite is on the Favourites shelf, and has a star in the grid and in the list.";
			break;
		case ManageHide:
			p.note = g.hidden ? "Puts the game back in the library's lists, as it was."
					: "The game leaves every list. Settings > Games and Saves > Show Hidden Games lists it again, dimmed, "
						"and this row then brings it back.";
			break;
		case ManageCover:
			p.note = set ? "Another picture from the covers' collection, or the one PSFlyCast finds by itself. "
						"Every disc of the game takes it."
					: "Another picture from the covers' collection, or the one PSFlyCast finds by itself.";
			break;
		case ManageTime:
			p.note = set ? "The time the game itself ran, all its discs together: not the time in the quick menu or the Settings."
					: "The time the game itself ran: not the time in the quick menu or the Settings.";
			break;
		default:
			break;
		}
		if (det.row == ManageFavourite)
			p.hints = { { { "circle" }, "Back" }, { { "dpad" }, "Move" }, { { "cross" }, "On / off" } };
		else if (det.row <= ManageCover)
			p.hints = { { { "circle" }, "Back" }, { { "dpad" }, "Move" }, { { "cross" }, "Select" } };
		else
			p.hints = { { { "circle" }, "Back" }, { { "dpad" }, "Move" } };
	}
	det.row = std::clamp(det.row, 0, std::max(0, (int)p.lines.size() - 1));
	p.line = det.row;
	pui::drawPage(kitHost(), p, dl);
}

} // namespace

void gameStarted(const std::string& path)
{
	// Its time played counts from when it runs.
	ps5::library::playing(path);
	loadRecents();
	recentPaths.erase(std::remove(recentPaths.begin(), recentPaths.end(), path), recentPaths.end());
	recentPaths.insert(recentPaths.begin(), path);
	if (recentPaths.size() > 15)
		recentPaths.resize(15);
	saveRecents();
	// The disc started stands for its set from now on.
	setsDirty = true;
	frontChoice.clear();
	lib.shelf = 0;
	if (!lib.shelves.empty())
		lib.shelves[0].focus = 0;
	// Back in the Library, the focus is on this game, in every view.
	focusLastPlayed = true;
}

namespace
{

// ---- the focused game's video, where its cover is

struct HeroVideo
{
	std::string game;
	double since = 0;
	float fade = 0;
} heroVideo;

// The name ES-DE gives a game's media: its file's, without the extension; a disc's own
// folder when the file is called after what it is (a GDI is often "disc").
std::string videoStem(const Game& g)
{
	std::string path = g.media.path;
	if (path.rfind("ps5disc:", 0) == 0)
		return "";
	const size_t hash = path.find('#');
	if (hash != std::string::npos)
		path.resize(hash);
	size_t slash = path.find_last_of('/');
	std::string file = slash == std::string::npos ? path : path.substr(slash + 1);
	const size_t dot = file.find_last_of('.');
	std::string stem = dot == std::string::npos ? file : file.substr(0, dot);
	std::string lower = stem;
	for (char& c : lower)
		c = (char)std::tolower((unsigned char)c);
	if ((lower == "disc" || lower == "track01" || lower == "game" || lower == "index") && slash != std::string::npos && slash > 0)
	{
		const size_t before = path.find_last_of('/', slash - 1);
		stem = path.substr(before == std::string::npos ? 0 : before + 1, slash - (before == std::string::npos ? 0 : before + 1));
	}
	return stem;
}

// The video's picture once the game has been in focus a moment and has one; none before.
ImTextureID heroVideoTexture(const Game *focused, bool shown)
{
	if (focused == nullptr || !shown || !ps5::GameVideos || !ps5::video::available())
	{
		heroVideo.fade = approach(heroVideo.fade, 0, 8);
		if (heroVideo.fade < 0.01f)
		{
			heroVideo.game.clear();
			ps5::video::stop();
		}
		return ImTextureID();
	}
	if (heroVideo.game != focused->media.path)
	{
		heroVideo.game = focused->media.path;
		heroVideo.since = timeNow;
		heroVideo.fade = 0;
		ps5::video::stop();
	}
	if (timeNow - heroVideo.since < 1.2)
		return ImTextureID();
	const std::string file = ps5::video::find(videoStem(*focused), focused->title, focused->media.path);
	if (file.empty())
		return ImTextureID();
	ps5::video::play(file, true, ps5::GameVideoVolume / 100.f);
	int w = 0, h = 0;
	void *id = ps5::video::picture(w, h);
	if (id == nullptr || ps5::video::ended())
	{
		heroVideo.fade = approach(heroVideo.fade, 0, 8);
		return ImTextureID();
	}
	heroVideo.fade = approach(heroVideo.fade, 1, 4);
	return (ImTextureID)id;
}


// The focused game's video in place of its cover, in the rectangle where the cover is (list and grid).
void coverVideo(ImDrawList *dl, const Game *focused, float x, float y, float w, float h, float r)
{
	const ImTextureID clip = heroVideoTexture(focused, true);
	if (clip != ImTextureID() && heroVideo.fade > 0.01f)
		imageFill(dl, clip, x, y, w, h, r, alpha(col::text, heroVideo.fade));
}

// ---- the shelves view: the focused game's art behind its title, shelves below

void drawShelves(ImDrawList *dl, Game *focused, bool selectDisk)
{
	const float heroTop = 96, heroH = 470;
	if (focused != nullptr)
	{
		if (focused->media.path != lib.heroPath)
		{
			lib.heroPath = focused->media.path;
			lib.heroFade = 0;
		}
		lib.heroFade = approach(lib.heroFade, 1, 8);
		const ImTextureID id = coverTexture(*focused);
		// The video plays where the cover is, and with no cover to fade from as well.
		const ImTextureID clip = heroVideoTexture(focused, true);
		if (id != ImTextureID() || clip != ImTextureID())
		{
			// The art fills the right of the hero, fading into the backdrop
			// from its left edge and toward the shelves.
			// It breathes: a slow push in and out, when everything moves.
			const float push = motion() == MotionFull ? 1.035f + 0.03f * std::sin((float)timeNow * 0.21f) : 1.f;
			const float aw = W * 0.66f * push, ah = (heroH + 150) * push;
			if (id != ImTextureID())
			imageFade(dl, id, W - W * 0.66f - (aw - W * 0.66f) * 0.5f, heroTop - (ah - heroH - 150) * 0.3f, aw, ah,
					0.6f * lib.heroFade * (1.f - heroVideo.fade),
					{ 0.f, 0.5f, 1.f }, { 0.f, 1.f, 1.f }, { 0.f, 0.55f, 1.f }, { 1.f, 0.8f, 0.f });
			if (clip != ImTextureID() && heroVideo.fade > 0.01f)
				imageFade(dl, clip, W - W * 0.66f - (aw - W * 0.66f) * 0.5f, heroTop - (ah - heroH - 150) * 0.3f, aw, ah,
						0.6f * lib.heroFade * heroVideo.fade,
						{ 0.f, 0.5f, 1.f }, { 0.f, 1.f, 1.f }, { 0.f, 0.55f, 1.f }, { 1.f, 0.8f, 0.f });
		}
		const float tx = 96;
		const float a = lib.heroFade;
		const std::string badge = platformText(*focused);
		const ImVec2 bs = textSize(bold(), 20, badge.c_str());
		rect(dl, tx, heroTop + 96, bs.x + 28, 36, alpha(focused->media.arcade ? col::warm : col::accent, 0.25f * a), 8);
		text(dl, bold(), 20, tx + 14, heroTop + 114 - bs.y / 2, alpha(focused->media.arcade ? col::warm : col::accent, a), badge.c_str());
		text(dl, bold(), 72, tx, heroTop + 150 + (1 - a) * 16, alpha(col::text, a), fit(bold(), 72, focused->title, W * 0.55f).c_str());
		const std::string meta = metaText(*focused);
		text(dl, regular(), 26, tx, heroTop + 248, alpha(col::dim, a), meta.c_str());

		// The Play button.
		const char *play = selectDisk ? ICON_FA_COMPACT_DISC "   Insert disc" : ICON_FA_PLAY "   Play";
		const ImVec2 ps = textSize(bold(), 30, play);
		const float bw = ps.x + 96, by = heroTop + 304;
		const float pulse = 0.5f + 0.5f * std::sin((float)timeNow * 2.4f);
		glow(dl, tx, by, bw, 68, 34, alpha(col::accent, 0.6f + 0.4f * pulse), 16);
		rect(dl, tx, by, bw, 68, col::accent, 34);
		glyph(dl, Glyph::Cross, tx + 18, by + 34, 34);
		text(dl, bold(), 30, tx + 66, by + 34 - ps.y / 2, col::text, play);
	}

	const float cardW = 228, cardH = 228, gap = 28;
	const float shelfH = cardH + 92;
	const float shelvesTop = heroTop + heroH + 10;
	lib.shelfAnim = approach(lib.shelfAnim, (float)lib.shelf, 12);
	dl->PushClipRect(V(0, shelvesTop - 30), V(W, H - 72), true);
	for (int si = 0; si < (int)lib.shelves.size(); si++)
	{
		Shelf& sh = lib.shelves[si];
		const float y = shelvesTop + (si - lib.shelfAnim) * shelfH;
		if (y > H || y + shelfH < shelvesTop - shelfH)
			continue;
		const bool active = si == lib.shelf;
		const std::string header = sh.name + "   " + std::to_string(sh.items.size());
		text(dl, bold(), 28, 96, y, active ? col::text : col::faint, header.c_str());

		// Keep the focused card near the left third, as Steam does.
		const int visible = std::max(1, (int)((W - 96) / (cardW + gap)));
		float target = std::clamp((float)sh.focus - 1.f, 0.f, std::max(0.f, (float)sh.items.size() - visible + 0.6f));
		sh.scroll = approach(sh.scroll, target, 12);
		// The focus travels from card to card: each card is lifted by how
		// near the focus is to it.
		sh.focusAnim = sh.focusAnim < 0 || motion() == MotionOff ? (float)sh.focus : approach(sh.focusAnim, (float)sh.focus, 18);
		const float sinceEntrance = (float)(timeNow - entrance.at);
		for (int i = 0; i < (int)sh.items.size(); i++)
		{
			const float x = 96 + (i - sh.scroll) * (cardW + gap);
			if (x > W || x + cardW < -cardW)
				continue;
			Game& g = games[sh.items[i]];
			const float near = active && !lib.details ? std::clamp(1.f - std::fabs((float)i - sh.focusAnim), 0.f, 1.f) : 0.f;
			const bool on = active && i == sh.focus && !lib.details;
			const float grow = 18.f * near;
			const float cx = x - grow / 2, cy = y + 48 - grow / 2;
			// The cards of a screen that has just come in rise one after another.
			const bool rising = motion() == MotionFull && sinceEntrance < 1.2f;
			const Layer card = beginLayer(dl);
			if (near > 0.02f)
			{
				const float breath = motion() == MotionFull ? 0.78f + 0.22f * std::sin((float)timeNow * 2.4f) : 1.f;
				glow(dl, cx, cy, cardW + grow, cardH + grow, 14, alpha(col::accent, near * breath), 22);
			}
			drawCover(dl, g, cx, cy, cardW + grow, cardH + grow, 12, near);
			coverMarks(dl, g, cx, cy, cardW + grow, cardH + grow, 12, false);
			// The focus as the new interface rings it.
			if (near > 0.02f)
				outline(dl, cx - 5, cy - 5, cardW + grow + 10, cardH + grow + 10, alpha(col::text, near), 16, 4);
			if (on && motion() == MotionFull)
			{
				// A band of light crosses the focused cover now and then.
				const float sweep = std::fmod((float)timeNow, 5.f) / 0.9f;
				if (sweep < 1.f)
				{
					const float w = cardW + grow, bx = cx - w * 0.6f + sweep * w * 1.8f;
					dl->PushClipRect(V(cx + 4, cy + 4), V(cx + w - 4, cy + cardH + grow - 4), true);
					const ImU32 lit = col::rgba(255, 255, 255, 34), none = col::rgba(255, 255, 255, 0);
					quad(dl, V(bx, cy), V(bx + w * 0.22f, cy), V(bx + w * 0.22f - 70, cy + cardH + grow), V(bx - 70, cy + cardH + grow),
							none, lit, lit, none);
					quad(dl, V(bx + w * 0.22f, cy), V(bx + w * 0.44f, cy), V(bx + w * 0.44f - 70, cy + cardH + grow),
							V(bx + w * 0.22f - 70, cy + cardH + grow), lit, none, none, lit);
					dl->PopClipRect();
				}
			}
			if (near > 0.02f)
				outline(dl, cx - 4, cy - 4, cardW + grow + 8, cardH + grow + 8, alpha(col::text, near), 15, 4);
			else if (!active)
				rect(dl, cx, cy, cardW, cardH, col::rgba(0, 0, 0, 90), 12);
			if (rising)
			{
				const float e = easeOut((sinceEntrance - 0.05f * std::min(i - (int)sh.scroll, 8) - 0.08f * si) / 0.4f);
				endLayer(card, e, 0, (1 - e) * 34);
			}
		}
	}
	dl->PopClipRect();
}

// ---- the grid view: every game's cover, eight to a row

constexpr int GridColumns = 8;
constexpr int GridAhead = 4;	// rows

void drawGrid(ImDrawList *dl, Game *focused)
{
	// The focused game, named above the grid.
	const float top = 96;
	if (focused != nullptr)
	{
		text(dl, bold(), 44, 96, top + 34, col::text, fit(bold(), 44, focused->title, W - 96 - 520).c_str());
		const std::string badge = platformText(*focused);
		std::string meta = metaText(*focused);
		const ImU32 tint = focused->media.arcade ? col::warm : col::accent;
		const ImVec2 bs = textSize(bold(), 20, badge.c_str());
		rect(dl, 96, top + 96, bs.x + 24, 32, alpha(tint, 0.25f), 8);
		text(dl, bold(), 20, 108, top + 112 - bs.y / 2, tint, badge.c_str());
		text(dl, regular(), 24, 96 + bs.x + 44, top + 98, col::dim, meta.c_str());
	}
	const std::string count = std::to_string(lib.flat.size()) + (lib.flat.size() == 1 ? " game" : " games");
	const ImVec2 cs = textSize(regular(), 24, count.c_str());
	text(dl, regular(), 24, W - 96 - cs.x, top + 98, col::faint, count.c_str());

	const float gap = 24;
	const float cardW = (W - 192 - gap * (GridColumns - 1)) / GridColumns;
	const float cardH = cardW;
	const float gridTop = top + 160;
	const float viewH = H - 72 - gridTop;
	const int rows = ((int)lib.flat.size() + GridColumns - 1) / GridColumns;
	const int focusRow = lib.flatFocus / GridColumns;
	const float rowH = cardH + gap;
	const float visibleRows = viewH / rowH;
	const float target = std::clamp((float)focusRow - (visibleRows - 1) / 2,
			0.f, std::max(0.f, (float)rows - visibleRows + 0.25f));
	lib.flatScroll = approach(lib.flatScroll, target, 14);
	{
		const float column = (float)(lib.flatFocus % GridColumns), row = (float)(lib.flatFocus / GridColumns);
		const bool jump = lib.ringColumn < 0 || motion() == MotionOff;
		lib.ringColumn = jump ? column : approach(lib.ringColumn, column, 20);
		lib.ringRow = jump ? row : approach(lib.ringRow, row, 20);
	}
	dl->PushClipRect(V(0, gridTop - 20), V(W, H - 72), true);
	for (int i = 0; i < (int)lib.flat.size(); i++)
	{
		const int row = i / GridColumns, column = i % GridColumns;
		const float y = gridTop + (row - lib.flatScroll) * rowH;
		if (y > H || y + cardH < gridTop - cardH)
			continue;
		const float x = 96 + column * (cardW + gap);
		Game& g = games[lib.flat[i]];
		// Lifted by how near the travelling focus is.
		const float near = lib.details ? 0.f : std::clamp(1.f - std::fabs(column - lib.ringColumn), 0.f, 1.f)
				* std::clamp(1.f - std::fabs(row - lib.ringRow), 0.f, 1.f);
		const float grow = 14.f * near;
		if (near > 0.02f)
			glow(dl, x - grow / 2, y - grow / 2, cardW + grow, cardH + grow, 12, alpha(col::accent, near), 20);
		drawCover(dl, g, x - grow / 2, y - grow / 2, cardW + grow, cardH + grow, 10, near);
		if (focused != nullptr && &g == focused && !lib.details)
			coverVideo(dl, focused, x - grow / 2, y - grow / 2, cardW + grow, cardH + grow, 10);
		coverMarks(dl, g, x - grow / 2, y - grow / 2, cardW + grow, cardH + grow, 10, true);
		if (near > 0.02f)
			outline(dl, x - grow / 2 - 4, y - grow / 2 - 4, cardW + grow + 8, cardH + grow + 8, alpha(col::text, near), 13, 4);
	}
	dl->PopClipRect();
	// The covers of the next rows, both ways, are read before they come into view.
	const int firstRow = (int)lib.flatScroll, lastRow = (int)(lib.flatScroll + visibleRows);
	for (int row = std::max(0, firstRow - GridAhead); row <= std::min(rows - 1, lastRow + GridAhead); row++)
		if (row < firstRow || row > lastRow)
			for (int i = row * GridColumns; i < std::min((row + 1) * GridColumns, (int)lib.flat.size()); i++)
				ps5::pictures::get(coverPath(games[lib.flat[i]]), false, true);
}

// ---- the list view: titles on the left, the focused game on the right

void drawList(ImDrawList *dl, Game *focused, bool selectDisk)
{
	const float top = 96 + 40;
	const float listX = 96, listW = W * 0.56f - 96;
	const float rowH = 76;
	const float viewH = H - 72 - top - 24;
	const float visibleRows = viewH / rowH;
	const float target = std::clamp((float)lib.flatFocus - (visibleRows - 1) / 2,
			0.f, std::max(0.f, (float)lib.flat.size() - visibleRows));
	lib.flatScroll = approach(lib.flatScroll, target, 16);
	rect(dl, listX - 16, top - 12, listW + 32, viewH + 24, col::panel, 18);
	dl->PushClipRect(V(listX - 16, top), V(listX + listW + 16, top + viewH), true);
	// The highlight slides from row to row.
	lib.listRow = lib.listRow < 0 || motion() == MotionOff ? (float)lib.flatFocus : approach(lib.listRow, (float)lib.flatFocus, 22);
	if (!lib.details)
		rect(dl, listX, top + (lib.listRow - lib.flatScroll) * rowH + 2, listW, rowH - 4, col::accent, 12);
	for (int i = 0; i < (int)lib.flat.size(); i++)
	{
		const float y = top + (i - lib.flatScroll) * rowH;
		if (y > H || y + rowH < top - rowH)
			continue;
		Game& g = games[lib.flat[i]];
		const bool on = i == lib.flatFocus && !lib.details;
		const ImTextureID id = coverTexture(g);
		if (id != ImTextureID())
			imageFill(dl, id, listX + 12, y + 8, rowH - 16, rowH - 16, 8);
		else
			rect(dl, listX + 12, y + 8, rowH - 16, rowH - 16, col::card, 8);
		if (g.hidden)
			rect(dl, listX + 12, y + 8, rowH - 16, rowH - 16, alpha(on ? col::accent : col::panel, 0.64f), 8);
		const std::string badge = platformText(g);
		const ImVec2 bs = textSize(regular(), 20, badge.c_str());
		// A favourite's star and a hidden game's struck-through eye, before the badge.
		float titleEnd = listX + listW - 48 - bs.x;
		auto mark = [&](const char *icon, ImU32 colour) {
			const ImVec2 is = textSize(regular(), 20, icon);
			text(dl, regular(), 20, titleEnd - is.x, y + 28, on ? col::text : colour, icon);
			titleEnd -= is.x + 18;
		};
		if (g.hidden)
			mark(ICON_FA_EYE_SLASH, col::faint);
		if (g.favourite)
			mark(ICON_FA_STAR, col::warm);
		text(dl, bold(), 28, listX + rowH + 12, y + 22, on ? col::text : g.hidden ? col::faint : col::dim,
				fit(bold(), 28, g.title, titleEnd - (listX + rowH + 12)).c_str());
		text(dl, regular(), 20, listX + listW - 24 - bs.x, y + 28,
				on ? col::text : (g.media.arcade ? alpha(col::warm, 0.8f) : col::faint), badge.c_str());
	}
	dl->PopClipRect();

	if (focused == nullptr)
		return;
	const float px = listX + listW + 64, pw = W - px - 96;
	const float cover = std::min(pw, 440.f);
	drawCover(dl, *focused, px, top, cover, cover, 16, 1);
	coverVideo(dl, focused, px, top, cover, cover, 16);
	coverMarks(dl, *focused, px, top, cover, cover, 16, true);
	float y = top + cover + 36;
	y += text(dl, bold(), 40, px, y, col::text, focused->title.c_str(), pw).y + 14;
	const ImU32 tint = focused->media.arcade ? col::warm : col::accent;
	std::string meta = platformText(*focused);
	const std::string more = metaText(*focused);
	if (!more.empty())
		meta += "   ·   " + more;
	y += text(dl, bold(), 22, px, y, tint, meta.c_str(), pw).y + 18;
	if (!focused->art.overview.empty())
	{
		std::string overview = focused->art.overview;
		if (overview.size() > 420)
			overview = cutBytes(overview, 420) + "...";
		dl->PushClipRect(V(px, y), V(px + pw, H - 72 - 150), true);
		text(dl, regular(), 22, px, y, col::dim, overview.c_str(), pw);
		dl->PopClipRect();
	}
	// The Play button.
	const char *play = selectDisk ? ICON_FA_COMPACT_DISC "   Insert disc" : ICON_FA_PLAY "   Play";
	const ImVec2 ps = textSize(bold(), 28, play);
	const float bw = ps.x + 90, by = H - 72 - 110;
	rect(dl, px, by, bw, 62, col::accent, 31);
	glyph(dl, Glyph::Cross, px + 16, by + 31, 32);
	text(dl, bold(), 28, px + 62, by + 31 - ps.y / 2, col::text, play);
	text(dl, regular(), 20, px + bw + 24, by + 20, col::faint, fit(regular(), 20, focused->media.fileName, pw - bw - 24).c_str());
}

} // namespace

bool loading(const char *label, float progress, bool cancelling);

// The screen while a network disc is inserted; false when there is none.
bool discSwapScreen()
{
	if (!discSwap.active)
		return false;
	if (discSwap.task.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
	{
		discSwap.active = false;
		const bool cancelled = discSwap.cancelling;
		const std::string share = ps5::smb::lastError();
		ps5::smb::endLoad();
		try {
			discSwap.task.get();
			if (!cancelled)
			{
				gui_setState(GuiState::Closed);
				return true;	// nothing more to draw: the game goes on
			}
		} catch (const std::exception& e) {
			if (!cancelled)
				gui_error(std::string(e.what()) + (share.empty() ? "" : "\n\nThe network share: " + share));
		}
		// Cancelled or refused: back where it was asked for. The quick menu's disc went through
		// the library's disc list only to be waited for; its game is still stopped there.
		if (discSwap.fromQuickMenu && gui_state == GuiState::SelectDisk)
			gui_setState(GuiState::Commands);
		discSwap.fromQuickMenu = false;
		return false;
	}
	if (loading("Inserting the disc...", 0.f, discSwap.cancelling))
	{
		discSwap.cancelling = true;
		ps5::smb::cancelLoad();
	}
	return true;
}

// ---------------------------------------------------------------- dialogs
//
// A panel over a screen, which is dimmed and hears nothing meanwhile: the
// screen hands the dialog the pad's input and keeps none of it. They are
// drawn on the foreground list, over everything the screen draws.

// The panel; returns its top left.
ImVec2 dialogPanel(ImDrawList *dl, float w, float h)
{
	rect(dl, 0, 0, W, H, col::rgba(4, 6, 10, 176));
	const float x = (W - w) / 2, y = (H - h) / 2 - 16;
	// The kit's card, opaque (what is behind is dimmed, not shown through), lit by the accent.
	kitBegin(dl);
	pui::kit::shadow(x, y + 12, w, h, 28, col::rgba(0, 0, 0, 170), 40);
	rect(dl, x, y, w, h, col::panel, 28);
	dl->PushClipRect(V(x, y), V(x + w, y + h), true);
	pui::kit::glow(x + w * 0.2f, y - 40, std::max(w, h) * 0.8f, alpha(col::accent, 0.16f));
	dl->PopClipRect();
	outline(dl, x, y, w, h, col::rgba(255, 255, 255, 20), 28, 1.5f);
	dl->AddLine(V(x + 28, y + 1), V(x + w - 28, y + 1), col::rgba(255, 255, 255, 30), 1.5f * S);
	return ImVec2(x, y);
}

// A dialog's button: the pad's button and what it does. Returns its width.
float dialogButton(ImDrawList *dl, float x, float y, Glyph g, const char *label, bool primary)
{
	const float h = 60;
	const float gw = glyphWidth(g);
	const float w = 20 + gw + 14 + textSize(bold(), 24, label).x + 30;
	if (primary)
		glow(dl, x, y, w, h, h / 2, alpha(col::accent, 0.5f), 12);
	rect(dl, x, y, w, h, primary ? col::accent : alpha(col::panelHi, 0.9f), h / 2);
	if (!primary)
		outline(dl, x, y, w, h, col::rgba(255, 255, 255, 26), h / 2, 1.5f);
	glyph(dl, g, x + 20, y + h / 2);
	const ImVec2 ls = textSize(bold(), 24, label);
	text(dl, bold(), 24, x + 20 + gw + 14, y + h / 2 - ls.y / 2, col::text, label);
	return w;
}

// ---- the console's own keyboard (ps5_ime.cpp)

bool openKeyboard(int purpose, const char *title, const char *placeholder, const std::string& value, size_t maxLength,
		ps5::ime::Kind kind = ps5::ime::Kind::Text)
{
	if (!ps5::ime::open(title, placeholder, value, maxLength, kind))
	{
		ps5::sound::cue(ps5::sound::Cue::Refuse);
		os_notify("The keyboard did not open", 4000, "the boot log (Settings > System > Logs) says why");
		return false;
	}
	keyboardFor = purpose;
	return true;
}

// Asked each frame by the screen that can open it: -1 while the keyboard is
// up (the pad is the keyboard's), what the text is for, once, when it was
// accepted (typed is the text), and 0 otherwise.
int keyboardState(std::string& typed)
{
	if (keyboardFor == KeyboardNone)
		return 0;
	switch (ps5::ime::poll())
	{
	case ps5::ime::State::Open:
		return -1;
	case ps5::ime::State::Accepted:
	{
		const int purpose = keyboardFor;
		keyboardFor = KeyboardNone;
		typed = ps5::ime::text();
		return purpose;
	}
	default:
		keyboardFor = KeyboardNone;
		return 0;
	}
}

// ---- leaving PSFlyCast, from the library

struct QuitUi
{
	bool open = false;
} quitUi;

void quitDialog(ImDrawList *dl, const Input& given)
{
	if (given.accept)
	{
		quitUi.open = false;
		dc_exit();
	}
	else if (given.back)
		quitUi.open = false;
	const float w = 700, h = 286, pad = 52;
	const ImVec2 at = dialogPanel(dl, w, h);
	text(dl, bold(), 38, at.x + pad, at.y + pad - 6, col::text, "Quit PSFlyCast?");
	text(dl, regular(), 23, at.x + pad, at.y + pad + 50, col::dim, "Back to the console's home screen");
	float x = at.x + pad;
	const float y = at.y + h - pad - 60 + 8;
	x += dialogButton(dl, x, y, Glyph::Cross, "Quit", true) + 20;
	dialogButton(dl, x, y, Glyph::Circle, "Stay", false);
}

void folderAskDialog(ImDrawList *dl, const Input& given)
{
	if (given.back)
		folderAsk.open = false;
	else if (given.accept)
	{
		folderAsk.open = false;
		folderAsk.acceptedFor = folderAsk.folder;
		for (Game& g : games)
			if (g.media.path == folderAsk.path)
			{
				launch(g, false, folderAsk.slot);
				break;
			}
	}
	const float w = 1100, h = 420, pad = 52;
	const ImVec2 at = dialogPanel(dl, w, h);
	text(dl, bold(), 38, at.x + pad, at.y + pad - 6, col::text, "The folder for save states is not there");
	text(dl, regular(), 24, at.x + pad, at.y + pad + 54, col::dim,
			"Is the drive in? PSFlyCast would start the game with another folder for save states (the next one in the list, or its own), "
			"and this game's saved states would look gone until the drive is back.", w - 2 * pad);
	text(dl, regular(), 22, at.x + pad, at.y + pad + 160, col::faint, folderAsk.folder.c_str());
	float x = at.x + pad;
	const float y = at.y + h - pad - 60 + 8;
	x += dialogButton(dl, x, y, Glyph::Circle, "Go back", true) + 20;
	dialogButton(dl, x, y, Glyph::Cross, "Start without them", false);
}

namespace
{

// ---- where the game was left (as OGBox asks it, OGBox by Press5elect)
//
// A game that stopped with "Auto save state" on left a state of where it was. Started again from
// the list or its page while "Auto load state" is off, it asks: go on from there, or start from
// the beginning. Without the question the state was only reachable through Load state.

struct ResumeUi
{
	bool open = false;
	std::string path;		// the game's
	std::string title;
	int slot = 0;
	time_t saved = 0;
} resumeUi;

// The game's state in the slot an auto-saved state goes to, if there is one, and when it was saved.
bool leftState(const Game& g, int& slot, time_t& saved)
{
	slot = config::SavestateSlot;
	const std::string base = get_file_basename(g.media.fileName);
	// Asked of the drive at most every 2 seconds for the same game and slot (Home asks each frame).
	// The states folders are resolved then too, not every frame (that looked at each of them).
	static std::string askedFor;
	static double askedAt = -10;
	static bool there = false;
	static time_t when = 0;
	const std::string key = base + "\n" + std::to_string(slot);
	if (key != askedFor || timeNow > askedAt + 2 || timeNow < askedAt)
	{
		askedFor = key;
		askedAt = timeNow;
		struct stat st;
		there = stat(ps5::folders::stateFile(base + (slot > 0 ? "_" + std::to_string(slot) : "") + ".state").c_str(), &st) == 0;
		when = there ? st.st_mtime : 0;
	}
	if (!there)
		return false;
	saved = when;
	return true;
}

// Cross on a game: asks first when it has a state of where it was left, else starts it.
void playGame(Game& g, bool selectDisk)
{
	int slot = 0;
	time_t saved = 0;
	if (!selectDisk && !config::AutoLoadState && config::AutoSaveState && !g.media.path.empty() && leftState(g, slot, saved))
	{
		resumeUi = ResumeUi{};
		resumeUi.open = true;
		resumeUi.path = g.media.path;
		resumeUi.title = g.title;
		resumeUi.slot = slot;
		resumeUi.saved = saved;
		return;
	}
	launch(g, selectDisk, -1);
}

void resumeDialog(ImDrawList *dl, const Input& given)
{
	const auto start = [](int stateSlot) {
		resumeUi.open = false;
		for (Game& g : games)
			if (g.media.path == resumeUi.path)
			{
				ps5::diag::mark("library: starting %s %s", resumeUi.path.c_str(),
						stateSlot >= 0 ? "where it was left" : "from the beginning");
				launch(g, false, stateSlot);
				return;
			}
	};
	if (given.accept)
	{
		start(resumeUi.slot);
		return;
	}
	if (given.square)
	{
		start(-1);
		return;
	}
	if (given.back)
	{
		resumeUi.open = false;
		return;
	}
	char when[64] = "";
	struct tm local;
	if (localtime_r(&resumeUi.saved, &local) != nullptr)
		strftime(when, sizeof(when), "Saved %d %B %Y at %H:%M", &local);
	const float w = 880, h = 300, pad = 52;
	const ImVec2 at = dialogPanel(dl, w, h);
	text(dl, bold(), 38, at.x + pad, at.y + pad - 6, col::text, "Where you left off");
	text(dl, regular(), 23, at.x + pad, at.y + pad + 50, col::dim, (resumeUi.title + "  \xC2\xB7  " + when).c_str());
	float x = at.x + pad;
	const float y = at.y + h - pad - 60 + 8;
	x += dialogButton(dl, x, y, Glyph::Cross, "Go on from there", true) + 20;
	x += dialogButton(dl, x, y, Glyph::Square, "Start from the beginning", false) + 20;
	dialogButton(dl, x, y, Glyph::Circle, "Back", false);
}

} // namespace

// ---- another cover for a game (ps5_covers.cpp)
//
// The collection's three pictures of the game side by side, as the library
// would crop them, with the cover PSFlyCast finds by itself and, when there is
// one, the user's own picture. The one chosen is the game's cover from then on.

namespace
{

struct CoverUi
{
	bool open = false;
	std::string title;
	std::string base;					// the game's file name without its extension
	std::vector<std::string> bases;		// its own, and those of its set's other discs: they take the same cover
	std::string ownArt;					// the picture the game brings itself (its disc's, the scraper's)
	std::string cannot;					// why nothing is downloaded, when nothing is
	int focus = -1;						// -1: the cover the game has now, until another is moved to
	// What the files say, asked again when a download ends or a cover changes:
	// which the cover is, the user's own picture, and the cover PSFlyCast put
	// there by itself.
	int current = ps5::covers::Automatic;
	std::string own;
	std::string found;
	unsigned stamp = 0;
	std::string note;					// a choice that could not be made
} coverUi;

// A cover's file has changed: its picture is loaded again, and nothing that
// is drawn keeps the old one.
void forgetPicture(const std::string& file)
{
	ps5::pictures::forget(file);
	coverFiles.listedAt = -100;		// listed again at once
	ambient = Ambient{};
}

void openCover(Game& g)
{
	coverUi = CoverUi{};
	coverUi.open = true;
	coverUi.title = g.title;
	coverUi.base = get_file_basename(g.media.fileName);
	coverUi.bases.push_back(coverUi.base);
	const auto set = setsGrouped && !g.set.empty() ? discSets.find(g.set) : discSets.end();
	if (set != discSets.end())
		for (size_t i : set->second)
			if (&games[i] != &g)
				coverUi.bases.push_back(get_file_basename(games[i].media.fileName));
	coverUi.ownArt = g.art.boxartPath;
	if (!collectionCovers(g) || coverUi.base.empty())
		coverUi.cannot = "The collection's pictures are of Dreamcast discs: there is none to download for this game";
	else if (!ps5::options().covers)
		coverUi.cannot = "Downloads are off: Fetch Box Art in Settings > Games and Saves";
	else
		ps5::covers::fetchAlternatives(coverUi.base);
}

void coverDialog(ImDrawList *dl, const Input& given)
{
	using ps5::covers::Alternatives;
	CoverUi& ui = coverUi;
	const Alternatives found = ps5::covers::alternatives(ui.base);
	unsigned stamp = ps5::covers::generation();
	for (int i = 0; i < ps5::covers::PictureCount; i++)
		stamp = stamp * 8 + (unsigned)found.state[i] + 1;
	if (stamp != ui.stamp)
	{
		ui.stamp = stamp;
		ui.current = ps5::covers::current(ui.base);
		ui.own = ps5::covers::ownFile(ui.base);
		const std::string inPlace = ps5::folders::coversPrefix() + ui.base + ".png";
		ui.found = ui.current == ps5::covers::Automatic && file_exists(inPlace) ? inPlace : "";
	}
	// A picture in the covers folder that nothing is noted about is the
	// user's - unless an earlier build downloaded it, which kept no notes. The
	// box art tells (ps5_covers.cpp compares the two): until it is here, the
	// dialog does not say whose the cover is.
	const bool unsure = ui.current == ps5::covers::Own && found.state[ps5::covers::Boxart] == Alternatives::Waiting
			&& ui.own.rfind(ps5::rootDir + "covers/.yours/", 0) != 0;

	// The choices, left to right. state is Found for one that can be made.
	struct Tile { int choice; const char *name; std::string file; Alternatives::State state; };
	std::vector<Tile> tiles;
	// Automatic: the cover PSFlyCast put there itself, else the box art a
	// download brings, else what the game brings itself.
	const bool boxart = ui.cannot.empty() && found.state[ps5::covers::Boxart] == Alternatives::Found;
	tiles.push_back({ ps5::covers::Automatic, coverChoiceName(ps5::covers::Automatic),
			!ui.found.empty() ? ui.found : boxart ? found.file[ps5::covers::Boxart] : ui.ownArt, Alternatives::Found });
	for (int i = 0; i < ps5::covers::PictureCount; i++)
		tiles.push_back({ i, coverChoiceName(i), found.state[i] == Alternatives::Found ? found.file[i] : "", found.state[i] });
	if (!ui.own.empty() && !unsure)
		tiles.push_back({ ps5::covers::Own, coverChoiceName(ps5::covers::Own), ui.own, Alternatives::Found });
	const int n = (int)tiles.size();
	// The focus starts on the cover the game has.
	int focus = std::clamp(ui.focus, 0, n - 1);
	if (ui.focus < 0)
		for (int i = 0; i < n && !unsure; i++)
			if (tiles[i].choice == ui.current)
				focus = i;
	if (given.left && focus > 0)
		ui.focus = --focus;
	if (given.right && focus < n - 1)
		ui.focus = ++focus;
	const Tile& chosen = tiles[focus];
	if (given.accept && chosen.state != Alternatives::Found)
		ps5::sound::cue(ps5::sound::Cue::Refuse);
	else if (given.accept && chosen.choice == ui.current && !unsure)
		// The cover it has: nothing changes.
		ui.open = false;
	else if (given.accept)
	{
		bool done = true;
		for (const std::string& base : ui.bases)
		{
			// A disc of the set with no picture of the user's keeps the cover it has.
			if (chosen.choice == ps5::covers::Own && ps5::covers::ownFile(base).empty())
				continue;
			done = ps5::covers::choose(base, chosen.choice, ui.base) && done;
			for (const char *extension : { ".png", ".jpg", ".jpeg" })
				forgetPicture(ps5::folders::coversPrefix() + base + extension);
		}
		if (done)
			ui.open = false;
		else
		{
			ui.note = "The cover could not be written to the covers folder";
			ps5::sound::cue(ps5::sound::Cue::Refuse);
		}
	}
	else if (given.back)
		ui.open = false;
	bool waiting = false, nothing = true, failed = false;
	for (int i = 0; i < ps5::covers::PictureCount; i++)
	{
		waiting = waiting || found.state[i] == Alternatives::Waiting;
		nothing = nothing && found.state[i] == Alternatives::Missing;
		failed = failed || found.state[i] == Alternatives::Failed;
	}
	// What could not be downloaded is asked for again.
	if (given.square && failed && !waiting)
		ps5::covers::fetchAlternatives(ui.base);

	// As wide as its longest line needs, and wider for a fifth picture: the
	// pictures share the width.
	const float pad = 52, gap = 24;
	const float w = n > 4 ? 1200 : 1040, inner = w - 2 * pad;
	const float tile = (inner - (n - 1) * gap) / n, h = 420 + tile;
	const ImVec2 at = dialogPanel(dl, w, h);
	text(dl, bold(), 38, at.x + pad, at.y + pad - 6, col::text, "Change cover");
	const std::string whose = ui.title + (ui.bases.size() > 1 ? "  \xc2\xb7  every disc of it" : "");
	text(dl, regular(), 23, at.x + pad, at.y + pad + 50, col::dim, fit(regular(), 23, whose, inner).c_str());
	const float ty = at.y + pad + 104;
	for (int i = 0; i < n; i++)
	{
		const Tile& t = tiles[i];
		const float tx = at.x + pad + i * (tile + gap);
		const bool on = i == focus;
		if (on)
			glow(dl, tx, ty, tile, tile, 14, alpha(col::accent, 0.9f), 18);
		rect(dl, tx, ty, tile, tile, col::card, 14);
		ImTextureID id = ImTextureID();
		if (!t.file.empty())
		{
			ImguiFileTexture picture(t.file);
			id = picture.getId();
		}
		const float cx = tx + tile / 2, cy = ty + tile / 2;
		if (id != ImTextureID())
			imageFill(dl, id, tx, ty, tile, tile, 14);
		else if (t.state == Alternatives::Waiting)
		{
			// An arc going round while it is downloaded.
			const float turn = (float)timeNow * 3.2f;
			dl->PathClear();
			dl->PathArcTo(V(cx, cy), 34 * S, turn, turn + IM_PI * 0.7f, 24);
			dl->PathStroke(col::accent, 0, 6 * S);
		}
		else
		{
			const bool failed = t.state == Alternatives::Failed;
			const char *icon = t.choice == ps5::covers::Automatic ? ICON_FA_WAND_MAGIC_SPARKLES
					: failed ? ICON_FA_TRIANGLE_EXCLAMATION : ICON_FA_IMAGE;
			const ImVec2 is = textSize(regular(), 54, icon);
			text(dl, regular(), 54, cx - is.x / 2, cy - is.y / 2, failed ? alpha(col::warm, 0.8f) : col::faint, icon);
		}
		if (on)
			outline(dl, tx - 4, ty - 4, tile + 8, tile + 8, col::text, 17, 4);
		const ImVec2 ns = textSize(bold(), 24, t.name);
		text(dl, bold(), 24, tx + (tile - ns.x) / 2, ty + tile + 16, on ? col::text : col::dim, t.name);
		// Under its name: that it is the cover now, or why it cannot be chosen.
		std::string under;
		ImU32 colour = col::faint;
		if (t.choice == ui.current && !unsure)
		{
			under = ICON_FA_CIRCLE_CHECK "  The cover now";
			colour = col::good;
		}
		else if (t.state == Alternatives::Waiting)
			under = "Downloading";
		else if (t.state == Alternatives::Missing)
			under = "None found";
		else if (t.state == Alternatives::Failed)
			under = "Not downloaded";
		else if (t.state == Alternatives::None)
			under = "Not available";
		const ImVec2 us = textSize(regular(), 20, under.c_str());
		text(dl, regular(), 20, tx + (tile - us.x) / 2, ty + tile + 52, colour, under.c_str());
	}
	// One line: what went wrong, what is going on, or what the focused choice is.
	std::string line;
	bool bad = false;
	if (!ui.note.empty() || !found.error.empty())
	{
		line = !ui.note.empty() ? ui.note : found.error;
		bad = true;
	}
	else if (waiting)
		line = "Downloading from the covers' collection";
	else if (!ui.cannot.empty())
		line = ui.cannot;
	else if (nothing)
		line = "The covers' collection has no picture under this game's file name";
	else if (chosen.choice == ps5::covers::Automatic)
		line = "The cover PSFlyCast finds by itself: the downloaded box art, or the picture the game brings";
	else if (chosen.choice == ps5::covers::Own)
		line = "Your own picture, from the covers folder. It is kept whatever is chosen here";
	else
		line = "From the covers' collection, under this game's file name";
	text(dl, regular(), 22, at.x + pad, ty + tile + 100, bad ? col::warm : col::faint, fit(regular(), 22, line, inner).c_str());
	float bx = at.x + pad;
	const float by = at.y + h - pad - 60 + 8;
	bx += dialogButton(dl, bx, by, Glyph::Cross, "Use this cover", chosen.state == Alternatives::Found) + 20;
	bx += dialogButton(dl, bx, by, Glyph::Circle, "Cancel", false) + 20;
	bx += dialogButton(dl, bx, by, Glyph::DPadLR, "Choose", false) + 20;
	if (failed && !waiting)
		dialogButton(dl, bx, by, Glyph::Square, "Try again", false);
}

} // namespace

// ---- updating (ps5_update.cpp)

struct UpdateUi
{
	bool open = false;
	bool news = false;		// "What's new": the notes of the version just installed
	// Settings > System > What's new: the versions' notes from the README in the title's folder,
	// with no network.
	bool readme = false;
	ps5::news::News readmeNews;
	// The notes' scroll: where it is, and where it is going.
	float scroll = 0, target = 0;
	// Triangle, "Go back to ...": asked first (ps5::update::goBack()).
	bool confirmBack = false;
} updateUi;

// Settings > System > What's new: what the last versions added, changed and fixed, from the
// README the title's folder carries (the same notes as the releases' pages).
void openWhatsNew()
{
	std::string text;
	if (FILE *f = fopen((ps5::rootDir + "README.md").c_str(), "r"))
	{
		char buffer[16384];
		size_t n;
		while ((n = fread(buffer, 1, sizeof(buffer), f)) > 0)
			text.append(buffer, n);
		fclose(f);
	}
	updateUi.readmeNews = ps5::news::fromReadme(text, 8);
	updateUi.readme = true;
	updateUi.open = true;
	updateUi.scroll = updateUi.target = 0;
}

// What's new, in a box: each version, its Added, Changed and Fixed, each item's words in bold and
// what it says under them. Up and down scroll it (faster when held), L1 and R1 a page.
void drawNews(ImDrawList *dl, const Input& given, const ps5::news::News& news, float x, float y, float w, float h)
{
	using ps5::news::Line;
	const ImU32 sectionColour[4] = { col::dim, col::good, col::accent, col::warm };
	const float inner = w - 64;
	// Heights first, so that the box knows how far it scrolls.
	std::vector<float> heights(news.lines.size());
	float total = 0;
	for (size_t i = 0; i < news.lines.size(); i++)
	{
		const Line& line = news.lines[i];
		float lh = 0;
		switch (line.kind)
		{
		case Line::Version: lh = (i == 0 ? 0 : 34) + 52; break;
		case Line::Section: lh = 44; break;
		case Line::Item:
			lh = (line.head.empty() ? 0 : textSize(bold(), 23, line.head.c_str(), inner - 30).y + 4)
					+ (line.text.empty() ? 0 : textSize(regular(), 21, line.text.c_str(), inner - 30).y) + 16;
			break;
		case Line::Note: lh = textSize(regular(), 20, line.text.c_str(), inner).y + 16; break;
		}
		heights[i] = lh;
		total += lh;
	}
	const float most = std::max(0.f, total - h + 24);
	const float step = 64.f * (1 + std::min(given.repeats / 6, 4));
	if (given.down) updateUi.target += step;
	if (given.up) updateUi.target -= step;
	if (given.r1) updateUi.target += h * 0.85f;
	if (given.l1) updateUi.target -= h * 0.85f;
	updateUi.target = std::clamp(updateUi.target, 0.f, most);
	updateUi.scroll = std::clamp(approach(updateUi.scroll, updateUi.target, 18), 0.f, most);

	rect(dl, x, y, w, h, col::rgba(0, 0, 0, 60), 18);
	dl->PushClipRect(V(x, y + 4), V(x + w, y + h - 4), true);
	float cy = y + 22 - updateUi.scroll;
	const float tx = x + 28;
	if (news.lines.empty())
		text(dl, regular(), 22, tx, cy, col::dim, "No notes were found for these versions.", inner);
	for (size_t i = 0; i < news.lines.size(); i++)
	{
		const Line& line = news.lines[i];
		const float lh = heights[i];
		if (cy + lh >= y && cy <= y + h)
			switch (line.kind)
			{
			case Line::Version:
			{
				float ly = cy;
				if (i != 0)
				{
					rect(dl, tx, cy + 12, inner, 1.5f, col::line);
					ly += 34;
				}
				const std::string name = line.head.rfind("v", 0) == 0 || line.head.rfind("Next", 0) == 0 ? line.head : "v" + line.head;
				text(dl, bold(), 32, tx, ly, col::text, name.c_str());
				if (!line.text.empty())
				{
					const ImVec2 ns = textSize(bold(), 32, name.c_str());
					text(dl, regular(), 21, tx + ns.x + 18, ly + 10, col::faint, line.text.c_str());
				}
				break;
			}
			case Line::Section:
			{
				const ImU32 c = sectionColour[std::clamp(line.section, 0, 3)];
				rect(dl, tx, cy + 12, 6, 22, c, 3);
				std::string caps = line.head;
				for (char& ch : caps)
					ch = (char)toupper((unsigned char)ch);
				text(dl, bold(), 19, tx + 18, cy + 12, c, caps.c_str());
				break;
			}
			case Line::Item:
			{
				const ImU32 c = sectionColour[std::clamp(line.section, 0, 3)];
				dl->AddCircleFilled(V(tx + 8, cy + 15), 5 * S, c);
				float iy = cy;
				if (!line.head.empty())
					iy += text(dl, bold(), 23, tx + 30, iy, col::text, line.head.c_str(), inner - 30).y + 4;
				if (!line.text.empty())
					text(dl, regular(), 21, tx + 30, iy, col::dim, line.text.c_str(), inner - 30);
				break;
			}
			case Line::Note:
				text(dl, regular(), 20, tx, cy + 2, col::faint, line.text.c_str(), inner);
				break;
			}
		cy += lh;
	}
	dl->PopClipRect();
	// Where it is, when it scrolls.
	if (most > 0)
	{
		const float bar = std::max(40.f, (h - 24) * h / (total + 24));
		const float at = y + 12 + (h - 24 - bar) * (updateUi.scroll / most);
		rect(dl, x + w - 12, y + 12, 4, h - 24, col::rgba(255, 255, 255, 20), 2);
		rect(dl, x + w - 12, at, 4, bar, col::accent, 2);
	}
}

// Opens the dialog; asked for by hand, it also asks GitHub again unless an
// update is on its way.
void openUpdate(bool ask)
{
	using ps5::update::Phase;
	updateUi.open = true;
	updateUi.scroll = updateUi.target = 0;
	updateUi.confirmBack = false;
	const Phase phase = ps5::update::status().phase;
	if (ask && (phase == Phase::Idle || phase == Phase::UpToDate || phase == Phase::Available || phase == Phase::Failed))
		ps5::update::check();
}

std::string megabytes(uint64_t bytes)
{
	char amount[32];
	snprintf(amount, sizeof(amount), "%.1f MB", bytes / 1048576.0);
	return amount;
}

// ---- Settings > Video > Adjust HDR brightness (ps5_hdr.h; OGBox's test screen, OGBox by Press5elect)
//
// First the highlights: a square at PQ's top (the TV's brightest) with an X in it at the chosen
// peak, raised until the X can no longer be seen: that is the TV's peak. Then the white level: the
// menus and a grey scale at it, chosen as it looks right. The patterns are drawn by the HDR pass,
// over everything; the words are in a panel below them.
struct HdrCalUi
{
	bool open = false;
	int step = 1;
	int peak = 1000, white = 203;
} hdrCal;

const std::vector<int>& hdrPeaks()
{
	static const std::vector<int> peaks = { 400, 500, 600, 700, 800, 900, 1000, 1250, 1500, 2000, 2500, 3000, 4000 };
	return peaks;
}

const std::vector<int>& hdrWhites()
{
	static const std::vector<int> whites = [] {
		std::vector<int> w;
		for (int n = 80; n <= 400; n += 10)
		{
			if (n == 210)
				w.push_back(203);
			w.push_back(n);
		}
		return w;
	}();
	return whites;
}

int stepIn(const std::vector<int>& list, int now, int by)
{
	size_t at = 0;
	for (size_t i = 0; i < list.size(); i++)
		if (list[i] <= now)
			at = i;
	return list[std::clamp((int)at + by, 0, (int)list.size() - 1)];
}

void openHdrCalibration()
{
	hdrCal = HdrCalUi{};
	hdrCal.open = true;
	hdrCal.peak = ps5::hdr::Peak > 0 ? (int)ps5::hdr::Peak : 1000;
	hdrCal.white = ps5::hdr::White;
}

void hdrDialog(ImDrawList *dl, const Input& given)
{
	HdrCalUi& ui = hdrCal;
	const int by = given.left ? -1 : given.right ? 1 : 0;
	if (ui.step == 1)
	{
		if (by != 0)
			ui.peak = stepIn(hdrPeaks(), ui.peak, by);
		if (given.accept)
			ui.step = 2;
	}
	else
	{
		if (by != 0)
			ui.white = stepIn(hdrWhites(), ui.white, by);
		if (given.accept)
		{
			ps5::hdr::Peak.set(ui.peak);
			ps5::hdr::White.set(ui.white);
			SaveSettings();
			ui.open = false;
			ps5::diag::mark("hdr: adjusted: highlights %d nits, white %d nits", ui.peak, ui.white);
		}
	}
	if (given.back)
		ui.open = false;
	if (!ui.open)
	{
		ps5::hdr::setCalibration(0, 0);
		return;
	}
	ps5::hdr::setCalibration(ui.step, ui.step == 1 ? ui.peak : ui.white);

	const float w = 1240, h = 210, x = (W - w) / 2, y = H - h - 120;
	rect(dl, x, y, w, h, col::rgba(0, 0, 0, 220), 18);
	const std::string title = ui.step == 1 ? "HDR highlights: " + std::to_string(ui.peak) + " nits"
			: "HDR white level: " + std::to_string(ui.white) + " nits";
	const char *what = ui.step == 1
			? "Raise it with Right until the X in the square can no longer be seen, then go one step back: that is your TV's brightest."
			: "The menus and the grey scale are at the white level. Choose what looks as bright as you like the menus and the picture's whites.";
	text(dl, bold(), 30, x + 36, y + 28, col::text, title.c_str());
	text(dl, regular(), 22, x + 36, y + 80, col::dim, what, w - 72);
	if (ps5::hdr::status() != "On")
		text(dl, regular(), 22, x + 36, y + 150, col::warm, ("HDR is not on: " + ps5::hdr::status()).c_str());
	hintBar(dl, { { Glyph::DPadLR, "Change" }, { Glyph::Cross, ui.step == 1 ? "Next" : "Done" }, { Glyph::Circle, "Cancel" } });
}

void updateDialog(ImDrawList *dl, const Input& given)
{
	using ps5::update::Phase;
	const ps5::update::Status now = ps5::update::status();
	enum Tone { Dim, Plain, Good };
	struct Line { std::string words; Tone tone; };
	struct Button { Glyph glyph; std::string label; bool primary; };
	std::string title, sub;
	std::vector<Line> lines;
	std::vector<Button> buttons;
	float bar = -1;		// none; -2 a light going along it; else the part done
	const std::string mine = ps5::update::thisBuild();
	// What's new, in the large box under the title (the offer, what an update brought, and
	// Settings > System > What's new); the lines are then a footnote under it.
	const ps5::news::News *newsShown = nullptr;

	// The version kept from before the last update (ps5_update.cpp, after PSSwanStation's):
	// Triangle where nothing is under way, asked first.
	const bool canGoBack = !now.previous.empty() && !updateUi.readme && !updateUi.news
			&& (now.phase == Phase::UpToDate || now.phase == Phase::Available || now.phase == Phase::Failed);
	if (updateUi.confirmBack && !canGoBack)
		updateUi.confirmBack = false;
	if (updateUi.confirmBack)
	{
		title = "Go back to " + now.previous + "?";
		sub = "PSFlyCast puts back " + now.previous + ", the version it was before the last update (kept in its folder, "
				+ megabytes(now.previousBytes) + "). It starts the next time you open PSFlyCast";
		lines.push_back({ "Its files are checked against the checksums they were kept with first", Plain });
		lines.push_back({ "Your games, saves, settings and covers are kept", Dim });
		if (ps5::update::isRelease())
			lines.push_back({ ps5::update::thisVersion() + " is not offered at the start again; Check for updates still offers it", Dim });
		buttons = { { Glyph::Cross, "Go back", true }, { Glyph::Circle, "Cancel", false } };
		if (given.accept)
		{
			updateUi.confirmBack = false;
			ps5::update::goBack();
		}
		else if (given.back)
			updateUi.confirmBack = false;
	}
	else if (updateUi.readme)
	{
		title = "What's new";
		const std::string summary = ps5::news::summary(updateUi.readmeNews);
		sub = "This is " + mine + (summary.empty() ? "" : "   \xc2\xb7   " + summary);
		newsShown = &updateUi.readmeNews;
		lines.push_back({ "From the README in the title's folder; MANUAL.md there has everything", Dim });
		buttons = { { Glyph::Circle, "Close", true }, { Glyph::Square, "Check for updates", false } };
		if (given.back || given.accept)
		{
			updateUi.readme = false;
			updateUi.open = false;
		}
		else if (given.square)
		{
			updateUi.readme = false;
			updateUi.scroll = updateUi.target = 0;
			openUpdate(true);
		}
	}
	else
	switch (now.phase)
	{
	case Phase::Idle:
	case Phase::Checking:
		title = "Looking for a new version";
		sub = "Asking the project's GitHub page";
		bar = -2;
		buttons = { { Glyph::Circle, "Close", false } };
		if (given.back)
			updateUi.open = false;
		break;

	case Phase::UpToDate:
		if (updateUi.news)
		{
			title = "What's new in " + now.latest;
			sub = "PSFlyCast was updated: you have " + mine;
			if (!now.news.empty())
				newsShown = &now.news;
			else
				for (const std::string& note : now.notes)
					lines.push_back({ note, Plain });
			lines.push_back({ "The manual has all of it, in the title's folder (MANUAL.md)", Dim });
			buttons = { { Glyph::Cross, "Close", true } };
			if (given.accept || given.back)
			{
				updateUi.news = false;
				updateUi.open = false;
			}
			break;
		}
		title = "PSFlyCast is up to date";
		if (ps5::update::isRelease())
			sub = "You have " + mine + ", the newest release";
		else
		{
			sub = "The newest release is " + now.latest + ". This is " + mine + ", which is newer";
			lines.push_back({ "Installing " + now.latest + " would put the release in this test build's place", Dim });
		}
		buttons = { { Glyph::Circle, "Close", true }, { Glyph::Square, ps5::update::isRelease() ? "Install " + now.latest + " again" : "Install " + now.latest + " anyway", false } };
		if (given.back)
			updateUi.open = false;
		else if (given.square)
			ps5::update::install();
		break;

	case Phase::Available:
		title = "PSFlyCast " + now.latest + " is out";
		sub = "You have " + mine + (now.size != 0 ? "   \xc2\xb7   " + megabytes(now.size) + " to download" : "");
		if (!now.news.empty())
		{
			newsShown = &now.news;
			sub += "   \xc2\xb7   " + ps5::news::summary(now.news);
		}
		else
			for (const std::string& note : now.notes)
				lines.push_back({ note, Plain });
		lines.push_back({ "Your games, saves, settings and covers are kept", Dim });
		lines.push_back({ "The new version starts the next time you open PSFlyCast", Dim });
		buttons = { { Glyph::Cross, "Update now", true }, { Glyph::Circle, "Later", false },
				{ Glyph::Square, "Skip this version", false } };
		if (given.accept)
			ps5::update::install();
		else if (given.back)
			updateUi.open = false;
		else if (given.square)
		{
			ps5::update::skip();
			updateUi.open = false;
		}
		break;

	case Phase::Downloading:
	case Phase::Verifying:
	case Phase::Unpacking:
	case Phase::Swapping:
	{
		if (now.back)
		{
			title = "Going back to " + now.latest;
			sub = now.phase == Phase::Verifying ? "Checking the kept files" : "Putting the files in place";
			bar = -2;
			lines.push_back({ "Check each kept file against its checksum", now.phase == Phase::Verifying ? Plain : Good });
			lines.push_back({ "Swap the files in; this version is kept until the one gone back to has started once",
					now.phase == Phase::Verifying ? Dim : Plain });
			break;
		}
		title = "Updating to " + now.latest;
		const int step = now.phase == Phase::Downloading ? 1 : now.phase == Phase::Verifying ? 2
				: now.phase == Phase::Unpacking ? 2 : 3;
		if (now.phase == Phase::Downloading)
		{
			sub = "Downloading   \xc2\xb7   " + megabytes(now.done) + (now.size != 0 ? " of " + megabytes(now.size) : "");
			bar = now.size != 0 ? std::clamp((float)((double)now.done / (double)now.size), 0.f, 1.f) : -2;
		}
		else
		{
			sub = now.phase == Phase::Verifying ? "Checking the download" : now.phase == Phase::Unpacking ? "Unpacking"
					: "Putting the files in place";
			bar = -2;
		}
		const char *steps[] = { "Found the release and its checksum", "Downloading the ZIP",
				"Check it against the checksum, then unpack it",
				"Swap the files in; this version is kept until the new one has started once" };
		for (int i = 0; i < 4; i++)
			lines.push_back({ steps[i], i < step ? Good : i == step ? Plain : Dim });
		if (now.phase == Phase::Downloading || now.phase == Phase::Unpacking)
		{
			buttons = { { Glyph::Circle, "Cancel", false } };
			if (given.back)
				ps5::update::cancel();
		}
		break;
	}

	case Phase::Installed:
		title = "PSFlyCast " + now.latest + (now.back ? " is back in place" : " is installed");
		sub = "It starts when PSFlyCast is next started";
		lines.push_back({ now.back ? "Restarting closes PSFlyCast and opens it again, as " + now.latest
				: "Restarting closes PSFlyCast and opens it again, as the new version", Plain });
		lines.push_back({ "If the console only closes it, open it again from the home screen", Dim });
		lines.push_back({ "This version's files are kept in the update folder until the new one has started once", Dim });
		buttons = { { Glyph::Cross, "Restart PSFlyCast now", true }, { Glyph::Circle, "Later", false } };
		if (given.accept)
		{
			ps5::restartOnExit = true;
			dc_exit();
		}
		else if (given.back)
			updateUi.open = false;
		break;

	case Phase::Failed:
		title = now.back ? "Going back did not go through" : "The update did not go through";
		sub = now.error;
		lines.push_back({ now.restored ? "Nothing of the title was changed" : "Copy the release's ZIP over the title's folder to repair it",
				now.restored ? Dim : Plain });
		lines.push_back({ "Every step is in flycast-boot.log (Settings > System > Logs says where, or whether)", Dim });
		buttons = { { Glyph::Circle, "Close", true }, { Glyph::Square, "Try again", false } };
		if (given.back)
			updateUi.open = false;
		else if (given.square)
			ps5::update::check();
		break;
	}

	if (canGoBack && !updateUi.confirmBack)
	{
		buttons.push_back({ Glyph::Triangle, "Go back to " + now.previous, false });
		if (given.triangle)
			updateUi.confirmBack = true;
	}

	// With the notes: wide and as high as the screen lets it be, the notes in a box that scrolls.
	float w = newsShown != nullptr ? std::min(W - 160, 1500.f) : 940;
	const float pad = 52;
	{
		// Wide enough for its buttons (a fourth, Go back, may not fit in the narrow one).
		float row = 0;
		for (const Button& button : buttons)
			row += 20 + glyphWidth(button.glyph) + 14 + textSize(bold(), 24, button.label.c_str()).x + 30 + 20;
		w = std::max(w, std::min(W - 160, row - 20 + 2 * pad));
	}
	const float inner = w - 2 * pad;
	const float subH = sub.empty() ? 0 : textSize(regular(), 23, sub.c_str(), inner).y + 14;
	const float fixedH = pad + 50 + subH + (bar != -1 ? 46 : 0) + (lines.empty() ? 0 : 18 + lines.size() * 42)
			+ (buttons.empty() ? 0 : 30 + 60) + pad - 8;
	const float newsH = newsShown != nullptr ? std::max(200.f, std::min(H - 140, 960.f) - fixedH - 24) : 0;
	const float h = fixedH + (newsShown != nullptr ? newsH + 24 : 0);
	const ImVec2 at = dialogPanel(dl, w, h);
	float y = at.y + pad;
	text(dl, bold(), 38, at.x + pad, y - 6, col::text, fit(bold(), 38, title, inner).c_str());
	y += 50;
	if (!sub.empty())
	{
		text(dl, regular(), 23, at.x + pad, y, col::dim, sub.c_str(), inner);
		y += subH;
	}
	if (newsShown != nullptr)
	{
		y += 12;
		drawNews(dl, given, *newsShown, at.x + pad, y, inner, newsH);
		y += newsH + 12;
	}
	if (bar != -1)
	{
		y += 14;
		rect(dl, at.x + pad, y, inner, 12, col::rgba(255, 255, 255, 30), 6);
		if (bar >= 0)
			rect(dl, at.x + pad, y, std::max(12.f, inner * bar), 12, col::accent, 6);
		else
		{
			const float span = inner * 0.22f;
			const float lightAt = (float)std::fmod(timeNow * 0.7, 1.0) * (inner + span) - span;
			const float from = std::max(0.f, lightAt), to = std::min(inner, lightAt + span);
			if (to > from)
				rect(dl, at.x + pad + from, y, to - from, 12, alpha(col::accent, 0.85f), 6);
		}
		y += 32;
	}
	if (!lines.empty())
	{
		y += 18;
		for (const Line& line : lines)
		{
			const ImU32 colour = line.tone == Good ? col::good : line.tone == Plain ? col::text : col::dim;
			dl->AddCircleFilled(V(at.x + pad + 8, y + 15), 5 * S, line.tone == Dim ? col::faint : col::accent);
			text(dl, regular(), newsShown != nullptr ? 20 : 23, at.x + pad + 30, y + (newsShown != nullptr ? 3 : 0), colour,
					fit(regular(), newsShown != nullptr ? 20 : 23, line.words, inner - 30).c_str());
			y += 42;
		}
	}
	if (!buttons.empty())
	{
		y += 30;
		float x = at.x + pad;
		for (const Button& button : buttons)
			x += dialogButton(dl, x, y, button.glyph, button.label.c_str(), button.primary) + 20;
	}
}

// ---- copying a disc from the drive (ps5_disc.cpp)

struct CopyUi
{
	bool open = false;
	int format = 0;			// 0 CDI, 1 CHD
	std::string device, title, id, why;
} copyUi;

void openCopy(const std::string& path)
{
	for (const ps5::disc::Info& d : ps5::disc::list())
		if (d.path == path && d.playable)
		{
			copyUi = CopyUi{};
			copyUi.open = true;
			copyUi.device = d.device;
			copyUi.title = d.title;
			copyUi.id = d.id;
			return;
		}
}

void copyDialog(ImDrawList *dl, const Input& given)
{
	const ps5::disc::CopyStatus now = ps5::disc::copyStatus();
	std::string title = "Copy the disc to the games folder", sub;
	std::vector<std::string> lines;
	struct Button { Glyph glyph; std::string label; bool primary; };
	std::vector<Button> buttons;
	float bar = -1;
	if (now.running)
	{
		title = "Copying " + copyUi.title;
		sub = now.text;
		bar = now.progress;
		char percent[32];
		snprintf(percent, sizeof(percent), "%d%% done", (int)(now.progress * 100));
		lines.push_back(percent);
		lines.push_back("It takes a few minutes. The disc stays in the drive; you can leave this open");
		buttons = { { Glyph::Circle, "Cancel the copy", false } };
		if (given.back)
			ps5::disc::copyCancel();
	}
	else if (now.finished)
	{
		title = now.ok ? "The disc is copied" : "The copy did not go through";
		sub = now.text;
		if (now.ok)
			lines.push_back("It is in the Internal tab now; play it from there, then take the disc out");
		buttons = { { Glyph::Cross, "Close", true } };
		if (given.accept || given.back)
		{
			ps5::disc::copyAcknowledge();
			copyUi.open = false;
			if (now.ok)
			{
				scanner().refresh();
				scannedCount = (size_t)-1;
			}
		}
	}
	else
	{
		sub = copyUi.title + (copyUi.id.empty() ? "" : "   \xc2\xb7   " + copyUi.id);
		lines.push_back(copyUi.format == 0 ? "CDI: keeps the disc's sessions as they are; the size of the disc"
				: "CHD: one file in the form emulators and chdman take; not compressed (chdman can do that)");
		lines.push_back("Left and Right choose the format");
		lines.push_back("A GDI is not offered: Flycast reads those only as a GD-ROM's layout");
		if (!copyUi.why.empty())
			lines.push_back(copyUi.why);
		buttons = { { Glyph::Cross, copyUi.format == 0 ? "Copy as CDI" : "Copy as CHD", true }, { Glyph::Circle, "Not now", false } };
		if (given.left || given.right)
			copyUi.format = 1 - copyUi.format;
		if (given.back)
			copyUi.open = false;
		else if (given.accept)
		{
			std::string why;
			if (!ps5::disc::copyStart(copyUi.device, copyUi.format == 0 ? ps5::disc::CopyFormat::Cdi : ps5::disc::CopyFormat::Chd,
					copyUi.title, copyUi.id, why))
				copyUi.why = why;
		}
	}
	const float w = 940, pad = 52, inner = w - 2 * pad;
	const float subH = sub.empty() ? 0 : textSize(regular(), 23, sub.c_str(), inner).y + 14;
	const float h = pad + 50 + subH + (bar >= 0 ? 46 : 0) + (lines.empty() ? 0 : 18 + lines.size() * 42) + 90 + pad - 8;
	const ImVec2 at = dialogPanel(dl, w, h);
	float y = at.y + pad;
	text(dl, bold(), 38, at.x + pad, y - 6, col::text, fit(bold(), 38, title, inner).c_str());
	y += 50;
	if (!sub.empty())
	{
		text(dl, regular(), 23, at.x + pad, y, col::dim, sub.c_str(), inner);
		y += subH;
	}
	if (bar >= 0)
	{
		y += 14;
		rect(dl, at.x + pad, y, inner, 12, col::rgba(255, 255, 255, 30), 6);
		rect(dl, at.x + pad, y, std::max(12.f, inner * std::clamp(bar, 0.f, 1.f)), 12, col::accent, 6);
		y += 32;
	}
	if (!lines.empty())
	{
		y += 18;
		for (const std::string& line : lines)
		{
			dl->AddCircleFilled(V(at.x + pad + 8, y + 15), 5 * S, col::accent);
			text(dl, regular(), 23, at.x + pad + 30, y, col::text, fit(regular(), 23, line, inner - 30).c_str());
			y += 42;
		}
	}
	y += 30;
	float x = at.x + pad;
	for (const Button& button : buttons)
		x += dialogButton(dl, x, y, button.glyph, button.label.c_str(), button.primary) + 20;
}

// ---- the other player's address, for netplay

struct AddressUi
{
	bool open = false;
	int field = 3;
	int part[5] = { 192, 168, 1, 2, 19713 };	// the address's four numbers, and the port
	std::string note;		// what came of typing it
	bool noteBad = false;
} addressUi;

// A name typed for the address, looked up off this thread: the numbers it
// stands for are what the setting holds (Flycast's netplay takes numbers).
struct AddressLookup
{
	std::mutex lock;
	int state = 0;			// 0 nothing, 1 asking, 2 found, 3 not found
	unsigned serial = 0;	// the lookup whose answer counts
	std::string name;
	int part[4] = {};
	int port = 0;
} addressLookup;

void lookUpAddress(const std::string& host, int port)
{
	unsigned serial;
	{
		std::lock_guard<std::mutex> hold(addressLookup.lock);
		addressLookup.state = 1;
		addressLookup.name = host;
		addressLookup.port = port;
		serial = ++addressLookup.serial;
	}
	std::thread([host, serial] {
		PS5Priority::SetCurrentThread(PS5Priority::Role::Background);
		addrinfo hints{};
		hints.ai_family = AF_INET;
		hints.ai_socktype = SOCK_DGRAM;
		addrinfo *found = nullptr;
		const int rc = getaddrinfo(host.c_str(), nullptr, &hints, &found);
		{
			std::lock_guard<std::mutex> hold(addressLookup.lock);
			if (serial == addressLookup.serial)
			{
				if (rc == 0 && found != nullptr && found->ai_family == AF_INET && found->ai_addr != nullptr)
				{
					const uint8_t *bytes = (const uint8_t *)&((const sockaddr_in *)found->ai_addr)->sin_addr;
					for (int i = 0; i < 4; i++)
						addressLookup.part[i] = bytes[i];
					addressLookup.state = 2;
				}
				else
					addressLookup.state = 3;
			}
		}
		if (found != nullptr)
			freeaddrinfo(found);
	}).detach();
}

// What the keyboard gave for the address: its numbers, or a name, each with
// or without a port after a colon.
void addressTyped(const std::string& given)
{
	std::string host = trimmed(given);
	if (host.empty())
		return;
	{
		// A name still being looked up no longer counts.
		std::lock_guard<std::mutex> hold(addressLookup.lock);
		addressLookup.serial++;
		addressLookup.state = 0;
	}
	int port = addressUi.part[4];
	const size_t colon = host.rfind(':');
	if (colon != std::string::npos && host.find(':') == colon)
	{
		const int asked = atoi(host.c_str() + colon + 1);
		if (asked >= 1 && asked <= 65535)
			port = asked;
		host.resize(colon);
	}
	unsigned a, b, c, d;
	char more;
	if (sscanf(host.c_str(), "%u.%u.%u.%u%c", &a, &b, &c, &d, &more) == 4 && a < 256 && b < 256 && c < 256 && d < 256)
	{
		const unsigned numbers[4] = { a, b, c, d };
		for (int i = 0; i < 4; i++)
			addressUi.part[i] = (int)numbers[i];
		addressUi.part[4] = port;
		addressUi.note = "Typed. Cross saves it";
		addressUi.noteBad = false;
		return;
	}
	if (host.find_first_of(" /") != std::string::npos || host.empty())
	{
		addressUi.note = "\"" + host + "\" is not an address or a name";
		addressUi.noteBad = true;
		return;
	}
	lookUpAddress(host, port);
}

constexpr int NetplayPort = 19713;		// Flycast's (core/network/ggpo.cpp)

void openAddress()
{
	addressUi = AddressUi{};
	addressUi.open = true;
	unsigned a, b, c, d, port = NetplayPort;
	if (sscanf(config::NetworkServer.get().c_str(), "%u.%u.%u.%u:%u", &a, &b, &c, &d, &port) >= 4)
	{
		const unsigned given[5] = { a, b, c, d, port };
		for (int i = 0; i < 5; i++)
			addressUi.part[i] = (int)std::min(given[i], i < 4 ? 255u : 65535u);
	}
	else if (sscanf(ps5::net::localAddress().c_str(), "%u.%u.%u.%u", &a, &b, &c, &d) == 4)
	{
		// Most likely on this console's own network: its numbers to start from.
		addressUi.part[0] = (int)a;
		addressUi.part[1] = (int)b;
		addressUi.part[2] = (int)c;
		addressUi.part[3] = 1;
	}
}

// What the setting holds, as the Settings show it.
std::string otherPlayerText()
{
	return config::NetworkServer.get().empty() ? "Not set" : config::NetworkServer.get();
}

void addressDialog(ImDrawList *dl, const Input& given)
{
	AddressUi& ui = addressUi;
	bool asking;
	{
		std::lock_guard<std::mutex> hold(addressLookup.lock);
		if (addressLookup.state == 2)
		{
			for (int i = 0; i < 4; i++)
				ui.part[i] = addressLookup.part[i];
			ui.part[4] = addressLookup.port;
			ui.note = addressLookup.name + " is this address. Cross saves it";
			ui.noteBad = false;
			addressLookup.state = 0;
		}
		else if (addressLookup.state == 3)
		{
			ui.note = "\"" + addressLookup.name + "\" was not found. Its numbers work without a name";
			ui.noteBad = true;
			addressLookup.state = 0;
		}
		asking = addressLookup.state == 1;
		if (asking)
		{
			ui.note = "Looking up " + addressLookup.name;
			ui.noteBad = false;
		}
	}
	if (given.square)
		openKeyboard(KeyboardAddress, "The other player's address", "192.168.1.20, or a name", "", 80);
	if (given.left && ui.field > 0)
		ui.field--;
	if (given.right && ui.field < 4)
		ui.field++;
	const int step = given.up ? 1 : given.down ? -1 : given.r2 ? 10 : given.l2 ? -10 : given.r1 ? 100 : given.l1 ? -100 : 0;
	if (step != 0)
	{
		int& value = ui.part[ui.field];
		if (ui.field < 4)
			value = ((value + step) % 256 + 256) % 256;		// round and round
		else
			value = std::clamp(value + step, 1, 65535);
		if (!asking)
			ui.note.clear();
	}
	if (given.accept && asking)
		ps5::sound::cue(ps5::sound::Cue::Refuse);
	else if (given.accept)
	{
		char address[48];
		snprintf(address, sizeof(address), "%d.%d.%d.%d", ui.part[0], ui.part[1], ui.part[2], ui.part[3]);
		std::string whole = address;
		if (ui.part[4] != NetplayPort)
			whole += ":" + std::to_string(ui.part[4]);
		config::NetworkServer.set(whole);
		SaveSettings();
		ui.open = false;
	}
	else if (given.triangle)
	{
		config::NetworkServer.set("");
		SaveSettings();
		ui.open = false;
	}
	else if (given.back)
		ui.open = false;

	const float w = 1080, h = 470, pad = 52;
	const ImVec2 at = dialogPanel(dl, w, h);
	text(dl, bold(), 38, at.x + pad, at.y + pad - 6, col::text, "The other player's address");
	if (given.back || given.triangle)
	{
		// Closed: a name still being looked up no longer counts.
		std::lock_guard<std::mutex> hold(addressLookup.lock);
		addressLookup.serial++;
		addressLookup.state = 0;
	}
	const std::string own = ps5::net::localAddress();
	const std::string sub = "Their console or PC on the network. They enter this console's"
			+ (own.empty() ? std::string("") : ": " + own);
	text(dl, regular(), 23, at.x + pad, at.y + pad + 50, col::dim, sub.c_str());

	// Four numbers and the port, the one being changed lit.
	const float boxW = 150, portW = 210, boxH = 108, gap = 34;
	const float total = 4 * boxW + 3 * gap + 56 + portW;
	float x = at.x + (w - total) / 2;
	const float by = at.y + 178;
	for (int i = 0; i < 5; i++)
	{
		const float bw = i < 4 ? boxW : portW;
		const bool on = i == ui.field;
		rect(dl, x, by, bw, boxH, on ? alpha(col::accent, 0.22f) : col::panelHi, 16);
		if (on)
		{
			outline(dl, x, by, bw, boxH, col::accent, 16, 3);
			dl->AddTriangleFilled(V(x + bw / 2, by - 26), V(x + bw / 2 - 13, by - 10), V(x + bw / 2 + 13, by - 10), col::accent);
			dl->AddTriangleFilled(V(x + bw / 2, by + boxH + 26), V(x + bw / 2 - 13, by + boxH + 10),
					V(x + bw / 2 + 13, by + boxH + 10), col::accent);
		}
		const std::string value = std::to_string(ui.part[i]);
		const ImVec2 vs = textSize(bold(), 54, value.c_str());
		text(dl, bold(), 54, x + (bw - vs.x) / 2, by + (boxH - vs.y) / 2, on ? col::text : col::dim, value.c_str());
		x += bw;
		if (i < 4)
		{
			const char *between = i < 3 ? "." : ":";
			const float space = i < 3 ? gap : 56;
			const ImVec2 bs = textSize(bold(), 54, between);
			text(dl, bold(), 54, x + (space - bs.x) / 2, by + (boxH - bs.y) / 2, col::faint, between);
			x += space;
		}
	}
	const std::string field = !ui.note.empty() ? fit(regular(), 22, ui.note, w - 2 * pad)
			: ui.field < 4 ? "Up and down change the number; L2 and R2 by 10, L1 and R1 by 100"
			: "The port: 19713 unless the other player says otherwise";
	const ImVec2 fs = textSize(regular(), 22, field.c_str());
	text(dl, regular(), 22, at.x + (w - fs.x) / 2, by + boxH + 44, ui.note.empty() ? col::faint : ui.noteBad ? col::warm : col::text,
			field.c_str());
	float bx = at.x + pad;
	const float buttonsY = at.y + h - pad - 60 + 8;
	bx += dialogButton(dl, bx, buttonsY, Glyph::Cross, "Save", true) + 20;
	bx += dialogButton(dl, bx, buttonsY, Glyph::Circle, "Cancel", false) + 20;
	bx += dialogButton(dl, bx, buttonsY, Glyph::Square, "Type it", false) + 20;
	dialogButton(dl, bx, buttonsY, Glyph::Triangle, "No address", false);
}

// ---- the memory card manager (ps5_vmu.cpp): Settings > System > Memory cards
#include "bigpicture_cards.inc"

// ---- the pad as a mouse and a keyboard: Settings > Controls > Mouse and keyboard bindings
#include "bigpicture_binds.inc"

// ---- the RetroAchievements account: Settings > Achievements > Account
#include "bigpicture_achievements.inc"

// ------------------------------------------------------------- the splash
//
// The start-up animations. Each start shows one: the one chosen in Settings >
// Interface, or one of the four by chance, never the one shown the last time.
// The start-up sound goes with it (ps5::sound, ps5_audio.cpp): its hit comes
// 2.49 s in, a beat every 0.6 s after it and a pulse four times a beat, and
// every animation has its mark whole on the hit and in the top bar on a beat.
// Any button ends it. With "Less" motion it is the mark and the name, still,
// for a second.
//
// The first, the birds, a little over seven seconds:
//   0.3 s  one line winds in to the middle of the screen and out again, and
//          is whole on the hit;
//   2.49 s the hit: its loops are a disc's grooves, and the app's name comes
//          up under it;
//   3.54 s the line lets its turns out until it is straight, and leaves to the left;
//   3.69 s the letters lift off as birds for the top left, one on each pulse,
//          the first on a beat and the last on a beat;
//   4.89 s on the beat the line comes in again in the top bar and coils up
//          there as the mark;
//   5.49 s on the next beat the first bird lands and the mark starts turning;
//          a bird lands on each pulse and they are the name in the top bar,
//          the last on the beat at 6.69 s;
//   6.4 s  the library comes in under them.
// The other three are in bigpicture_splash.inc.

namespace splashAt
{
// The sound: its hit, its beat, the pulse within a beat, and the beat three
// of the animations land their mark on in the top bar.
constexpr float Hit = 2.49f, Beat = 0.6f, Pulse = Beat / 4, Land = Hit + 6 * Beat;
constexpr float BarHeight = 96;
// The birds: the first leaves, the next ones, and how long one flies (it is
// there twelve pulses after it left).
constexpr float Lift = Hit + 2 * Beat, Gap = Pulse, Flight = 12 * Pulse - 0.12f;
constexpr float Loose = Lift - Pulse;						// the line starts letting its turns out
constexpr float Coil = Hit + 4 * Beat, Spin = Hit + 5 * Beat;	// the mark in the top bar coils up, and starts turning
constexpr float Library = 6.4f, Over = 7.4f;				// the library comes in
constexpr float Still = 1.2f;								// with less motion
constexpr float DiscX = 0, DiscY = 410, DiscRadius = 232;	// the disc: on the screen's middle line
constexpr float NameSize = 126, NameTop = 692;				// the name under it
constexpr float MarkX = 76, MarkY = 48, MarkRadius = 22;	// the top bar's mark and name (topBar)
constexpr float BarSize = 34, BarX = 112, BarTop = 28;
}

// How far t is between two moments, 0 to 1.
float between(float t, float from, float to)
{
	return std::clamp((t - from) / (to - from), 0.f, 1.f);
}

float easeIn(float t)
{
	t = std::clamp(t, 0.f, 1.f);
	return t * t * t;
}

// Slow, fast, slow: more so than easeInOut.
float swell(float t)
{
	t = std::clamp(t, 0.f, 1.f);
	return t < 0.5f ? 4 * t * t * t : 1 - std::pow(-2 * t + 2, 3.f) / 2;
}

#include "bigpicture_splash.inc"

// A bird as a child draws one: two wings from where they meet. flap is how
// far up the wings are, 0 to 1.
void bird(ImDrawList *dl, float x, float y, float size, float flap, float tilt, ImU32 colour)
{
	if ((colour & IM_COL32_A_MASK) == 0)
		return;
	const float tip = -size * (0.10f + 0.50f * flap), bend = -size * (0.55f + 0.25f * flap);
	const float c = std::cos(tilt), s = std::sin(tilt);
	auto at = [&](float px, float py) { return V(x + px * c - py * s, y + px * s + py * c); };
	dl->PathClear();
	dl->PathLineTo(at(-size, tip));
	dl->PathBezierQuadraticCurveTo(at(-size * 0.45f, bend), at(0, 0), 10);
	dl->PathBezierQuadraticCurveTo(at(size * 0.45f, bend), at(size, tip), 10);
	dl->PathStroke(colour, 0, std::max(1.6f, size * 0.17f) * S);
}

// The birds at the moment t, without what is behind them.
void drawSplashBirds(ImDrawList *dl, float t)
{
	using namespace splashAt;
	const float cx = W / 2 + DiscX, cy = DiscY;
	static ImVec2 points[SpiralLine::Count];

	// Light where the disc is.
	const float lit = between(t, 0.2f, 1.4f) * (1 - between(t, Lift, Lift + 1));
	if (lit > 0)
		softDisc(dl, cx, cy, 760, alpha(col::accent, 0.17f * lit), 64);
	// The sound's hit, and the beat after it.
	if (t < Loose)
		splashHit(dl, t, cx, cy, Loose);

	// The line: drawn, whole on the hit, then the disc's grooves, then let out
	// straight, then gone to the left.
	const float sinceHit = t - Hit;
	const float drawn = swell(between(t, 0.3f, Hit));
	const float body = between(sinceHit, 0, 0.3f) * (1 - between(t, Loose - 0.15f, Loose + 0.1f));
	const float loose = swell(between(t, Loose, Loose + 0.8f));
	const float gone = easeIn(between(t, Loose + 0.7f, Coil));
	if (drawn > 0 && gone < 1)
	{
		const float x = cx - gone * 3900;
		const float bump = sinceHit < 0 ? 0 : 0.05f * (sinceHit < 0.04f ? sinceHit / 0.04f : std::exp(-(sinceHit - 0.04f) / 0.13f));
		const float radius = DiscRadius * (1 + bump + 0.012f * splashBeat(t, Loose));
		discBody(dl, x, cy, radius, col::text, col::accent, body);
		const ImVec2 *line = spiralLine().at;
		if (loose > 0)
		{
			uncoil(loose, points);
			line = points;
		}
		// Its own light under it, then the line.
		strokeSpiral(dl, line, x, cy, radius, 0, drawn, alpha(col::accent, 0.10f), 19, false);
		strokeSpiral(dl, line, x, cy, radius, 0, drawn, alpha(col::accent, 0.20f), 12, false);
		strokeSpiral(dl, line, x, cy, radius, 0, drawn, col::text, 7);
	}

	// The mark in the top bar: the line comes in straight, coils up, and turns.
	const float coil = swell(between(t, Coil, Coil + 0.85f));
	if (coil > 0)
	{
		// A picture of the user's own takes the mark's place as the library comes in.
		const float own = customLogo() != ImTextureID() ? between(t, Library, Library + 0.6f) : 0;
		const float angle = markAngle();
		discBody(dl, MarkX, MarkY, MarkRadius, col::text, col::accent, between(t, Spin + 0.05f, Spin + 0.45f) * (1 - own));
		const ImVec2 *line = spiralLine().at;
		if (coil < 1)
		{
			uncoil(1 - coil, points);
			line = points;
		}
		strokeSpiral(dl, line, MarkX, MarkY, MarkRadius, angle, 1, alpha(col::text, between(t, Coil, Coil + 0.2f) * (1 - own)),
				markWidth(MarkRadius));
		if (own > 0)
			spinMark(dl, MarkX, MarkY, MarkRadius, own);
	}

	// The name: letters, then birds, then letters again in the top bar.
	static const char name[] = "PSFlyCast";
	const float ascent = 0.79f;		// of a line's height, to the letters' baseline
	const float left = W / 2 - textSize(bold(), NameSize, name).x / 2;
	for (int i = 0; name[i] != 0; i++)
	{
		const std::string before(name, i), letter(1, name[i]);
		const float start = Lift + i * Gap;
		const float shown = easeOut(between(t, Hit + i * 0.03f, Hit + 0.3f + i * 0.03f));
		const float morph = between(t, start, start + 0.3f);
		const float fly = swell(between(t, start + 0.12f, start + 0.12f + Flight));
		const float land = between(t, start + Flight - 0.05f, start + Flight + 0.25f);
		// The middle of the letter, large and in the top bar.
		const float x0 = left + textSize(bold(), NameSize, before.c_str()).x + textSize(bold(), NameSize, letter.c_str()).x / 2;
		const float barLeft = BarX + textSize(bold(), BarSize, before.c_str()).x;
		const float x1 = barLeft + textSize(bold(), BarSize, letter.c_str()).x / 2;
		if (shown > 0 && morph < 1)
		{
			// It comes up into place; as a bird takes over, it shrinks and rises.
			const float size = std::round(NameSize * (1 - 0.5f * morph));
			const float base = NameTop + NameSize * ascent + (1 - shown) * 26 - morph * 30;
			text(dl, bold(), size, x0 - textSize(bold(), size, letter.c_str()).x / 2, base - size * ascent,
					alpha(col::text, shown * (1 - morph)), letter.c_str());
		}
		if (morph > 0 && land < 1)
		{
			// From the letter, up and over, to its place in the bar.
			const float y0 = NameTop + NameSize * 0.44f, y1 = BarTop + BarSize * 0.56f;
			const float mx = x0 + 90 - i * 14, my = 210 + i * 16, q = 1 - fly;
			const float bx = q * q * x0 + 2 * q * fly * mx + fly * fly * x1;
			const float by = q * q * y0 + 2 * q * fly * my + fly * fly * y1;
			const float vx = 2 * q * (mx - x0) + 2 * fly * (x1 - mx), vy = 2 * q * (my - y0) + 2 * fly * (y1 - my);
			const float tilt = std::clamp(std::atan2(vy, std::fabs(vx) + 1) * 0.5f, -0.5f, 0.5f) * (vx < 0 ? -1.f : 1.f);
			const float flap = 0.5f + 0.5f * std::sin(t * 15 + i * 1.7f);
			bird(dl, bx, by + std::sin(t * 5 + i) * 7 * std::sin(fly * IM_PI), 34 + (11 - 34) * fly * fly, flap, tilt,
					alpha(col::text, morph * (1 - land)));
		}
		if (land > 0)
			text(dl, bold(), BarSize, barLeft, BarTop, alpha(col::text, land), letter.c_str());
	}
	// The last one is down: the name is whole.
	splashRing(dl, MarkX, MarkY, 27, 70, t - (Lift + 8 * Gap + 12 * Pulse), 0.5f, 0.5f, 2.5f, col::text);
}

// For each animation: when the library begins to be drawn under it, when it
// is over, and when the top bar's mark starts turning.
struct SplashTimes
{
	float library, over, spin;
};
const SplashTimes splashTimes[SplashKinds] = {
	{ splashAt::Library, splashAt::Over, splashAt::Spin },
	{ 5.62f, 6.75f, splashAt::Hit },
	{ 5.85f, 7.0f, splashAt::Land },
	{ splashAt::Hit + 4 * splashAt::Beat, 6.75f, splashAt::Hit },
};
// As Settings > Interface > Start-up animation names its choices (Options::splash).
const char *const splashChoices[] = { "Off", "Random", "Birds", "Spin up", "Comet", "Sound line" };

// The animation shown at the moment t, without what is behind it.
void drawSplash(ImDrawList *dl, float t)
{
	switch (splash.kind)
	{
	case SplashDock: drawSplashDock(dl, t); break;
	case SplashComet: drawSplashComet(dl, t); break;
	case SplashShutter: drawSplashShutter(dl, t); break;
	default: drawSplashBirds(dl, t); break;
	}
}

// What is behind it at the moment t, over the library: the splash's own
// backdrop, which fades, or for the sound line what the shutter still covers.
void splashCover(ImDrawList *fg, float t)
{
	const SplashTimes& times = splashTimes[splash.kind];
	if (splash.kind == SplashShutter)
	{
		fg->PushClipRect(V(0, 0), V(W, shutterEdge(t)), true);
		const Layer cover = beginLayer(fg);
		drawBackdrop(fg);
		endLayer(cover, 1 - easeInOut(between(t, 5.8f, 6.4f)));
		fg->PopClipRect();
		return;
	}
	const float u = between(t, times.library, splash.kind == SplashBirds ? times.over : times.over - 0.15f);
	const Layer cover = beginLayer(fg);
	drawBackdrop(fg);
	endLayer(cover, 1 - (splash.kind == SplashBirds ? easeOut(u) : easeInOut(u)));
}

// Which one this start shows: the one chosen, or one by chance that is not
// the one shown the last time.
int chooseSplash()
{
	const int chosen = ps5::options().splash;
	if (chosen >= 2)
		return std::min(chosen - 2, (int)SplashKinds - 1);
	uint64_t seed = (uint64_t)std::chrono::steady_clock::now().time_since_epoch().count() ^ ((uint64_t)time(nullptr) << 20);
	seed = (seed ^ (seed >> 30)) * 0xbf58476d1ce4e5b9ull;
	seed = (seed ^ (seed >> 27)) * 0x94d049bb133111ebull;
	seed ^= seed >> 31;
	const int last = ps5::options().splashLast;
	int kind = (int)(seed % SplashKinds);
	if (last >= 0 && last < SplashKinds)
		kind = (last + 1 + (int)(seed % (SplashKinds - 1))) % SplashKinds;
	ps5::options().splashLast = kind;
	ps5::saveOptions();
	return kind;
}

// With less motion: the mark and the name, where the animation has them.
void drawSplashStill(ImDrawList *dl)
{
	using namespace splashAt;
	softDisc(dl, W / 2 + DiscX, DiscY, 760, alpha(col::accent, 0.17f), 64);
	spinMark(dl, W / 2 + DiscX, DiscY, DiscRadius);
	static const char name[] = "PSFlyCast";
	text(dl, bold(), NameSize, W / 2 - textSize(bold(), NameSize, name).x / 2, NameTop, col::text, name);
}

// ---- Home: the game played last, what is true now, and the games played lately
//
// Only what PSFlyCast really knows is shown: no card appears without something to say.

// L1 / R1: the next place, round and round (Home, the Library's filters, the disc drive).
void stepPlace(bool forward, bool selectDisk)
{
	const std::vector<int> order = placeOrder(selectDisk);
	const int n = (int)order.size();
	const int now = homeActive && !selectDisk ? HomeId : lib.source;
	const int at = std::max(0, (int)(std::find(order.begin(), order.end(), now) - order.begin()));
	const int next = order[(at + (forward ? 1 : -1) + n) % n];
	if (next == HomeId)
	{
		homeActive = true;
		entrance.next = forward ? 1.f : -1.f;
	}
	else
	{
		homeActive = false;
		switchSource(next);
		// It comes in from the side the button points to, also when it went round.
		entrance.next = forward ? 1.f : -1.f;
	}
}

// A game's page, from Home: the Library, on the game, with its page open.
void showGamePage(const Game& g)
{
	homeActive = false;
	if (lib.source != All)
		switchSource(All);
	focusPath(g.media.path);
	openDetailsFor = g.media.path;
	openDetailsTries = 0;
}

std::string sinceText(int64_t then)
{
	if (then <= 0)
		return "";
	const int64_t seconds = std::max<int64_t>(0, (int64_t)time(nullptr) - then);
	const int64_t days = seconds / 86400;
	if (days >= 2)
		return std::to_string(days) + " days ago";
	if (days == 1)
		return "yesterday";
	if (seconds >= 3600)
		return std::to_string(seconds / 3600) + (seconds / 3600 == 1 ? " hour ago" : " hours ago");
	return "just now";
}

std::string playedText(uint64_t seconds)
{
	if (seconds < 60)
		return "";
	const uint64_t hours = seconds / 3600, minutes = (seconds % 3600) / 60;
	return hours > 0 ? std::to_string(hours) + " h " + std::to_string(minutes) + " min played" : std::to_string(minutes) + " min played";
}

struct HomeState
{
	int focus = 0;		// 0 and 1 the hero's buttons, 2 and up the games played lately
} home;

void homeScreen(ImDrawList *dl)
{
	// The games last played that the library has, the latest first.
	std::vector<Game *> recent;
	for (const std::string& path : recentPaths)
		for (Game& g : games)
			if (g.media.path == path && !g.hidden && g.source != Disc)
			{
				// A set of discs is one entry, by the disc that stands for it (as the library's shelves).
				Game *shown = &g;
				if (setsGrouped && !g.set.empty() && !g.front)
					for (Game& other : games)
						if (other.set == g.set && other.front)
							shown = &other;
				if (std::find(recent.begin(), recent.end(), shown) == recent.end())
					recent.push_back(shown);
				break;
			}
	Game *hero = recent.empty() ? nullptr : recent[0];
	const int lately = (int)std::min<size_t>(7, recent.size() > 0 ? recent.size() - 1 : 0);
	home.focus = std::clamp(home.focus, 0, 1 + lately);

	// ---- input
	if (in.left && home.focus > 2) home.focus--;
	else if (in.left && home.focus == 1) home.focus = 0;
	if (in.right && home.focus == 0) home.focus = 1;
	else if (in.right && home.focus >= 2 && home.focus < 1 + lately) home.focus++;
	if (in.down && home.focus < 2 && lately > 0) home.focus = 2;
	if (in.up && home.focus >= 2) home.focus = 0;
	if (in.accept)
	{
		if (hero == nullptr)
		{
			if (home.focus == 0)
			{
				homeActive = false;
				entrance.next = 1.f;
			}
			else
				gui_setState(GuiState::Settings);
		}
		else if (home.focus == 0)
			playGame(*hero, false);
		else if (home.focus == 1)
			showGamePage(*hero);
		else
			playGame(*recent[(size_t)(home.focus - 1)], false);
	}
	if (in.triangle && hero != nullptr && home.focus >= 2)
		showGamePage(*recent[(size_t)(home.focus - 1)]);
	if (in.options)
		gui_setState(GuiState::Settings);
	if (in.l1 || in.r1)
		stepPlace(in.r1, false);
	if (in.back)
		quitUi.open = true;

	// ---- the picture: the new interface's Home (shell/ps5/ui), drawn with its kit
	const float e = entered(400);
	const Layer content = beginLayer(dl);
	kitBegin(dl);
	const pui::Palette& pal = pui::kit::palette();
	const float x0 = 84;
	// Heights as on a screen 1080 high, closer together with a larger UI Scaling.
	const float k = std::min(1.f, H / 1080.f);
	if (hero != nullptr)
	{
		ensureArt(*hero);
		const ps5::library::Entry kept = ps5::library::entry(hero->media.path);
		const pui::Game hg = puiGameOf(*hero);
		pui::kit::heroArt(hg);
		pui::kit::caption(x0, 214 * k, "Continue playing", pal.warm);
		// The title ends before the cards at the right (closer at a larger UI Scaling).
		const float titleW = std::max(400.f, std::min(1150.f, W - 84 - 470 - 40 - x0));
		pui::kit::text(true, 88, x0 - 4, 240 * k, pal.text, pui::kit::fit(true, 88, hero->fullTitle, titleW));
		std::string line = hg.platform;
		const std::string since = sinceText(kept.lastPlayed);
		if (!since.empty())
			line += "    Played " + since;
		const std::string played = playedText(kept.seconds);
		if (!played.empty())
			line += "    " ICON_FA_CLOCK "  " + played;
		int slot = 0;
		time_t saved = 0;
		if (leftState(*hero, slot, saved))
			line += "    " ICON_FA_FLOPPY_DISK "  Saved " + sinceText((int64_t)saved);
		pui::kit::text(false, 23, x0, 240 * k + 116, pal.sub, pui::kit::fit(false, 23, line, titleW));
		float bx = x0;
		bx += pui::kit::button(bx, 240 * k + 184, "Resume", true, home.focus == 0, ICON_FA_PLAY, 24) + 20;
		pui::kit::button(bx, 240 * k + 184, "Details", false, home.focus == 1, ICON_FA_CIRCLE_INFO);
	}
	else
	{
		pui::kit::backdrop();
		pui::kit::text(true, 76, x0, 236 * k, pal.text, games.empty() ? "No games yet" : "Nothing played yet");
		pui::kit::text(false, 25, x0 + 2, 236 * k + 104, pal.sub, games.empty()
				? "Add a folder with your games, or copy them to games/ in PSFlyCast's folder."
				: "A game you start shows up here, to continue in one press.", 1100);
		float bx = x0;
		bx += pui::kit::button(bx, 236 * k + 188, games.empty() ? "Library" : "Open the Library", true, home.focus == 0, ICON_FA_LAYER_GROUP, 24) + 20;
		pui::kit::button(bx, 236 * k + 188, "Add Game Folder", false, home.focus == 1, ICON_FA_FOLDER_OPEN);
	}

	// What is true now: a card only where there is something to say.
	{
		const float cw = 470, cx = W - 84 - cw;
		float cy = 196 * k;
		const auto card = [&](const char *icon, const std::string& title, const std::string& body) {
			if (cy > 520 * k)
				return;
			pui::kit::surface(cx, cy, cw, 96, 24);
			dl->AddCircleFilled(V(cx + 48, cy + 48), 24 * S, alpha(pal.accent, 0.2f), 48);
			const ImVec2 is = pui::kit::measure(false, 20, icon);
			pui::kit::text(false, 20, cx + 48 - is.x / 2, cy + 48 - is.y / 2, pal.accent, icon);
			pui::kit::text(true, 21, cx + 90, cy + 20, pal.text, pui::kit::fit(true, 21, title, cw - 110));
			pui::kit::text(false, 18, cx + 90, cy + 52, pal.sub, pui::kit::fit(false, 18, body, cw - 110));
			cy += 112;
		};
		size_t shared = 0;
		for (const Game& g : games)
			shared += g.source == Network;
		if (!ps5::smb::gameFolders().empty())
		{
			const ps5::smb::Status doing = ps5::smb::status();
			card(ICON_FA_NETWORK_WIRED, net.unreachable ? "The share did not answer" : "Network share",
					!doing.text.empty() ? doing.text : std::to_string(ps5::smb::gameFolders().size())
					+ (ps5::smb::gameFolders().size() == 1 ? " folder" : " folders") + "  \xC2\xB7  " + std::to_string(shared) + " games");
		}
		if (ps5::options().usb && ps5::elevated && !ps5::usbDirs.empty())
			card(ICON_FA_PLUG, "USB and extended storage", std::to_string(ps5::usbDirs.size()) + (ps5::usbDirs.size() == 1 ? " game folder" : " game folders"));
		const std::string covers = ps5::covers::status();
		if (!covers.empty())
			card(ICON_FA_DOWNLOAD, "Covers", covers);
	}

	// The games played lately.
	if (lately > 0)
	{
		// Under the buttons (which end at 240k + 248), however high the screen is.
		const float ly = std::max(240 * k + 248 + 40, H - 438);
		pui::kit::caption(x0, ly, "Played lately");
		const float gap = 26, cw = (W - 2 * x0 - gap * 6) / 7, cy = ly + 42;
		const float ch = std::max(60.f, std::min(cw, H - 150 - cy));
		for (int k = 0; k < lately; k++)
		{
			Game& g = *recent[(size_t)(k + 1)];
			const bool on = home.focus == 2 + k;
			const float x = x0 + k * (cw + gap);
			if (on)
				pui::kit::ring(x, cy, cw, ch, 16);
			drawCover(dl, g, x, cy, cw, ch, 16, on ? 1.f : 0.f);
			if (on)
			{
				pui::kit::text(true, 21, x, cy + ch + 18, pal.text, pui::kit::fit(true, 21, g.fullTitle, cw + 80));
				pui::kit::text(false, 17, x, cy + ch + 46, pal.sub, g.media.arcade ? "Arcade" : "Dreamcast");
			}
		}
	}
	endEntrance(content, e);

	topBar(dl, HomeId, false, Reach::All);
	std::vector<Hint> hints = { { Glyph::L1R1, "Place" } };
	if (hero != nullptr)
		hints.push_back({ Glyph::DPadLR, "Choose" });
	hints.push_back({ Glyph::Options, "Settings" });
	hints.push_back({ Glyph::Circle, "Quit" });
	if (hero != nullptr && home.focus >= 2)
		hints.push_back({ Glyph::Triangle, "Details" });
	hints.push_back({ Glyph::Cross, hero == nullptr ? "Choose" : home.focus == 0 ? "Resume" : home.focus == 1 ? "Details" : "Play" });
	hintBar(dl, hints);
}

void libraryScreen(bool selectDisk);

void showSplash()
{
	splash = SplashState{};
}

void library(bool selectDisk)
{
	// The first time the library is on, the start-up animation is, before it.
	if (splash.state == SplashState::NotBegun)
	{
		const bool shown = !selectDisk && ps5::options().splash != 0 && motion() != MotionOff;
		if (shown)
			splash.kind = chooseSplash();
		splash.state = shown ? SplashState::Showing : SplashState::Over;
	}
	if (splash.state == SplashState::Over)
	{
		// Once, when the library is first there: the memory cards kept in sync with the share.
		static bool cardsSynced = false;
		if (!cardsSynced && !selectDisk)
		{
			cardsSynced = true;
			if (ps5::smb::CardBackup)
				startCardBackup(false);
		}
		libraryScreen(selectDisk);
		return;
	}
	const bool lively = motion() == MotionFull;
	const SplashTimes& times = splashTimes[splash.kind];
	if (splash.state == SplashState::Showing)
	{
		ImDrawList *dl = beginScreen("##bp-splash", true);
		// The first frames wait for the display and the fonts: its clock,
		// and its sound, start after them.
		if (splash.frames++ < 3)
			splash.began = timeNow;
		else if (!splash.sounded)
		{
			splash.sounded = true;
			if (lively)
				spinMarkUpAt(splash.began + times.spin);
			if (ps5::options().splashSound)
			{
				// All of it, or with less motion the end of it, quieter.
				if (lively)
					ps5::sound::playStartup(0.05f, 0.6f);
				else
					ps5::sound::playStartup(6.4f, 0.4f);
			}
			else if (lively && splash.kind == SplashShutter)
				// The sound line draws the sound, heard or not.
				ps5::sound::prepareStartup();
		}
		const float t = (float)(timeNow - splash.began);
		// The games are looked for meanwhile.
		chooseSource();
		refreshGames(lib.source == Network);
		if (lively)
			drawSplash(dl, t);
		else
			drawSplashStill(dl);
		endScreen();
		const bool skipped = splash.skip && t > 0.25f;
		if (t >= (lively ? times.library : splashAt::Still) || skipped)
		{
			splash.state = SplashState::Leaving;
			splash.leaving = timeNow;
			splash.cut = skipped || !lively;
			splash.cutAt = t;
			if (skipped)
			{
				// The sound ends with it, and the mark turns as it always does.
				ps5::sound::stopStartup();
				markSpunAt = -1e9;
			}
		}
		return;
	}
	// Leaving: the library comes in under what the splash still covers
	// (splashCover). The animation goes on over it to its end, where its mark
	// and name are the top bar's; cut short, or with less motion, it fades
	// where it is instead.
	const double now = ImGui::GetTime();
	const float t = splash.cut ? (lively ? splash.cutAt : 0) : (float)(now - splash.began);
	const float u = splash.cut ? std::clamp((float)((now - splash.leaving) / 0.35), 0.f, 1.f)
			: between(t, times.library, times.over);
	splash.flight = splash.cut ? 1.f : std::min(u, 0.99f);
	libraryScreen(selectDisk);
	ImDrawList *fg = ImGui::GetForegroundDrawList();
	const Layer all = beginLayer(fg);
	splashCover(fg, t);
	if (lively)
		drawSplash(fg, t);
	else
		drawSplashStill(fg);
	endLayer(all, splash.cut ? 1 - u : 1);
	if (u >= 1)
	{
		splash.state = SplashState::Over;
		splash.flight = 1.f;
	}
}

void libraryScreen(bool selectDisk)
{
	if (discSwapScreen())
		return;
	ImDrawList *dl = beginScreen("##bp-library", true);
	// A newer release, found as the title started, is offered once; its
	// dialog takes the pad while it is open.
	if (!selectDisk && !game_started && ps5::update::offerAtStart())
		openUpdate(false);
	else if (!selectDisk && !game_started && !updateUi.open && ps5::update::whatsNew())
	{
		updateUi.news = true;
		openUpdate(false);
	}
	// The console's keyboard, for a search: the pad is its while it is up.
	{
		std::string typed;
		const int keyboard = keyboardState(typed);
		if (keyboard == KeyboardSearch)
			setSearch(typed);
		if (keyboard == -1)
			in = Input{};
	}
	if (updateUi.open)
	{
		const Input given = in;
		in = Input{};
		updateDialog(ImGui::GetForegroundDrawList(), given);
	}
	if (copyUi.open)
	{
		const Input given = in;
		in = Input{};
		copyDialog(ImGui::GetForegroundDrawList(), given);
	}
	if (quitUi.open)
	{
		const Input given = in;
		in = Input{};
		quitDialog(ImGui::GetForegroundDrawList(), given);
	}
	if (folderAsk.open)
	{
		const Input given = in;
		in = Input{};
		folderAskDialog(ImGui::GetForegroundDrawList(), given);
	}
	if (resumeUi.open)
	{
		const Input given = in;
		in = Input{};
		resumeDialog(ImGui::GetForegroundDrawList(), given);
	}
	if (coverUi.open)
	{
		const Input given = in;
		in = Input{};
		coverDialog(ImGui::GetForegroundDrawList(), given);
	}
	chooseSource();
	refreshGames(lib.source == Network);
	forwarderTick(selectDisk);
	if (homeActive && !selectDisk)
	{
		// What Home shows comes from what the library's lists are made of: the games played last,
		// the disc sets and the favourite and hidden marks (buildShelves reads them for the Library).
		loadRecents();
		updateDiscSets(false);
		updateMarks();
		homeScreen(dl);
		endScreen();
		return;
	}
	// A disc is to be chosen for the running game: its own tab, and the disc
	// after the one in the drive, if the game has several.
	static bool choosing = false;
	std::string nextDisc;
	if (selectDisk && !choosing)
		for (size_t i = 0; i < games.size(); i++)
			if (games[i].media.path == insertedPath)
			{
				switchSource(games[i].source);
				if (!games[i].set.empty())
				{
					const std::vector<size_t>& discs = discSets[games[i].set];
					const size_t at = std::find(discs.begin(), discs.end(), i) - discs.begin();
					nextDisc = games[discs[(at + 1) % discs.size()]].media.path;
				}
				break;
			}
	choosing = selectDisk;
	buildShelves(selectDisk);
	buildFlat(selectDisk);
	if (!nextDisc.empty())
	{
		focusPath(nextDisc);
		if (!lib.shelves.empty() && lib.shelves[0].name == "This game's discs")
		{
			lib.shelf = 0;
			for (size_t i = 0; i < lib.shelves[0].items.size(); i++)
				if (games[lib.shelves[0].items[i]].media.path == nextDisc)
					lib.shelves[0].focus = (int)i;
		}
	}
	const View v = view();

	auto focusedGame = [&]() -> Game * {
		if (v == Shelves)
		{
			if (lib.shelves.empty())
				return nullptr;
			Shelf& sh = lib.shelves[lib.shelf];
			return sh.items.empty() ? nullptr : &games[sh.items[std::clamp(sh.focus, 0, (int)sh.items.size() - 1)]];
		}
		return lib.flat.empty() ? nullptr : &games[lib.flat[std::clamp(lib.flatFocus, 0, (int)lib.flat.size() - 1)]];
	};
	Game *focused = focusedGame();
	// A game's page asked for from Home opens once the Library has the game in focus.
	if (!openDetailsFor.empty() && !selectDisk)
	{
		if (focused != nullptr && focused->media.path == openDetailsFor)
		{
			openDetails(*focused);
			openDetailsFor.clear();
		}
		else
		{
			focusPath(openDetailsFor);
			if (++openDetailsTries > 8)
				openDetailsFor.clear();
		}
	}

	// ---- input
	if (lib.details && focused == nullptr)
		lib.details = false;
	if (lib.details)
		detailsInput(*focused, selectDisk);
	else
	{
		if (v == Shelves && !lib.shelves.empty())
		{
			Shelf& sh = lib.shelves[lib.shelf];
			const int n = (int)sh.items.size();
			if (in.left && sh.focus > 0) sh.focus--;
			if (in.right && sh.focus < n - 1) sh.focus++;
			// By letter where the shelf is in the order of its titles; six
			// at a time on the others (the games last played, a game's discs).
			const bool byTitle = sh.name != "Recently played" && sh.name != "This game's discs";
			if (in.l2) sh.focus = byTitle ? letterJump(sh.items, sh.focus, -1) : std::max(0, sh.focus - 6);
			if (in.r2) sh.focus = byTitle ? letterJump(sh.items, sh.focus, 1) : std::min(n - 1, sh.focus + 6);
			if (in.up && lib.shelf > 0) lib.shelf--;
			if (in.down && lib.shelf < (int)lib.shelves.size() - 1) lib.shelf++;
		}
		else if (v != Shelves && !lib.flat.empty())
		{
			const int n = (int)lib.flat.size();
			const int step = v == Grid ? GridColumns : 1;
			int& f = lib.flatFocus;
			if (v == Grid)
			{
				if (in.left && f % GridColumns > 0) f--;
				if (in.right && f % GridColumns < GridColumns - 1 && f < n - 1) f++;
			}
			if (in.up && f - step >= 0) f -= step;
			if (in.down)
				f = f + step < n ? f + step : (v == Grid && f / GridColumns < (n - 1) / GridColumns ? n - 1 : f);
			if (in.l2) f = letterJump(lib.flat, f, -1);
			if (in.r2) f = letterJump(lib.flat, f, 1);
			lib.flatPath = games[lib.flat[f]].media.path;
		}
		if (in.accept && focused != nullptr)
			playGame(*focused, selectDisk);
		if (in.triangle && focused != nullptr)
			openDetails(*focused);
		if (in.square && lib.source == Disc)
		{
			if (focused != nullptr)
				openCopy(focused->media.path);
		}
		else if (in.square)
		{
			// The open filter's games are looked for again (All: every place, the share too).
			if (lib.source == Network || lib.source == All)
				scanNetwork();
			if (lib.source != Network)
			{
				scanner().refresh();
				if (lib.source == Usb || lib.source == All)
					ps5::rescanUsb();
				scannedCount = (size_t)-1;
			}
		}
		// OPTIONS opens the Settings (not while a disc is chosen for a running
		// game: its options are in the quick menu).
		if (in.options && !selectDisk)
			gui_setState(GuiState::Settings);
		// R3 searches the titles, on the console's keyboard. Circle shows every
		// game again; with nothing searched for it leaves: the disc choice for
		// its game, the library for the console's home screen (after asking).
		if (in.r3)
			openKeyboard(KeyboardSearch, "Search the library", "A game's title, or part of it", librarySearch, 40);
		if (in.back)
		{
			if (!librarySearch.empty())
				setSearch("");
			else if (selectDisk)
				gui_setState(GuiState::Commands);
			else
				quitUi.open = true;
		}
		if (in.l1 || in.r1)
			stepPlace(in.r1, selectDisk);
	}
	// The tab may have changed: its own shelves and list.
	buildShelves(selectDisk);
	buildFlat(selectDisk);
	// The game played last has the focus when PSFlyCast starts and when a game is left
	// (focusLastPlayed), unless a button was pressed first.
	if (focusLastPlayed && !selectDisk)
	{
		if (in.up || in.down || in.left || in.right || in.accept || in.back || in.triangle || in.square || in.l1 || in.r1
				|| in.l2 || in.r2 || in.r3 || in.options || lib.details || !openDetailsFor.empty())
			focusLastPlayed = false;
		else if (!recentPaths.empty())
		{
			// A disc of a set shown as one entry: the disc that stands for the set.
			std::string path = recentPaths[0];
			for (const Game& g : games)
				if (g.media.path == path && setsGrouped && !g.set.empty() && !g.front)
					for (const Game& other : games)
						if (other.set == g.set && other.front)
							path = other.media.path;
			bool found = false;
			for (size_t at = 0; at < lib.flat.size() && !found; at++)
				found = lib.flat[at] < games.size() && games[lib.flat[at]].media.path == path;
			// The shelves: on "Recently played" where it is the first shelf (the game is its
			// first), else wherever the game is.
			for (size_t si = 0; si < lib.shelves.size(); si++)
				for (size_t i = 0; i < lib.shelves[si].items.size(); i++)
					if (lib.shelves[si].items[i] < games.size() && games[lib.shelves[si].items[i]].media.path == path)
						found = true;
			if (found)
			{
				focusPath(path);
				for (size_t si = 0; si < lib.shelves.size(); si++)
					if (lib.shelves[si].name == "Recently played")
						for (size_t i = 0; i < lib.shelves[si].items.size(); i++)
							if (games[lib.shelves[si].items[i]].media.path == path)
							{
								lib.shelf = (int)si;
								lib.shelves[si].focus = (int)i;
							}
				// In view at once, not scrolled to.
				lib.flatScroll = (float)(view() == Grid ? lib.flatFocus / GridColumns : lib.flatFocus);
				focusLastPlayed = false;
			}
		}
		else if (recentLoaded)
			focusLastPlayed = false;
	}
	focused = focusedGame();
	// A favourite made or a game hidden in its details changed the lists under
	// the panel: the focus stays on the panel's game, and the panel of a game
	// that has left the lists closes at once.
	if (lib.details && !selectDisk && (focused == nullptr || focused->media.path != det.path))
	{
		if (refocus(det.path, det.shelf))
			focused = focusedGame();
		else
		{
			lib.details = false;
			lib.detailsAnim = 0;
			lib.flatPath.clear();
		}
	}

	const bool empty = v == Shelves ? lib.shelves.empty() : lib.flat.empty();
	// The tab comes in from the side it was reached from; the backdrop takes
	// the focused cover's colours where it is asked to.
	const float e = entered(lib.source + (selectDisk ? 100 : 0));
	if (focused != nullptr && backdropChoice() == BackCover)
		ambientArt(coverPath(*focused));
	// The view is chosen in the Settings: when it has changed, the focus stays on its game.
	{
		static int shownView = -1;
		if (shownView != (int)view())
		{
			if (shownView >= 0 && !lib.heroPath.empty())
			{
				focusPath(lib.heroPath);
				lib.flatScroll = (float)(view() == Grid ? lib.flatFocus / GridColumns : lib.flatFocus);
				focused = focusedGame();
			}
			shownView = (int)view();
		}
		if (focused != nullptr)
			lib.heroPath = v == Shelves ? lib.heroPath : focused->media.path;
	}
	// A game's page covers the whole screen once it is open: the library under it is not drawn
	// (it was, every frame, for nothing), and its video is let go.
	const bool pageCovers = lib.details && lib.detailsAnim > 0.98f && focused != nullptr;
	const Layer content = beginLayer(dl);
	if (pageCovers)
		heroVideoTexture(nullptr, false);
	else if (empty)
		emptyLibrary(dl, selectDisk);
	else if (view() == Shelves)
		drawShelves(dl, focused, selectDisk);
	else if (view() == Grid)
		drawGrid(dl, focused);
	else
		drawList(dl, focused, selectDisk);
	endEntrance(content, e);
	// The letter just jumped to, large, for a moment.
	if (const float since = (float)(timeNow - lib.letterAt); since < 0.9f && lib.letter != 0)
	{
		const float a = since < 0.6f ? 1.f : 1.f - (since - 0.6f) / 0.3f;
		const float size = 190, lx = W - 96 - size, ly = 150;
		glow(dl, lx, ly, size, size, 28, alpha(col::accent, 0.6f * a), 18);
		rect(dl, lx, ly, size, size, alpha(col::sheet, 0.94f * a), 28);
		outline(dl, lx, ly, size, size, alpha(col::accent, a), 28, 3);
		const char shown[2] = { lib.letter, 0 };
		const ImVec2 ls = textSize(bold(), 120, shown);
		text(dl, bold(), 120, lx + (size - ls.x) / 2, ly + (size - ls.y) / 2, alpha(col::text, a), shown);
	}

	// What goes on in the background, quietly, above the hint bar: the scan of
	// the share, why it found nothing new, cover downloads.
	std::vector<std::string> notes;
	if (lib.source == Network && !empty)
	{
		if (net.scanning || net.wanted)
		{
			const std::string doing = ps5::smb::status().text;
			notes.push_back(std::string(ICON_FA_ROTATE) + "   " + (doing.empty() ? "Looking for games on the share" : doing));
		}
		else if (net.unreachable)
			notes.push_back(std::string(ICON_FA_TRIANGLE_EXCLAMATION) + (net.known
					? "   The share did not answer: this is the list of the last scan"
					: "   The share stopped answering: the list is not complete"));
	}
	const std::string downloading = ps5::covers::status();
	if (!downloading.empty())
		notes.push_back(std::string(ICON_FA_DOWNLOAD) + "   " + downloading);
	// What is searched for and how many games have it, on the other side
	// (the shelves say it over the one shelf they are then).
	if (!librarySearch.empty() && !empty && !lib.details && v != Shelves)
	{
		const size_t count = lib.flat.size();
		const std::string found = std::string(ICON_FA_MAGNIFYING_GLASS) + "   " + fit(regular(), 20, librarySearch, 420) + "   \xc2\xb7   "
				+ std::to_string(count) + (count == 1 ? " game" : " games");
		const ImVec2 fs = textSize(regular(), 20, found.c_str());
		rect(dl, 96, H - 72 - 52, fs.x + 32, 36, alpha(col::accent, 0.85f), 18);
		text(dl, regular(), 20, 96 + 16, H - 72 - 52 + 18 - fs.y / 2, col::text, found.c_str());
	}
	float noteY = H - 72 - 52;
	for (const std::string& note : notes)
	{
		const ImVec2 ns = textSize(regular(), 20, note.c_str());
		rect(dl, W - 96 - ns.x - 32, noteY, ns.x + 32, 36, col::rgba(0, 0, 0, 150), 18);
		text(dl, regular(), 20, W - 96 - ns.x - 16, noteY + 18 - ns.y / 2, col::dim, note.c_str());
		noteY -= 44;
	}

	if (lib.details && focused != nullptr)
		lib.detailsAnim = approach(lib.detailsAnim, 1, 16);
	else
		lib.detailsAnim = approach(lib.detailsAnim, 0, 20);
	if (lib.detailsAnim > 0.01f && focused != nullptr && lib.details)
	{
		// The game's page covers the library, with its own hints.
		detailsPanel(dl, *focused, lib.detailsAnim, selectDisk);
		endScreen();
		return;
	}

	topBar(dl, lib.source, false, selectDisk ? Reach::Sources : Reach::All);
	const Glyph browse = view() == List ? Glyph::DPadUD : Glyph::DPadLR;
	const char *scanHint = lib.source == Network ? "Scan the share" : lib.source == Disc ? "Copy disc" : "Rescan";
	const bool searching = !librarySearch.empty();
	const char *leave = searching ? "Clear search" : selectDisk ? "Back" : "Quit";
	if (lib.details && selectDisk)
		hintBar(dl, { { Glyph::Cross, "Insert" }, { Glyph::Circle, "Back" } });
	else if (lib.details && det.page == PageActions && setsGrouped && focused != nullptr && focused->setSize > 1)
		hintBar(dl, { { Glyph::DPadLR, "Choose" }, { Glyph::Square, "Next disc" }, { Glyph::Cross, "Select" },
				{ Glyph::Circle, "Back" } });
	else if (lib.details && det.page == PageActions)
		hintBar(dl, { { Glyph::DPadLR, "Choose" }, { Glyph::Cross, "Select" }, { Glyph::Circle, "Back" } });
	else if (lib.details && det.page == PageStates)
		hintBar(dl, { { Glyph::DPadUD, "Slot" }, { Glyph::Cross, "Start from it" }, { Glyph::Triangle, "Delete" },
				{ Glyph::Circle, "Back" } });
	else if (lib.details && det.page == PageManage && det.row == ManageFavourite)
		hintBar(dl, { { Glyph::DPadUD, "Move" }, { Glyph::Cross, "On / off" }, { Glyph::Circle, "Back" } });
	else if (lib.details && det.page == PageManage && det.row <= ManageCover)
		hintBar(dl, { { Glyph::DPadUD, "Move" }, { Glyph::Cross, "Select" }, { Glyph::Circle, "Back" } });
	else if (lib.details && det.page == PageManage)
		hintBar(dl, { { Glyph::DPadUD, "Move" }, { Glyph::Circle, "Back" } });
	else if (lib.details)
		hintBar(dl, { { Glyph::DPadUD, "Move" }, { Glyph::DPadLR, "Change" }, { Glyph::Circle, "Back" } });
	else if (selectDisk && empty && searching)
		hintBar(dl, { { Glyph::L1R1, "Place" }, { Glyph::R3, "Search" }, { Glyph::Circle, "Clear search" } });
	else if (selectDisk)
		hintBar(dl, { { Glyph::L1R1, "Place" }, { browse, "Browse" }, { Glyph::L2R2, "Letter" }, { Glyph::R3, "Search" },
				{ Glyph::Cross, "Insert disc" }, { Glyph::Triangle, "Details" }, { Glyph::Circle, leave } });
	else if (empty && searching)
		hintBar(dl, { { Glyph::L1R1, "Place" }, { Glyph::R3, "Search" }, { Glyph::Options, "Settings" }, { Glyph::Circle, leave } });
	else if (empty && lib.source == Network && (ps5::smb::gameFolders().empty() || net.scanning || net.wanted))
		hintBar(dl, { { Glyph::L1R1, "Place" }, { Glyph::Options, "Settings" }, { Glyph::Circle, leave } });
	else if (empty && lib.source == Disc)
		hintBar(dl, { { Glyph::L1R1, "Place" }, { Glyph::Options, "Settings" }, { Glyph::Circle, leave } });
	else if (empty)
		hintBar(dl, { { Glyph::L1R1, "Place" }, { Glyph::Square, scanHint }, { Glyph::Options, "Settings" },
				{ Glyph::Circle, leave } });
	else
		hintBar(dl, { { Glyph::L1R1, "Place" }, { browse, "Browse" }, { Glyph::L2R2, "Letter" }, { Glyph::R3, "Search" },
				{ Glyph::Square, scanHint }, { Glyph::Options, "Settings" }, { Glyph::Circle, leave },
				{ Glyph::Triangle, "Details" }, { Glyph::Cross, "Play" } });
	endScreen();
}

// ------------------------------------------------------------ loading screen

// The game being loaded, what the loader (or, for a network game, the share)
// is doing, and how far it is. True when the user asks to cancel.
bool loading(const char *label, float progress, bool cancelling)
{
	ImDrawList *dl = beginScreen("##bp-loading", true);
	Game *game = nullptr;
	for (Game& g : games)
		if (!loadingPath.empty() && g.media.path == loadingPath)
			game = &g;
	const bool network = ps5::smb::isNetworkPath(loadingPath);
	const ps5::smb::Status share = network ? ps5::smb::status() : ps5::smb::Status{};

	std::string line = label != nullptr ? label : "";
	float done = std::clamp(progress, 0.f, 1.f);
	if (cancelling)
	{
		line = "Cancelling...";
		done = 0;
	}
	else if (!share.text.empty())
	{
		line = share.text;
		done = std::max(0.f, share.progress);
	}

	const float cover = 420;
	const float w = cover + 64 + 760, x = (W - w) / 2, y = 96 + (H - 72 - 96 - cover) / 2;
	// The cover grows into place over a light of its own; the words come in beside it.
	const float e = entered(300);
	const Layer coverLayer = beginLayer(dl);
	if (motion() != MotionOff)
	{
		const float breath = motion() == MotionFull ? 0.75f + 0.25f * std::sin((float)timeNow * 1.8f) : 1.f;
		softDisc(dl, x + cover / 2, y + cover / 2, cover * 0.98f, alpha(col::accent, 0.20f * breath), 48);
	}
	if (game != nullptr)
		drawCover(dl, *game, x, y, cover, cover, 18, 1);
	else
	{
		rect(dl, x, y, cover, cover, col::card, 18);
		spinMark(dl, x + cover / 2, y + cover / 2, cover * 0.2f);
	}
	endLayer(coverLayer, e, 0, 0, 0.88f + 0.12f * e, x + cover / 2, y + cover / 2);
	const Layer words = beginLayer(dl);
	const float tx = x + cover + 64, tw = w - cover - 64;
	const std::string title = !loadingTitle.empty() ? loadingTitle : "PSFlyCast";
	const std::string source = network ? std::string(ICON_FA_NETWORK_WIRED) + "   From the network share"
			+ (ps5::options().ramCache ? ", into memory" : ", streamed") : "";
	text(dl, bold(), 20, tx, y + 44, col::accent, cancelling ? "STOPPING" : "LOADING");
	const float titleH = text(dl, bold(), 56, tx, y + 78, col::text, title.c_str(), tw).y;
	float ly = y + 78 + std::min(titleH, 140.f) + 22;
	if (!source.empty())
	{
		text(dl, regular(), 22, tx, ly, col::faint, source.c_str());
		ly += 40;
	}
	// The bar: the part done, or a light going along it while there is none to show.
	const float by = y + cover - 96;
	text(dl, regular(), 26, tx, by - 46, col::dim, fit(regular(), 26, line, tw).c_str());
	rect(dl, tx, by, tw, 12, col::rgba(255, 255, 255, 30), 6);
	if (done > 0.001f)
		rect(dl, tx, by, std::max(12.f, tw * done), 12, col::accent, 6);
	else
	{
		const float span = tw * 0.22f;
		const float at = (float)std::fmod(timeNow * 0.7, 1.0) * (tw + span) - span;
		const float from = std::max(0.f, at), to = std::min(tw, at + span);
		if (to > from)
			rect(dl, tx + from, by, to - from, 12, alpha(col::accent, 0.85f), 6);
	}
	if (done > 0.001f)
	{
		char percent[16];
		snprintf(percent, sizeof(percent), "%d%%", (int)(done * 100));
		const ImVec2 ps = textSize(bold(), 22, percent);
		text(dl, bold(), 22, tx + tw - ps.x, by + 24, col::dim, percent);
	}
	endLayer(words, e, (1 - e) * 44, 0);

	topBar(dl, game != nullptr ? (int)game->source : lib.source, false, Reach::None);
	if (cancelling)
		hintBar(dl, {});
	else
		hintBar(dl, { { Glyph::Circle, "Cancel" } });
	const bool cancel = !cancelling && in.back;
	endScreen();
	return cancel;
}

// GuiState::NetworkStart: the game is loaded and waits for the other player
// (netplay) or the other cabinets (an arcade game's link). `status` is what
// Flycast's network code last said. Returns what the user asked for.
int networkStart(const std::string& status, bool canStartNow)
{
	ImDrawList *dl = beginScreen("##bp-network", true);
	Game *game = nullptr;
	for (Game& g : games)
		if (!loadingPath.empty() && g.media.path == loadingPath)
			game = &g;

	const bool netplay = config::GGPOEnable;
	const bool host = config::ActAsServer;
	const std::string own = ps5::net::localAddress();
	std::string kicker = "NETPLAY", first, second;
	if (netplay && host)
	{
		first = "You are player 1. Waiting for player 2";
		second = "This console: " + (own.empty() ? std::string("not connected") : own + ", UDP port " + std::to_string(NetplayPort));
	}
	else if (netplay)
	{
		first = "You are player 2. Looking for player 1";
		second = "Player 1: " + otherPlayerText();
	}
	else
	{
		kicker = "ARCADE LINK";
		first = host ? "Waiting for the other cabinets" : "Looking for the main cabinet";
		second = own.empty() ? "" : "This console: " + own;
	}
	if (netplay && config::NetworkServer.get().empty())
		second += "      The other player's address is not set (Settings > Network)";

	const float cover = 420;
	const float w = cover + 64 + 760, x = (W - w) / 2, y = 96 + (H - 72 - 96 - cover) / 2;
	const float e = entered(310);
	const Layer coverLayer = beginLayer(dl);
	if (motion() != MotionOff)
	{
		const float breath = motion() == MotionFull ? 0.75f + 0.25f * std::sin((float)timeNow * 1.8f) : 1.f;
		softDisc(dl, x + cover / 2, y + cover / 2, cover * 0.98f, alpha(col::accent, 0.20f * breath), 48);
	}
	if (game != nullptr)
		drawCover(dl, *game, x, y, cover, cover, 18, 1);
	else
	{
		rect(dl, x, y, cover, cover, col::card, 18);
		spinMark(dl, x + cover / 2, y + cover / 2, cover * 0.2f);
	}
	endLayer(coverLayer, e, 0, 0, 0.88f + 0.12f * e, x + cover / 2, y + cover / 2);
	const Layer words = beginLayer(dl);
	const float tx = x + cover + 64, tw = w - cover - 64;
	const std::string title = !loadingTitle.empty() ? loadingTitle : "PSFlyCast";
	text(dl, bold(), 20, tx, y + 44, col::accent, kicker.c_str());
	const float titleH = text(dl, bold(), 56, tx, y + 78, col::text, title.c_str(), tw).y;
	float ly = y + 78 + std::min(titleH, 140.f) + 22;
	text(dl, regular(), 26, tx, ly, col::text, fit(regular(), 26, first, tw).c_str());
	ly += 42;
	if (!second.empty())
		text(dl, regular(), 22, tx, ly, col::faint, second.c_str(), tw);
	// What the network code says, over a light going along the bar.
	const float by = y + cover - 96;
	text(dl, regular(), 26, tx, by - 46, col::dim, fit(regular(), 26, status.empty() ? "Starting the network..." : status, tw).c_str());
	rect(dl, tx, by, tw, 12, col::rgba(255, 255, 255, 30), 6);
	{
		const float span = tw * 0.22f;
		const float at = (float)std::fmod(timeNow * 0.7, 1.0) * (tw + span) - span;
		const float from = std::max(0.f, at), to = std::min(tw, at + span);
		if (to > from)
			rect(dl, tx + from, by, to - from, 12, alpha(col::accent, 0.85f), 6);
	}
	endLayer(words, e, (1 - e) * 44, 0);

	topBar(dl, game != nullptr ? (int)game->source : lib.source, false, Reach::None);
	if (canStartNow)
		hintBar(dl, { { Glyph::Options, "Start now" }, { Glyph::Circle, "Cancel" } });
	else
		hintBar(dl, { { Glyph::Circle, "Cancel" } });
	const int asked = in.back ? 1 : canStartNow && in.options ? 2 : 0;
	endScreen();
	return asked;
}

void loadCancelled()
{
	ps5::smb::cancelLoad();
}

void loadEnded()
{
	ps5::smb::endLoad();
}

std::string loadFailed(const char *why)
{
	std::string message = why != nullptr ? why : "";
	// For a network game, what the share said is the useful half.
	if (ps5::smb::isNetworkPath(loadingPath) && !ps5::smb::lastError().empty())
		message += (message.empty() ? "" : "\n\n") + std::string("The network share: ") + ps5::smb::lastError();
	ps5::smb::endLoad();
	return message;
}

// ------------------------------------------------------------------ settings

namespace
{

struct Row
{
	enum Kind { Toggle, Choice, Slider, Action, Info, Heading } kind;
	std::string label;
	std::string desc;
	std::vector<std::string> choices;	// Choice: the names
	std::vector<int> values;			// Choice: the values they stand for
	int minValue = 0, maxValue = 100, step = 5;	// Slider
	std::string unit;
	std::function<int()> get;
	std::function<void(int)> set;
	std::function<std::string()> info;	// Info: the value shown
	std::function<void()> action;
	bool restart = false;				// the change takes effect when PSFlyCast is started again
	// The Settings for one game (the quick menu's "Game options"): the option
	// the row stands for, whose value in the Settings tells whether the game
	// has one of its own. Null in the Settings for every game.
	std::shared_ptr<const GameOption> game;
	bool perGame = false;				// a game can have a value of its own
	bool nextStart = false;				// a game takes the change the next time it starts
	std::string from;					// the category it is in (set when the categories are built: pins, search)
};

struct Category
{
	const char *icon;
	const char *name;
	std::vector<Row> rows;
};

Row heading(const char *label)
{
	return Row{ Row::Heading, label, "" };
}

template<typename T>
Row toggle(const char *label, const char *desc, T& opt)
{
	Row r{ Row::Toggle, label, desc };
	r.get = [&opt] { return opt.get() ? 1 : 0; };
	r.set = [&opt](int v) { opt.set(v != 0); };
	return r;
}

template<typename T>
Row choice(const char *label, const char *desc, std::vector<std::string> names, std::vector<int> values, T& opt)
{
	Row r{ Row::Choice, label, desc, std::move(names), std::move(values) };
	r.get = [&opt] { return (int)opt.get(); };
	r.set = [&opt](int v) { opt.set((std::decay_t<decltype(opt.get())>)v); };
	return r;
}

std::shared_ptr<GamepadDevice> pad1()
{
	for (int i = 0; i < GamepadDevice::GetGamepadCount(); i++)
	{
		auto pad = GamepadDevice::GetGamepad(i);
		if (pad && pad->api_name() == "PS5")
			return pad;
	}
	return nullptr;
}

// ---- housekeeping: what PSFlyCast's own folders hold

std::string spaceFolder(int which)
{
	switch (which)
	{
	case 0: return ps5::archive::cacheFolder();
	case 1: return ps5::rootDir + "radv-shader-cache";		// and data/vulkan_pipeline.cache, in spaceBytes / spaceClear
	default: return ps5::rootDir + "logs";
	}
}

struct SpaceNow
{
	std::string sizeText[3];
	std::string freeText = "...";
	double at = -100;
};

SpaceNow& spaceNow(bool force = false)
{
	static SpaceNow now;
	if (force || timeNow - now.at > 10)
	{
		now.at = timeNow;
		for (int i = 0; i < 3; i++)
		{
			unsigned long long bytes = ps5::archive::folderBytes(spaceFolder(i));
			if (i == 1)
			{
				// Flycast's own file of compiled pipelines is the shader cache too.
				struct stat st{};
				if (stat((ps5::rootDir + "data/vulkan_pipeline.cache").c_str(), &st) == 0)
					bytes += (unsigned long long)st.st_size;
			}
			char text[32];
			if (bytes < 1024 * 1024)
				snprintf(text, sizeof(text), bytes == 0 ? "Empty" : "%llu KB", bytes / 1024);
			else if (bytes < 1024ull * 1024 * 1024)
				snprintf(text, sizeof(text), "%llu MB", bytes >> 20);
			else
				snprintf(text, sizeof(text), "%.1f GB", bytes / 1073741824.0);
			now.sizeText[i] = text;
		}
		struct statvfs vfs{};
		if (statvfs(ps5::rootDir.c_str(), &vfs) == 0)
		{
			const double free = (double)vfs.f_bavail * (double)vfs.f_frsize;
			char text[48];
			snprintf(text, sizeof(text), free > 1073741824.0 ? "%.1f GB free" : "%.0f MB free", free > 1073741824.0 ? free / 1073741824.0 : free / 1048576.0);
			now.freeText = text;
		}
	}
	return now;
}

std::atomic<bool> rebuildCategories;	// a row changed what the rows are (the network folders)
// Settings > Library > Network's servers found on the network (Find servers on the network).
struct
{
	std::mutex mutex;
	bool running = false;
	bool done = false;
	std::vector<ps5::smb::FoundServer> list;
} foundServers;

// A row of the Settings for one of the options a game can also have of its
// own: a switch, a slider for a range, or a choice.
Row optionRow(const GameOption& option)
{
	Row r{ option.isBool ? Row::Toggle : option.step > 0 ? Row::Slider : Row::Choice, option.label, option.desc };
	if (option.step > 0)
	{
		r.minValue = option.values.front();
		r.maxValue = option.values.back();
		r.step = option.step;
		r.unit = option.unit;
	}
	else if (!option.isBool)
	{
		r.choices.assign(option.names.begin(), option.names.end());
		r.values = option.values;
	}
	r.get = option.get;
	r.set = option.set;
	r.perGame = option.key != nullptr;
	r.nextStart = option.nextStart;
	return r;
}

// The options a game's Settings offer: every option it can have of
// its own (its patches only if it has them), the controller's too. Not the
// vibration and the dead zone: they are the controller's, the same for every
// game, and stay in the Settings and on the quick menu's Controls page.
std::vector<GameOption> gameSettingsOptions(const std::string& fileName)
{
	std::vector<GameOption> rows = optionsFor(fileName, false, true);
	rows.erase(std::remove_if(rows.begin(), rows.end(), [](const GameOption& option) { return option.key == nullptr; }),
			rows.end());
	return rows;
}

// The game that "Game options" was opened for in its details, while it is not running: its values are
// read from and kept in its section of emu.cfg. No ID: the running game, whose values are in effect.
struct StoredGame
{
	std::string id, fileName, title;
	GuiState from = GuiState::Main;		// where its details are
} storedGame;

// The Settings for one game ("Game options" of the quick menu and of a game's details): the
// same screen with only the options a game can have of its own, in the
// Settings' categories, and first what only a game has (its patches, its
// draw distance). What is the front end's own is the same for every game and
// is not here.
// ---- Settings > Games and saves > Folders (ps5_folders.h)
#include "bigpicture_folders.inc"

std::vector<Category> buildGameCategories()
{
	enum { ThisGame, Video, Audio, Controls, System };
	std::vector<Category> cats = {
		{ ICON_FA_SLIDERS, "This game" }, { ICON_FA_DISPLAY, "Video" }, { ICON_FA_VOLUME_HIGH, "Audio" },
		{ ICON_FA_GAMEPAD, "Controls" }, { ICON_FA_MICROCHIP, "System" },
	};
	const bool stored = !storedGame.id.empty();
	const std::string& fileName = stored ? storedGame.fileName : ::settings.content.fileName;
	for (const GameOption& option : gameSettingsOptions(fileName))
	{
		int at = ThisGame;
		// Port A (a light gun, the Twin Stick) is the game's own, and a control.
		if (isControlOption(option) && option.patch == nullptr)
			at = Controls;
		else if (option.category == GameOption::Video)
			at = Video;
		else if (option.category == GameOption::Audio)
			at = Audio;
		else if (option.category == GameOption::System)
			at = System;
		Row r = optionRow(option);
		// When it takes effect, after what it does: a patch's from the
		// community chart, at the next start; some options at the next start too.
		// (On a line of its own; a description that ends without a full stop gets one.)
		const std::string end = r.desc.empty() || r.desc.back() == '.' ? "\n" : ".\n";
		if (option.patch != nullptr)
			r.desc += end + "From the community chart's " + ps5::patches::label(fileName, option.patch)
					+ "; from the next start of the game.";
		else if (option.nextStart && !stored)
			r.desc += end + "Takes effect the next time this game starts.";
		r.game = std::make_shared<const GameOption>(option);
		if (stored)
		{
			r.get = [game = r.game, id = storedGame.id] { return storedGameValue(id, *game); };
			r.set = [game = r.game, id = storedGame.id](int v) { setStoredGameValue(id, *game, v); };
		}
		cats[at].rows.push_back(std::move(r));
	}
	cats.erase(std::remove_if(cats.begin(), cats.end(), [](const Category& c) { return c.rows.empty(); }), cats.end());
	return cats;
}

std::vector<Category> buildCategories()
{
	std::vector<Category> cats;

	// The options a game can also have of its own come from their table
	// (gameOptions), so that the Settings never lack one of them.
	auto addOptions = [](Category& cat, GameOption::Category which) {
		for (const GameOption& option : gameOptions())
			if (option.category == which)
				cat.rows.push_back(optionRow(option));
	};

	Category video{ ICON_FA_DISPLAY, "Video" };
	addOptions(video, GameOption::Video);
	{
		Row r{ Row::Info, "Textures saved", "Textures dumped while a game runs with Texture dump enabled." };
		r.info = [] { return ps5::texdump::status(); };
		video.rows.push_back(r);
	}
	{
		// The size of the picture handed to the console. It tells a title 3840 x 2160 whatever the
		// screen is (PS5_Vulkan's findings), so the player says it.
		Row r{ Row::Choice, "Output resolution",
				"The resolution sent to the TV. On a 1080p or 1440p screen choose its own: PSFlyCast then brings the picture down itself, with the filter you choose, instead of the console, and the GPU has less to do. Anti-aliasing's SSAA choices follow it. Takes effect the next time PSFlyCast starts." };
		r.choices = { "4K (3840 x 2160)", "1440p (2560 x 1440)", "1080p (1920 x 1080)" };
		r.values = { 2160, 1440, 1080 };
		r.get = [] { return ps5::options().outputLines; };
		r.set = [](int v) { ps5::options().outputLines = v; ps5::saveOptions(); };
		r.restart = true;
		video.rows.push_back(r);
	}
	{
		// The front end's own: the driver takes the mode, or not, when Flycast starts.
		Row r{ Row::Toggle, "120 Hz output",
				"Output at 120 Hz on a TV that supports it. Takes effect the next time PSFlyCast starts; About shows the current mode." };
		r.get = [] { return ps5::options().hz120 ? 1 : 0; };
		r.set = [](int v) { ps5::options().hz120 = v != 0; ps5::saveOptions(); };
		video.rows.push_back(r);
	}
	{
		Row r{ Row::Toggle, "Variable refresh rate",
				"Show each frame as soon as it is ready, on a VRR display with 120 Hz output. Takes effect the next time PSFlyCast starts. Experimental." };
		r.get = [] { return ps5::options().vrr ? 1 : 0; };
		r.set = [](int v) { ps5::options().vrr = v != 0; ps5::saveOptions(); };
		video.rows.push_back(r);
	}
	// HDR output (ps5_hdr.h, from OGBox). Changes at once.
	{
		Row r{ Row::Toggle, "HDR",
				"Send the picture to an HDR TV as HDR10 (BT.2020 colours, the PQ curve), with the game's brightest parts raised toward HDR highlights. Needs the console's own HDR setting on and a TV that takes HDR; otherwise the picture stays SDR. With HDR declared, an HDR TV is in HDR mode while PSFlyCast runs, with this on or off. Not tested on a console yet." };
		r.get = [] { return ps5::hdr::Enabled ? 1 : 0; };
		r.set = [](int v) { ps5::hdr::Enabled.set(v != 0); };
		r.info = [] { return ps5::hdr::status(); };
		video.rows.push_back(r);
	}
	{
		std::vector<std::string> names = { "Off" };
		std::vector<int> values = { 0 };
		for (int n : hdrPeaks())
		{
			names.push_back(std::to_string(n) + " nits");
			values.push_back(n);
		}
		video.rows.push_back(choice("HDR highlights",
				"How bright the brightest parts of the game's picture get: your TV's peak (Adjust HDR brightness finds it). Off keeps them at the white level.",
				names, values, ps5::hdr::Peak));
	}
	{
		std::vector<std::string> names;
		std::vector<int> values;
		for (int n : hdrWhites())
		{
			names.push_back(std::to_string(n) + (n == 203 ? " nits (reference)" : " nits"));
			values.push_back(n);
		}
		video.rows.push_back(choice("HDR white level",
				"How bright white is, the menus' and the picture's: 203 nits is HDR's reference white.", names, values,
				ps5::hdr::White));
	}
	{
		Row r{ Row::Action, "Adjust HDR brightness",
				"A test screen for your TV: first the highlights' peak, then the white level." };
		r.action = [] {
			if (ps5::hdr::status() != "On")
			{
				ps5::sound::cue(ps5::sound::Cue::Refuse);
				os_notify("HDR is not on", 4000, ps5::hdr::status().c_str());
			}
			else
				openHdrCalibration();
		};
		video.rows.push_back(r);
	}
	cats.push_back(video);

	Category audio{ ICON_FA_VOLUME_HIGH, "Audio" };
	addOptions(audio, GameOption::Audio);
	audio.rows.push_back(toggle("Sound while fast-forwarding",
			"Play the game's sound during fast forward, quieter and in pieces. When disabled, fast forward is silent.",
			ps5::FastForwardSound));
	cats.push_back(audio);

	Category controls{ ICON_FA_GAMEPAD, "Controls" };
	addOptions(controls, GameOption::Controls);
	{
		Row r{ Row::Action, "Controller profiles",
				"Four built-in profiles and four of your own. Set whether the right stick is the mouse, and what each button, trigger and left-stick direction does." };
		r.action = [] { openBinds(); };
		controls.rows.push_back(r);
	}
	{
		Row r{ Row::Action, "Restore the default layout", "Restore the standard layout for console games, and the original button order for arcade games." };
		r.action = [] {
			for (int i = 0; i < GamepadDevice::GetGamepadCount(); i++)
				if (auto p = GamepadDevice::GetGamepad(i); p && p->api_name() == "PS5")
				{
					p->resetMappingToDefault(::settings.platform.isArcade(), true);
					p->save_mapping();
				}
			os_notify("Controller layout restored", 2000);
		};
		controls.rows.push_back(r);
	}
	{
		Row r{ Row::Info, "Controllers",
				"Another player joins by pressing the PS button on a second DualSense." };
		r.info = [] {
			const std::string usb = ps5::usb::text();
			return ps5::pad::portsText() + (usb.empty() ? "" : "; USB " + usb);
		};
		controls.rows.push_back(r);
	}
	{
		Row r{ Row::Toggle, "Light bar in the player's colour",
				"Blue for player 1, red for 2, green for 3, pink for 4. When disabled, the console's own colour is used." };
		r.get = [] { return ps5::options().lightBar ? 1 : 0; };
		r.set = [](int v) { ps5::options().lightBar = v != 0; ps5::saveOptions(); };
		controls.rows.push_back(r);
	}
	{
		// PlayStation Move and Navigation controllers through Move Management (ps5_pad.cpp).
		Row r{ Row::Toggle, "PlayStation Move",
				"Use PS Move and Navigation controllers that Move Management (a separate payload, by REXCRAFT88) has connected: each player's are a controller of their own on that player's port, and in a light-gun game the Move aims by turning it (SELECT puts the aim back in the middle). Start Move Management first and assign the controllers to players there. Experimental; not tested on a console yet." };
		r.get = [] { return ps5::pad::PSMove ? 1 : 0; };
		r.set = [](int v) { ps5::pad::PSMove.set(v != 0); };
		controls.rows.push_back(r);
	}
	// The Sinden Lightgun, read by PSFlyCast itself over USB (ps5_sinden*.cpp,
	// docs/dev/sinden-lightgun.md). Nothing of it runs while it is Off.
	{
		Row r{ Row::Choice, "Sinden Lightgun",
				"Aim a player's light gun with a Sinden Lightgun plugged into the console. Its camera finds a white border drawn round the game's picture, and PSFlyCast works out where it points itself, without Sinden's software. The gun is also a controller of its own on that player's port, whose buttons can be set in Controller profiles. Leaves the sandbox at start, as USB drives do. Experimental; not tested on a console with a gun yet. Takes effect the next time PSFlyCast starts.",
				{ "Off", "Player 1", "Player 2" }, { 0, 1, 2 } };
		r.get = [] { return ps5::options().sinden; };
		r.set = [](int v) { ps5::options().sinden = std::clamp(v, 0, 2); ps5::saveOptions(); };
		r.restart = true;
		controls.rows.push_back(r);
	}
	{
		Row r{ Row::Slider, "Sinden Lightgun border",
				"How thick the white border round the game's picture is, in parts of the screen's height. The picture is made that much smaller, so none of it is covered. Thicker is easier for the gun's camera to find from far away. Shown only in a light-gun game while the gun is plugged in." };
		r.minValue = 1; r.maxValue = 8; r.step = 1; r.unit = "%";
		r.get = [] { return ps5::options().sindenBorder; };
		r.set = [](int v) { ps5::options().sindenBorder = std::clamp(v, 1, 8); ps5::saveOptions(); };
		controls.rows.push_back(r);
	}
	{
		Row r{ Row::Info, "Sinden Lightgun status",
				"What the gun and its camera do now: found or not, the camera's pictures a second, in how many of the last two seconds' pictures the screen was found, and where the gun points in the game's picture. The boot log's sinden lines say more." };
		r.info = [] {
			if (ps5::sinden::state() == ps5::sinden::State::Off)
				return std::string(ps5::options().sinden == 0 ? "Off" : "Off until PSFlyCast starts again");
			// The newest picture through the tracker, when no game's gun takes it.
			bool aimed = false;
			for (int port = 0; port < 4; port++)
				aimed = aimed || ps5::sinden::aims(port);
			if (!aimed)
				ps5::sinden::watchFrame();
			const ps5::sinden::Status st = ps5::sinden::status();
			std::string text = ps5::sinden::stateName(st.state);
			if (st.state == ps5::sinden::State::Streaming)
			{
				const ps5::sinden::AimView& v = ps5::sinden::aimView();
				char line[160];
				snprintf(line, sizeof(line), ", %.0f a second; screen found in %d of %d", st.framesPerSecond, v.foundIn, v.seen);
				text += line;
				if (v.gameX >= 0)
				{
					snprintf(line, sizeof(line), "; aim %d, %d", v.gameX, v.gameY);
					text += line;
				}
			}
			else if (!st.why.empty())
				text += " (" + st.why + ")";
			return text;
		};
		controls.rows.push_back(r);
	}
	{
		Row r{ Row::Action, "Calibrate the Sinden Lightgun",
				"In a light-gun game, open the menu, aim the gun at the middle of the game's picture and choose this: its shots land where it points from then on, in every game, on top of the gun's own calibration (set with Sinden's software on a PC)." };
		r.action = [] {
			const ps5::sinden::AimView& v = ps5::sinden::aimView();
			if (!v.found || v.at < 0 || ps5::sinden::now() - v.at > 0.5)
			{
				os_notify("Sinden Lightgun: the screen is not in view. Aim at the middle of a light-gun game's picture.", 4000);
				return;
			}
			// The aim before the title's calibration, in ten-thousandths of the picture (two a unit of -1 to 1).
			ps5::options().sindenOffsetX = std::clamp((int)std::lround(-v.rawX * 5000.f), -2000, 2000);
			ps5::options().sindenOffsetY = std::clamp((int)std::lround(-v.rawY * 5000.f), -2000, 2000);
			ps5::saveOptions();
			ps5::diag::mark("sinden: calibrated: the title's %d, %d (the aim was %.3f, %.3f)", ps5::options().sindenOffsetX,
					ps5::options().sindenOffsetY, v.rawX, v.rawY);
			os_notify("Sinden Lightgun calibrated", 2000);
		};
		controls.rows.push_back(r);
	}
	{
		Row r{ Row::Action, "Reset the Sinden Lightgun calibration", "Back to the gun's own calibration only." };
		r.action = [] {
			ps5::options().sindenOffsetX = 0;
			ps5::options().sindenOffsetY = 0;
			ps5::saveOptions();
			ps5::diag::mark("sinden: the title's calibration taken away");
			os_notify("Sinden Lightgun calibration reset", 2000);
		};
		controls.rows.push_back(r);
	}
	{
		Row r{ Row::Toggle, "Vibration in the menus",
				"A short buzz when a game starts and when something cannot be done." };
		r.get = [] { return ps5::options().menuVibration ? 1 : 0; };
		r.set = [](int v) { ps5::options().menuVibration = v != 0; ps5::saveOptions(); };
		controls.rows.push_back(r);
	}
	{
		Row r{ Row::Toggle, "Circle confirms",
				"Circle chooses and Cross goes back, in PSFlyCast's menus only. The games' own buttons stay as they are." };
		r.get = [] { return ps5::options().circleConfirms ? 1 : 0; };
		r.set = [](int v) { ps5::options().circleConfirms = v != 0; ps5::saveOptions(); };
		controls.rows.push_back(r);
	}
	{
		Row r{ Row::Toggle, "USB keyboard and mouse",
				"Use a USB keyboard and mouse plugged into the console, in the ports after the controllers. Takes effect when a game starts." };
		r.get = [] { return ps5::options().usbInput ? 1 : 0; };
		r.set = [](int v) { ps5::options().usbInput = v != 0; ps5::saveOptions(); };
		controls.rows.push_back(r);
	}
	const char *layout[][2] = {
		{ "Cross / Circle / Square / Triangle", "A / B / X / Y" },
		{ "L2 / R2", "Analog triggers" },
		{ "L1 / R1", "Z / C" },
		{ "OPTIONS", "Start" },
		{ "Left stick / Right stick", "Analog stick / second stick" },
		{ "L3 / R3 (arcade)", "Insert coin / Service" },
		{ "Touch pad", "Quick menu" },
	};
	for (const auto& l : layout)
	{
		Row r{ Row::Info, l[0], "" };
		const std::string v = l[1];
		r.info = [v] { return v; };
		controls.rows.push_back(r);
	}
	cats.push_back(controls);

	Category system{ ICON_FA_MICROCHIP, "System" };
	addOptions(system, GameOption::System);
	{
		Row r{ Row::Toggle, "Rewind",
				"Keep the last three minutes of play, so the quick menu's Rewind can go back into them. Experimental." };
		r.get = [] { return ps5::options().rewind ? 1 : 0; };
		r.set = [](int v) {
			ps5::options().rewind = v != 0;
			ps5::saveOptions();
			ps5::rewind::setEnabled(v != 0);
		};
		system.rows.push_back(r);
	}
	system.rows.push_back(choice("Fast forward speed",
			"How fast fast forward runs the game, in times its normal speed. Unlimited runs it as fast as the display takes its frames.",
			{ "2x", "3x", "4x", "6x", "8x", "Unlimited" }, { 2, 3, 4, 6, 8, 0 }, ps5::FastForwardSpeed));
	{
		Row r{ Row::Toggle, "Keep memory cards in sync with the network share",
				"When PSFlyCast starts and when you quit a game, the memory cards here and in PSFlyCast/Memory cards on the first share in network.cfg are made the same, both ways: a card changed on one side goes to the other; one changed on both keeps the newer, and the other is put in an \"older\" folder on its side (data/older memory cards here, .older on the share). Another console syncing with the same share gets the same cards." };
		r.get = [] { return ps5::smb::CardBackup ? 1 : 0; };
		r.set = [](int v) { ps5::smb::CardBackup.set(v != 0); };
		system.rows.push_back(r);
	}
	{
		Row r{ Row::Action, "Sync memory cards now", "Make the memory cards here and on the share the same now. The share needs write access." };
		r.info = [] { return cardBackupResult(); };
		r.action = [] {
			if (game_started)
			{
				ps5::sound::cue(ps5::sound::Cue::Refuse);
				os_notify("Quit the game first", 4000, "Its memory cards are in use while it is loaded");
			}
			else
				startCardBackup(true);
		};
		system.rows.push_back(r);
	}
	{
		Row r{ Row::Action, "Memory cards", "Manage the saves on each memory card: copy them to another card, delete them, or import and export them as files." };
		r.action = [] {
			// Flycast holds a loaded game's cards open: changed under it, its saves would be lost.
			if (game_started)
			{
				ps5::sound::cue(ps5::sound::Cue::Refuse);
				os_notify("Quit the game first", 4000, "Its memory cards are in use while it is loaded");
			}
			else
				openCards();
		};
		system.rows.push_back(r);
	}
	// The graphics driver and the display queue (Crux2's lessons on the same
	// driver; ps5_main.cpp and vulkan_context.cpp). Off and the driver's own
	// until the console has shown what they do for PSFlyCast.
	system.rows.push_back(heading("PlayStation 5"));
	{
		Row r{ Row::Toggle, "Graphics driver on its own thread",
				"Record graphics commands on a separate driver thread, which made a heavy scene in Crux2 20% faster. Experimental. Takes effect the next time PSFlyCast starts." };
		r.get = [] { return ps5::options().threadedRecording ? 1 : 0; };
		r.set = [](int v) { ps5::options().threadedRecording = v != 0; ps5::saveOptions(); };
		r.restart = true;
		system.rows.push_back(r);
	}
	{
		Row r{ Row::Slider, "GPU wait: spin",
				"How long a wait for the GPU keeps checking before it sleeps. 1500 is the driver's default. Takes effect the next time PSFlyCast starts." };
		r.minValue = 0; r.maxValue = 5000; r.step = 250; r.unit = " us";
		r.get = [] { return ps5::options().gpuWaitSpinUs; };
		r.set = [](int v) { ps5::options().gpuWaitSpinUs = std::clamp(v, 0, 10000); ps5::saveOptions(); };
		r.restart = true;
		system.rows.push_back(r);
	}
	{
		Row r{ Row::Slider, "GPU wait: sleep",
				"The longest that wait then sleeps between checks. 1000 is the driver's default. Takes effect the next time PSFlyCast starts." };
		r.minValue = 100; r.maxValue = 4000; r.step = 100; r.unit = " us";
		r.get = [] { return ps5::options().gpuWaitSleepUs; };
		r.set = [](int v) { ps5::options().gpuWaitSleepUs = std::clamp(v, 100, 10000); ps5::saveOptions(); };
		r.restart = true;
		system.rows.push_back(r);
	}
	{
		Row r{ Row::Toggle, "Short display queue",
				"Keep at most two frames waiting for the screen while a game keeps up, so the picture follows the controls more closely. Needs this build's graphics driver. Experimental." };
		r.get = [] { return ps5::options().shortQueue ? 1 : 0; };
		r.set = [](int v) { ps5::options().shortQueue = v != 0; ps5::saveOptions(); };
		system.rows.push_back(r);
	}
	{
		Row r{ Row::Toggle, "Sound and controls first",
				"Run sound and the interface ahead of the emulator, and background jobs such as covers and disc reads after it. Experimental. Takes effect the next time PSFlyCast starts." };
		r.get = [] { return ps5::ThreadPriorities ? 1 : 0; };
		r.set = [](int v) { ps5::ThreadPriorities.set(v != 0); SaveSettings(); };
		r.restart = true;
		system.rows.push_back(r);
	}
	{
		Row r{ Row::Toggle, "Threads on cores of their own",
				"Run the emulator, the renderer and the graphics driver each on a processor core of its own, and everything else on the cores left over. Takes effect the next time PSFlyCast starts." };
		r.get = [] { return ps5::ThreadLayout ? 1 : 0; };
		r.set = [](int v) { ps5::ThreadLayout.set(v != 0); SaveSettings(); };
		r.restart = true;
		system.rows.push_back(r);
	}
	{
		Row r{ Row::Toggle, "Graphics driver on a core of its own",
				"With threads on cores of their own and the graphics driver on its own thread: the driver's thread gets a core to itself instead of sharing the renderer's. Takes effect the next time PSFlyCast starts." };
		r.get = [] { return ps5::DriverOwnCore ? 1 : 0; };
		r.set = [](int v) { ps5::DriverOwnCore.set(v != 0); SaveSettings(); };
		r.restart = true;
		system.rows.push_back(r);
	}
	system.rows.push_back(heading("Logs"));
	{
		Row r{ Row::Toggle, "Write logs",
				"The boot log (flycast-boot.log: each start-up step and a crash report, to send with a problem) and Flycast's own log. Off writes no log file at all, and a crash leaves no report. Takes effect the next time PSFlyCast starts." };
		r.get = [] { return ps5::options().logs ? 1 : 0; };
		r.set = [](int v) { ps5::options().logs = v != 0; ps5::saveOptions(); };
		r.restart = true;
		system.rows.push_back(r);
	}
	{
		Row r{ Row::Choice, "Keep logs",
				"A USB drive keeps the logs' writes off the console's internal drive. It needs USB Drives on (Settings > Games and Saves) and a drive that can be written to; with none, PSFlyCast's folder is used. The logs are then in PSFlyCast/logs on the drive. Takes effect the next time PSFlyCast starts.",
				{ "In PSFlyCast's folder", "On a USB drive" }, { 0, 1 } };
		r.get = [] { return ps5::options().logPlace; };
		r.set = [](int v) { ps5::options().logPlace = std::clamp(v, 0, 1); ps5::saveOptions(); };
		r.restart = true;
		system.rows.push_back(r);
	}
	{
		Row r{ Row::Choice, "Save logs to the drive",
				"How often the boot log is forced onto the drive. Lines always reach the file within a moment; only a console that stops outright can lose what came after the last save. The first 30 seconds of a start and of each game are always every 2 seconds. Less often means fewer writes to the drive. Kept in memory writes no boot log at all until something goes wrong (a crash, a game that does not start) or Write the log now is chosen; a console that stops outright then leaves none. Takes effect the next time PSFlyCast starts.",
				{ "Every 2 seconds", "Every 15 seconds", "When PSFlyCast ends", "Kept in memory" }, { 0, 1, 2, 3 } };
		r.get = [] { return ps5::options().logSync; };
		r.set = [](int v) { ps5::options().logSync = std::clamp(v, 0, 3); ps5::saveOptions(); };
		r.restart = true;
		system.rows.push_back(r);
	}
	{
		Row r{ Row::Action, "Write the log now",
				"With the boot log kept in memory: write it to the drive now, and from then on for this run, to send with a problem." };
		r.info = [] { return std::string(ps5::diag::inMemory() ? "In memory" : "On the drive"); };
		r.action = [] {
			if (ps5::diag::keep("it was asked for in Settings"))
				os_notify("The boot log is written", 2500);
			else
				os_notify(ps5::diag::enabled() ? "The boot log is on the drive already" : "Logs are off", 2500);
		};
		system.rows.push_back(r);
	}
	{
		Row r{ Row::Info, "Boot log", "Where this run's boot log is." };
		r.info = [] {
			if (!ps5::diag::enabled())
				return std::string("Off");
			const std::string& path = ps5::diag::logPath();
			return path.empty() ? std::string("Not open") : path;
		};
		system.rows.push_back(r);
	}
	cats.push_back(system);

	// Playing with someone else: Flycast's netplay (GGPO), and how a game's
	// own online mode reaches the internet.
	Category online{ ICON_FA_GLOBE, "Online" };
	{
		Row r{ Row::Choice, "Netplay",
				"Enable networking using GGPO: two players in one game, each on their own console or PC. Each side waits for the other.",
				{ "Off", "Host: player 1", "Join: player 2" }, { 0, 1, 2 } };
		r.get = [] { return !config::GGPOEnable ? 0 : config::ActAsServer ? 1 : 2; };
		r.set = [](int v) {
			config::GGPOEnable.set(v != 0);
			if (v != 0)
			{
				// One kind of link at a time.
				config::ActAsServer.set(v == 1);
				config::NetworkEnable.set(false);
				config::BattleCableEnable.set(false);
			}
		};
		online.rows.push_back(r);
	}
	{
		Row r{ Row::Action, "Other player", "Your peer IP address. Each player enters the other's." };
		r.info = [] { return otherPlayerText(); };
		r.action = [] { openAddress(); };
		online.rows.push_back(r);
	}
	{
		Row r{ Row::Slider, "Input delay", "Sets Frame Delay, advisable for sessions with ping >100 ms. 0 to 2 is enough on a home network." };
		r.minValue = 0; r.maxValue = 20; r.step = 1; r.unit = " frames";
		r.get = [] { return (int)config::GGPODelay.get(); };
		r.set = [](int v) { config::GGPODelay.set(v); };
		online.rows.push_back(r);
	}
	{
		Row r{ Row::Choice, "Left stick in netplay",
				"How much of the left stick is sent to the other player in Dreamcast games. Both players must choose the same.",
				{ "Not sent", "Left and right", "Every direction" }, { 0, 1, 2 } };
		r.get = [] { return (int)config::GGPOAnalogAxes.get(); };
		r.set = [](int v) { config::GGPOAnalogAxes.set(v); };
		online.rows.push_back(r);
	}
	{
		Row r{ Row::Info, "This console", "The address the other player enters. From outside your home, they use your router's address, UDP port 19713." };
		r.info = [] {
			const std::string own = ps5::net::localAddress();
			return own.empty() ? std::string("Not connected") : own + ", UDP port " + std::to_string(NetplayPort);
		};
		online.rows.push_back(r);
	}
	{
		Row r{ Row::Info, "Both players need",
				"A Dreamcast game also needs the same save state on both, as <game>.state.net in data/savestates." };
		r.info = [] { return std::string("The same game file and BIOS"); };
		online.rows.push_back(r);
	}
	{
		Row r{ Row::Toggle, "Open the router's port (UPnP)",
				"Automatically configure your network router for netplay. When disabled, forward UDP port 19713 to this console yourself." };
		r.get = [] { return config::EnableUPnP ? 1 : 0; };
		r.set = [](int v) { config::EnableUPnP.set(v != 0); };
		online.rows.push_back(r);
	}
	{
		Row r{ Row::Action, "Name online", "The name a game's own online mode signs in with, typed on the console's keyboard." };
		r.info = [] { return config::ISPUsername.get().empty() ? std::string("The console's own") : config::ISPUsername.get(); };
		r.action = [] { openKeyboard(KeyboardName, "Name online", "Letters and numbers, no spaces", config::ISPUsername.get(), 28); };
		online.rows.push_back(r);
	}
	{
		Row r{ Row::Choice, "Dreamcast online",
				"How a game's own online mode connects: the modem or the Broadband Adapter (BBA), through the DCNet cloud service or directly.",
				{ "Modem, through DCNet", "Broadband adapter, through DCNet", "Modem, direct", "Broadband adapter, direct" },
				{ 0, 1, 2, 3 } };
		r.get = [] { return (config::UseDCNet ? 0 : 2) + (config::EmulateBBA ? 1 : 0); };
		r.set = [](int v) { config::UseDCNet.set(v < 2); config::EmulateBBA.set((v & 1) != 0); };
		online.rows.push_back(r);
	}
	cats.push_back(online);

	// RetroAchievements: Flycast's own support for the site (core/achievements).
	Category trophies{ ICON_FA_TROPHY, "Achievements" };
	{
		Row r{ Row::Toggle, "RetroAchievements",
				"Track your game achievements using RetroAchievements.org. Requires an account on the site." };
		r.get = [] { return config::EnableAchievements ? 1 : 0; };
		r.set = [](int v) { config::EnableAchievements.set(v != 0); };
		trophies.rows.push_back(r);
	}
	{
		Row r{ Row::Action, "Account", "Sign in with the console's keyboard. Only a login token from the site is kept, not the password." };
		r.info = [] { return accountText(); };
		r.action = [] {
			if (config::EnableAchievements)
				openAccount();
			else
			{
				ps5::sound::cue(ps5::sound::Cue::Refuse);
				os_notify("Turn RetroAchievements on first", 3000);
			}
		};
		trophies.rows.push_back(r);
	}
	{
		Row r{ Row::Info, "Mode", "Save states, cheats, rewind and fast forward stay available. Hardcore mode is not offered." };
		r.info = [] { return std::string("Softcore"); };
		trophies.rows.push_back(r);
	}
	{
		Row r{ Row::Info, "In a game", "Achievements are shown over the game as they are earned." };
		r.info = [] { return std::string("The quick menu lists its achievements"); };
		trophies.rows.push_back(r);
	}
	// From PSSwanStation and Crux2 (ps5_notify.h): an unlock as the console's own trophy notification.
	{
		Row r{ Row::Toggle, "Use System Trophy Notifications",
				"Announces unlocked achievements as the console's trophy notifications, with the badge, the points and the trophy sound, and another when every achievement of a game is earned. It follows the console's own settings for trophy notifications. When disabled, or when the console does not let PSFlyCast post one, the notices are shown over the game. Not tested on a console yet." };
		r.get = [] { return ps5::TrophyNotifications ? 1 : 0; };
		r.set = [](int v) { ps5::TrophyNotifications.set(v != 0); };
		r.info = [] {
			const int state = ps5::notify::state();
			return std::string(!ps5::TrophyNotifications ? "" : state == 1 ? "Reaching the console"
					: state == 0 ? "Not available: notices over the game" : "");
		};
		trophies.rows.push_back(r);
	}
	cats.push_back(trophies);

	Category look{ ICON_FA_PALETTE, "Interface" };
	{
		auto option = [](const char *label, const char *desc, std::vector<std::string> names, int& value) {
			Row r{ Row::Choice, label, desc, std::move(names) };
			for (int i = 0; i < (int)r.choices.size(); i++)
				r.values.push_back(i);
			int *at = &value;
			r.get = [at] { return std::clamp(*at, 0, 64); };
			r.set = [at](int v) { *at = v; ps5::saveOptions(); };
			return r;
		};
		std::vector<std::string> skinNames, accentNames, backNames{ "The skin's own" };
		for (const Skin& one : skins)
			skinNames.push_back(one.name);
		for (const Accent& one : accents)
			accentNames.push_back(one.name);
		for (const char *name : backdropNames)
			backNames.push_back(name);
		look.rows.push_back(option("Skin", "The colours of every screen, and the animation behind them. Midnight is the default.",
				skinNames, ps5::options().skin));
		look.rows.push_back(option("Accent colour", "The colour of focused and enabled items.", accentNames, ps5::options().accent));
		look.rows.push_back(option("Background", "What is shown behind the screens: a still picture, or one of six animations.",
				backNames, ps5::options().backdrop));
		look.rows.push_back(option("Motion",
				"All: animated background, sliding screens and rising cards. Less: fades only. None: no animation.",
				{ "All", "Less", "None" }, ps5::options().motion));
		Row size{ Row::Choice, "Interface size",
				"Adjust the size of UI elements and fonts. Larger sizes show fewer rows on a screen.",
				{ "70%", "80%", "90%", "100%", "110%", "120%", "130%" } };
		size.values = { 0, 1, 2, 3, 4, 5, 6 };
		size.get = [] { return (std::clamp(ps5::options().uiScale, 70, 130) - 70) / 10; };
		size.set = [](int v) { ps5::options().uiScale = 70 + 10 * std::clamp(v, 0, 6); ps5::saveOptions(); };
		look.rows.push_back(size);
		Row contrast{ Row::Toggle, "High contrast", "Use a black background and brighter grey text." };
		contrast.get = [] { return ps5::options().highContrast ? 1 : 0; };
		contrast.set = [](int v) { ps5::options().highContrast = v != 0; ps5::saveOptions(); };
		look.rows.push_back(contrast);
		Row blind{ Row::Toggle, "Colour-blind safe colours", "Use blue and orange instead of green and red where colour tells things apart." };
		blind.get = [] { return ps5::options().colourBlind ? 1 : 0; };
		blind.set = [](int v) { ps5::options().colourBlind = v != 0; ps5::saveOptions(); };
		look.rows.push_back(blind);
		look.rows.push_back(option("Start-up animation",
				"The animation shown when PSFlyCast starts. Random picks a different one each time. Press any button to skip it.",
				std::vector<std::string>(std::begin(splashChoices), std::end(splashChoices)), ps5::options().splash));
		Row sound{ Row::Toggle, "Start-up sound",
				"Play sounds/startup.wav from the title's folder with the start-up animation. A WAV file of your own can replace it." };
		sound.get = [] { return ps5::options().splashSound ? 1 : 0; };
		sound.set = [](int v) { ps5::options().splashSound = v != 0; ps5::saveOptions(); };
		look.rows.push_back(sound);
		Row menu{ Row::Toggle, "Menu sounds", "Play a soft sound when moving, selecting, going back and changing tab." };
		menu.get = [] { return ps5::options().menuSounds ? 1 : 0; };
		menu.set = [](int v) { ps5::options().menuSounds = v != 0; ps5::saveOptions(); };
		look.rows.push_back(menu);
		look.rows.push_back(choice("OLED care",
				"Shift the picture and interface a few pixels in a slow loop so nothing stays lit in one place. With dim, the library also darkens after two idle minutes.",
				{ "Off", "Pixel shift", "Pixel shift + dim when idle" }, { 0, 1, 2 }, ps5::OledCare));
		Row videos{ Row::Choice, "Game videos",
				"Play a game's video in place of its cover in the library, when one is found in a videos folder beside the games. Silent plays it without sound.",
				{ "Off", "Silent", "Quiet", "Medium", "Loud" }, { 0, 1, 2, 3, 4 } };
		videos.get = [] {
			if (!ps5::GameVideos)
				return 0;
			const int v = ps5::GameVideoVolume;
			return v <= 0 ? 1 : v <= 25 ? 2 : v <= 50 ? 3 : 4;
		};
		videos.set = [](int v) {
			ps5::GameVideos.set(v > 0);
			static const int volumes[] = { 0, 0, 25, 50, 100 };
			if (v > 0)
				ps5::GameVideoVolume.set(volumes[std::clamp(v, 0, 4)]);
		};
		look.rows.push_back(videos);
	}
	cats.push_back(look);

	Category storage{ ICON_FA_FOLDER_OPEN, "Library" };
	storage.rows.push_back(heading("Games"));
	{
		Row r{ Row::Action, "Scan for games", "Look for new games in the games folder, on USB drives and on the network share." };
		r.action = [] {
			scanner().refresh();
			ps5::rescanUsb();
			scannedCount = (size_t)-1;
			scanNetwork();
			os_notify("Scanning for games", 2000);
		};
		storage.rows.push_back(r);
	}
	{
		Row r{ Row::Choice, "Open on", "The place PSFlyCast starts in: Home, with the game played last, or the Library.",
			{ "Home", "Library" }, { 0, 1 } };
		r.get = [] { return ps5::options().startPage; };
		r.set = [](int v) { ps5::options().startPage = v; ps5::saveOptions(); };
		storage.rows.push_back(r);
	}
	{
		Row r{ Row::Choice, "Library view", "Show the games as shelves, a compact grid or a list.",
			{ "Shelves", "Grid", "List" }, { 0, 1, 2 } };
		r.get = [] { return ps5::options().view; };
		r.set = [](int v) { ps5::options().view = v; ps5::saveOptions(); };
		storage.rows.push_back(r);
	}
	{
		Row r{ Row::Toggle, "Group the discs of a game",
			"Show a multi-disc game as one entry. It starts from the disc last played; Details lets you choose another." };
		r.get = [] { return ps5::options().groupDiscs ? 1 : 0; };
		r.set = [](int v) { ps5::options().groupDiscs = v != 0; ps5::saveOptions(); };
		storage.rows.push_back(r);
	}
	{
		Row r{ Row::Toggle, "Show hidden games",
			"List hidden games again, dimmed, so they can be restored from their details, under Manage." };
		r.get = [] { return ps5::options().showHidden ? 1 : 0; };
		r.set = [](int v) { ps5::options().showHidden = v != 0; ps5::saveOptions(); };
		storage.rows.push_back(r);
	}
	{
		Row r{ Row::Info, "Hidden games", "Hide a game from its details, under Manage. Hidden games appear in no list." };
		r.info = [] {
			return hiddenGames == 0 ? std::string("None") : std::to_string(hiddenGames) + (hiddenGames == 1 ? " game" : " games");
		};
		storage.rows.push_back(r);
	}
	storage.rows.push_back(heading("Covers"));
	{
		Row r{ Row::Toggle, "Download covers and descriptions",
			"Fetch box art from the libretro thumbnails collection, and descriptions and release dates from TheGamesDB.net." };
		r.get = [] { return ps5::options().covers ? 1 : 0; };
		r.set = [](int v) {
			ps5::options().covers = v != 0;
			ps5::saveOptions();
			config::FetchBoxart.set(v != 0);
		};
		storage.rows.push_back(r);
	}
	storage.rows.push_back(heading("USB drives"));
	{
		Row r{ Row::Toggle, "USB drives",
			"Show a USB tab for games in a flycast or dreamcast folder on a USB drive. Requires elfldr." };
		r.restart = true;
		r.get = [] { return ps5::options().usb ? 1 : 0; };
		r.set = [](int v) { ps5::options().usb = v != 0; ps5::saveOptions(); };
		storage.rows.push_back(r);
	}
	{
		Row r{ Row::Info, "USB game folders", "" };
		r.info = [] {
			if (!ps5::options().usb)
				return std::string("Off");
			if (!ps5::elevated)
				return std::string("No access (is elfldr running?)");
			if (ps5::usbDirs.empty())
				return std::string("None found");
			std::string all;
			for (const std::string& dir : ps5::usbDirs)
				all += (all.empty() ? "" : ", ") + dir;
			return all;
		};
		storage.rows.push_back(r);
	}
	storage.rows.push_back(heading("USB CD or DVD drive"));
	{
		Row r{ Row::Toggle, "USB disc drive",
			"Show a Disc Drive tab for a Dreamcast disc in a USB CD or DVD drive. Requires elfldr." };
		r.restart = true;
		r.get = [] { return ps5::options().discDrive ? 1 : 0; };
		r.set = [](int v) { ps5::options().discDrive = v != 0; ps5::saveOptions(); };
		storage.rows.push_back(r);
	}
	{
		Row r{ Row::Choice, "Disc drive speed",
			"Quiet reads at 8x, Normal at 24x, Maximum as fast as the drive can. The drive slows down by itself when a read fails.",
			{ "Quiet", "Normal", "Maximum" }, { 0, 1, 2 } };
		r.get = [] { return ps5::options().discSpeed; };
		r.set = [](int v) { ps5::options().discSpeed = v; ps5::saveOptions(); };
		storage.rows.push_back(r);
	}
	storage.rows.push_back(heading("Network"));
	{
		Row r{ Row::Toggle, "Load network games into memory",
			"Read the whole game into memory before it starts, so the NAS can sleep. When disabled, the game is streamed while you play." };
		r.get = [] { return ps5::options().ramCache ? 1 : 0; };
		r.set = [](int v) { ps5::options().ramCache = v != 0; ps5::saveOptions(); };
		storage.rows.push_back(r);
	}
	{
		Row r{ Row::Toggle, "Large network buffers",
			"Ask the console for 4 MB send and receive buffers on a network share's connection, where its small default limits a read to about 18 MB/s. Applies to connections made from now on. Turn it off if a share misbehaves." };
		r.get = [] { return ps5::options().netBuffers ? 1 : 0; };
		r.set = [](int v) { ps5::options().netBuffers = v != 0; ps5::saveOptions(); };
		storage.rows.push_back(r);
	}
	{
		Row r{ Row::Info, "Network folders", "SMB shares, as used by Windows file sharing and most NAS devices. Added here and saved in network.cfg." };
		r.info = [] {
			const auto& folders = ps5::smb::gameFolders();
			if (folders.empty())
				return std::string("None");
			return std::to_string(folders.size());
		};
		storage.rows.push_back(r);
	}
	for (const std::string& folder : ps5::smb::gameFolders())
	{
		Row r{ Row::Info, folder.substr(6), "" };
		r.info = [] { return std::string(); };
		storage.rows.push_back(r);
	}
	{
		// The SMB servers on the network, looked for in the background (ps5::smb::findServers, as
		// OGBox does it); each found is a row that opens the keyboard with its address typed.
		Row r{ Row::Action, "Find servers on the network",
				"Look for computers and NAS devices that share folders on this network. Each one found is listed below; choose it to add one of its folders." };
		r.info = [] {
			std::lock_guard<std::mutex> lock(foundServers.mutex);
			if (foundServers.running)
				return std::string("Looking\xE2\x80\xA6");
			if (!foundServers.done)
				return std::string();
			return foundServers.list.empty() ? std::string("None found") : std::to_string(foundServers.list.size()) + " found";
		};
		r.action = [] {
			{
				std::lock_guard<std::mutex> lock(foundServers.mutex);
				if (foundServers.running)
					return;
				foundServers.running = true;
			}
			std::thread([] {
				std::vector<ps5::smb::FoundServer> list = ps5::smb::findServers();
				std::lock_guard<std::mutex> lock(foundServers.mutex);
				foundServers.list = std::move(list);
				foundServers.running = false;
				foundServers.done = true;
				rebuildCategories = true;
			}).detach();
		};
		storage.rows.push_back(r);
	}
	{
		std::vector<ps5::smb::FoundServer> list;
		{
			std::lock_guard<std::mutex> lock(foundServers.mutex);
			list = foundServers.list;
		}
		for (const ps5::smb::FoundServer& server : list)
		{
			Row r{ Row::Action, "Add a folder on " + (server.name.empty() ? server.ip : server.name),
					"Type the share and the folder after the address, for example " + server.ip + "/Games/Dreamcast." };
			r.info = [ip = server.ip] { return ip; };
			r.action = [ip = server.ip] {
				const std::string example = ip + "/Games/Dreamcast";
				openKeyboard(KeyboardNetPath, "Network folder: server/share/folder", example.c_str(), ip + "/", 200);
			};
			storage.rows.push_back(r);
		}
	}
	{
		Row r{ Row::Action, "Add a network folder",
				"Enter server/share/folder with the server's IP address, for example 192.168.1.10/Games/Dreamcast. The folder and its subfolders are scanned for games." };
		r.action = [] {
			openKeyboard(KeyboardNetPath, "Network folder: server/share/folder", "192.168.1.10/Games/Dreamcast", "", 200);
		};
		storage.rows.push_back(r);
	}
	for (size_t i = 0; i < ps5::smb::gameFolders().size(); i++)
	{
		Row r{ Row::Action, "Remove " + ps5::smb::gameFolders()[i].substr(6), "Remove this folder from the list. The games themselves are not deleted." };
		r.action = [i] {
			const std::string gone = ps5::smb::removeFolder(i);
			if (!gone.empty())
			{
				os_notify("Network folder removed", 3000, gone.substr(6).c_str());
				rebuildCategories = true;
				scannedCount = (size_t)-1;
				scanNetwork();
			}
		};
		storage.rows.push_back(r);
	}
	{
		Row r{ Row::Action, "Network user", "The account for the folders above. Use guest with no password for an open share." };
		r.info = [] { return ps5::smb::user(); };
		r.action = [] {
			openKeyboard(KeyboardNetUser, "Network user", "guest", ps5::smb::user(), 64, ps5::ime::Kind::Name);
		};
		storage.rows.push_back(r);
	}
	{
		Row r{ Row::Action, "Network password", "Typed on the console's keyboard and saved in network.cfg in PSFlyCast's folder." };
		r.info = [] { return std::string(ps5::smb::hasPassword() ? "Set" : "None"); };
		r.action = [] {
			openKeyboard(KeyboardNetPassword, "Network password", "", "", 64, ps5::ime::Kind::Password);
		};
		storage.rows.push_back(r);
	}
	{
		Row r{ Row::Action, "Scan the network folders now", "Look for games again, and report a share that does not respond." };
		r.action = [] {
			ps5::smb::retryNow();
			scannedCount = (size_t)-1;
			scanNetwork();
			os_notify("Scanning the network folders", 2500);
		};
		storage.rows.push_back(r);
	}
	storage.rows.push_back(heading("Folders"));
	// Where each is now: the folder chosen in Folders where there is one (the first, where it is
	// written), else the one PSFlyCast has always had.
	for (const auto& [label, path] : std::vector<std::pair<std::string, std::string>>{
			{ "Games folder", shownRoot() + "games/" },
			{ "BIOS folder", ps5::folders::resolveNow(ps5::folders::Bios).use.front() + "/" },
			{ "Covers folder", ps5::folders::writeFolder(ps5::folders::Covers) + "/" },
			{ "Cheats folder", ps5::folders::resolveNow(ps5::folders::Cheats).use.front() + "/" },
			{ "Saves and states", ps5::folders::writeFolder(ps5::folders::States) + "/" },
			{ "Save files in and out", shownRoot() + "vmu/" } })
	{
		Row r{ Row::Info, label, "" };
		r.info = [path] { return path; };
		storage.rows.push_back(r);
	}
	storage.rows.push_back(heading("Free up space"));
	{
		Row r{ Row::Info, "Free space", "Free space on the console's disk, where PSFlyCast keeps its files." };
		r.info = [] { return spaceNow().freeText; };
		storage.rows.push_back(r);
	}
	for (const auto& [label, desc, which] : std::vector<std::tuple<std::string, std::string, int>>{
			{ "Unpacked archives", "Disc images extracted from zip, 7z and rar archives to play them. They are extracted again when needed.", 0 },
			{ "Shader cache", "Compiled shaders. Games compile them again as they run, and may stutter for a few minutes.", 1 },
			{ "Log files", "Logs PSFlyCast wrote while running. Useful for troubleshooting, not needed to play.", 2 } })
	{
		Row r{ Row::Action, label, desc };
		const int w = which;
		r.info = [w] { return spaceNow().sizeText[w]; };
		r.action = [w, label] {
			ps5::archive::emptyFolder(spaceFolder(w));
			if (w == 1)
				::remove((ps5::rootDir + "data/vulkan_pipeline.cache").c_str());
			spaceNow(true);
			os_notify((label + " cleared").c_str(), 2500);
		};
		storage.rows.push_back(r);
	}
	cats.push_back(storage);
	cats.push_back(foldersCategory());

	Category about{ ICON_FA_CIRCLE_INFO, "About" };
	{
		// Which build this is, and a newer release when one was found.
		Row r{ Row::Action, "PSFlyCast", "" };
		r.info = [] {
			using ps5::update::Phase;
			const ps5::update::Status update = ps5::update::status();
			std::string build = ps5::update::thisBuild();
			if (update.phase == Phase::Available)
				build += "      " ICON_FA_CIRCLE_ARROW_UP "  Update: " + update.latest;
			else if (update.phase == Phase::Installed)
				build += "      " ICON_FA_CIRCLE_CHECK "  " + update.latest + " starts next time";
			return build;
		};
		r.action = [] { openUpdate(ps5::update::status().phase == ps5::update::Phase::Idle); };
		about.rows.push_back(r);
	}
	{
		Row r{ Row::Action, "Check for updates",
				"Check the project's GitHub page for a newer release, which PSFlyCast can then download and install." };
		r.action = [] { openUpdate(true); };
		about.rows.push_back(r);
	}
	{
		Row r{ Row::Action, "What's new",
				"What the last versions added, changed and fixed, newest first, from the notes in the title's folder." };
		r.action = [] { openWhatsNew(); };
		about.rows.push_back(r);
	}
	{
		Row r{ Row::Toggle, "Look for updates at start-up", "Release builds check GitHub once at start-up. When disabled, updates are only checked when you ask." };
		r.get = [] { return ps5::options().updateCheck ? 1 : 0; };
		r.set = [](int v) { ps5::options().updateCheck = v != 0; ps5::saveOptions(); };
		about.rows.push_back(r);
	}
	{
		Row r{ Row::Info, "Graphics", "" };
		r.info = [] { return std::string("Vulkan (RADV on PS5_Vulkan)"); };
		about.rows.push_back(r);
	}
	{
		// What the output really runs at: 119.88 Hz when the TV does it, else 59.94.
		Row r{ Row::Info, "Display", "" };
		r.info = [] {
			char mode[64];
			snprintf(mode, sizeof(mode), "%d x %d at %.2f Hz", ::settings.display.width, ::settings.display.height,
					::settings.display.refreshRate);
			return std::string(mode) + (ps5::variableRefresh ? ", variable refresh" : "");
		};
		about.rows.push_back(r);
	}
	{
		Row r{ Row::Info, "Dreamcast BIOS", "" };
		// Looked for once, when the list is made: it does not change while it shows.
		const bool found = ps5::games::biosFound();
		r.info = [found] {
			return std::string(found ? "Found in the bios folder"
					: "Built-in (put dc_boot.bin and dc_flash.bin in the bios folder)");
		};
		about.rows.push_back(r);
	}
	{
		Row r{ Row::Info, "Storage", "" };
		r.info = [] { return shownRoot(); };
		about.rows.push_back(r);
	}
	// What is in this build, and whose it is: the part on the left, its
	// source on the right.
	for (const auto& [part, whose] : std::vector<std::pair<const char *, const char *>>{
			{ "This port", "PSFlyCast, by Press5elect" },
			{ "Emulator", "Flycast, by flyinghead and contributors" },
			{ "Vulkan driver", "Mesa RADV: PS5_Vulkan and PS5_Mesa, by Mihawk-99" },
			{ "Title start-up and SDK", "ps5-payload-sdk, by John Tornblom, and Mihawk-99's fork of it" },
			{ "USB drive access", "ps5-native-app-boilerplate, by BlackBearReloaded" },
			{ "Keyboard, USB input, home sound", "After BlackBearReloaded's Prospero projects; ps5-at9-converter" },
			{ "Network shares", "libsmb2, by Ronnie Sahlberg" },
			{ "Build foundation", "PS5_VulkanTemplate, by Mihawk-99" },
			{ "Upscaling", "FidelityFX Super Resolution 1.0 and Contrast Adaptive Sharpening, by AMD; NVIDIA Image Scaling (MIT)" },
			{ "Texture upscaling", "RTE by Press5elect, from OGBox by Press5elect; Real-ESRGAN, by Xintao Wang (BSD)" },
			{ "Software renderer", "REFSW, by skmp, from nullDC-rust (MIT)" },
			{ "Achievements", "rcheevos, by RetroAchievements.org (MIT)" },
			{ "Cheats", "libretro-database (CC BY-SA 4.0)" },
			{ "Game patches", "Flycast widescreen and 60 FPS chart, by nexus382 and contributors" },
			{ "Covers", "libretro-thumbnails" },
			{ "Descriptions", "TheGamesDB, through Flycast's own scraper" } })
	{
		Row r{ Row::Info, part, "" };
		const std::string credit = whose;
		r.info = [credit] { return credit; };
		about.rows.push_back(r);
	}
	{
		Row r{ Row::Action, "Quit PSFlyCast", "Close the app." };
		r.action = [] { dc_exit(); };
		about.rows.push_back(r);
	}
	cats.push_back(about);
	for (Category& c : cats)
		for (Row& r : c.rows)
			r.from = c.name;
	return cats;
}

struct SettingsState
{
	std::vector<Category> cats;
	int cat = 0;
	int row = 0;
	bool inRows = false;
	float catAnim = 0, rowAnim = 0, scroll = 0;
	bool dirty = false;
	std::vector<std::string> restartFor;	// the settings changed that need PSFlyCast started again
	// The row highlight's place and height, on their way to the focused row's;
	// the category the rows were last drawn for, and when it changed.
	float rowY = 0, rowH = 76;
	int shownCat = -1;
	double catAt = 0;
	// The Settings for the running game only (from the quick menu's "Game
	// options"): its categories are in cats while they show; the place in the
	// Settings for every game is kept, for when they are opened again.
	bool forGame = false;
	int keptCat = 0, keptRow = 0;
	double allAsked = -10;			// Triangle was pressed once: pressed again, every option is as in Settings
	// The Settings home: the areas, which hold whole categories (nothing moves between them), the
	// search over every row, and the rows pinned. cats is what the area shows; all is everything.
	std::vector<Category> all;
	int area = -1;					// -1 the home, 0.. an area, 100 the pinned rows, 101 the search's results
	int homeFocus = 0;				// -1 the search bar, 0..6 the areas, 7 the pinned rows
	std::string query;
} st;

// The option of a row of the running game's Settings has a value of the
// game's own (one the Settings do not have).
bool ownValue(const Row& r)
{
	return r.game != nullptr && r.get() != settingsValue(*r.game);
}

std::string valueText(const Row& r)
{
	switch (r.kind)
	{
	case Row::Choice:
	{
		const int v = r.get();
		for (size_t i = 0; i < r.values.size(); i++)
			if (r.values[i] == v)
				return r.choices[i];
		// A game's value that is none of the choices (one Flycast gave it).
		return r.game != nullptr ? oddValue(*r.game, v) : std::to_string(v);
	}
	case Row::Slider:
		return std::to_string(r.get()) + r.unit;
	case Row::Info:
		return r.info();
	default:
		return "";
	}
}

void change(Row& r, int dir)
{
	switch (r.kind)
	{
	case Row::Toggle:
		r.set(r.get() ? 0 : 1);
		break;
	case Row::Choice:
	{
		const int v = r.get();
		int idx = 0;
		for (size_t i = 0; i < r.values.size(); i++)
			if (r.values[i] == v)
				idx = (int)i;
		idx = std::clamp(idx + dir, 0, (int)r.values.size() - 1);
		r.set(r.values[idx]);
		break;
	}
	case Row::Slider:
		r.set(std::clamp(r.get() + dir * r.step, r.minValue, r.maxValue));
		break;
	default:
		return;
	}
	if (r.restart && std::find(st.restartFor.begin(), st.restartFor.end(), r.label) == st.restartFor.end())
		st.restartFor.push_back(r.label);
	st.dirty = true;
}

// A heading is not a row to stop on: the focus goes to the nearest row after (dir 1) or before it.
int settle(const Category& cat, int row, int dir)
{
	const int n = (int)cat.rows.size();
	row = std::clamp(row, 0, std::max(0, n - 1));
	for (int i = row; i >= 0 && i < n; i += dir)
		if (cat.rows[i].kind != Row::Heading)
			return i;
	for (int i = row; i >= 0 && i < n; i -= dir)
		if (cat.rows[i].kind != Row::Heading)
			return i;
	return 0;
}

// ---- the Settings home: areas, search and pinned rows
//
// An area is a few of the categories as they were, shown together: no row moves into another
// category, so nothing can be lost between them (interface-inventory.py checks the labels). Any
// category an area does not name falls into the last, System.

constexpr int AreaHome = -1, AreaPinned = 100, AreaSearch = 101;

struct AreaDef
{
	const char *icon;
	const char *name;
	std::vector<const char *> categories;
	std::vector<const char *> summary;		// rows whose value the card shows, by label
};

const std::vector<AreaDef>& areaDefs()
{
	static const std::vector<AreaDef> defs = {
		{ ICON_FA_DISPLAY, "Picture", { "Video" }, { "Internal resolution", "Anti-aliasing" } },
		{ ICON_FA_VOLUME_HIGH, "Sound", { "Audio" }, { "Volume", "Menu sounds" } },
		{ ICON_FA_GAMEPAD, "Controls", { "Controls" }, { "Vibration", "PlayStation Move" } },
		{ ICON_FA_FOLDER_OPEN, "Games and saves", { "Library", "Folders" }, { "Open on", "Library view" } },
		{ ICON_FA_GLOBE, "Network", { "Online", "Achievements" }, { "Netplay", "RetroAchievements" } },
		{ ICON_FA_PALETTE, "Interface", { "Interface" }, { "Interface size", "OLED care" } },
		{ ICON_FA_MICROCHIP, "System", { "System", "About" }, { "Rewind", "Write logs" } },
	};
	return defs;
}

int areaOf(const std::string& category)
{
	const auto& defs = areaDefs();
	for (size_t i = 0; i < defs.size(); i++)
		for (const char *name : defs[i].categories)
			if (category == name)
				return (int)i;
	return (int)defs.size() - 1;
}

// A pinned row is known by its category and its label.
int pinId(const std::string& category, const std::string& label)
{
	unsigned hash = 2166136261u;
	for (const char c : category + "\x1f" + label)
		hash = (hash ^ (unsigned char)c) * 16777619u;
	return (int)(hash == 0 ? 1u : hash);
}

bool isPinned(const Row& r)
{
	if (r.from.empty())
		return false;
	const int id = pinId(r.from, r.label);
	for (const int pin : ps5::options().pins)
		if (pin == id)
			return true;
	return false;
}

// Pins the row, or takes it off; false when all the places are taken.
bool togglePin(const Row& r)
{
	if (r.from.empty())
		return true;
	const int id = pinId(r.from, r.label);
	int *pins = ps5::options().pins;
	for (int i = 0; i < ps5::Options::Pins; i++)
		if (pins[i] == id)
		{
			pins[i] = 0;
			ps5::saveOptions();
			return true;
		}
	for (int i = 0; i < ps5::Options::Pins; i++)
		if (pins[i] == 0)
		{
			pins[i] = id;
			ps5::saveOptions();
			return true;
		}
	return false;
}

std::string lowerText(std::string text)
{
	for (char& c : text)
		c = (char)tolower((unsigned char)c);
	return text;
}

// What st.cats is for the area: its categories, the pinned rows, or the rows a search found. At
// the home it is everything, so that nothing indexes an empty list.
void refilter()
{
	if (st.forGame)
		return;
	st.cats.clear();
	if (st.area >= 0 && st.area < (int)areaDefs().size())
	{
		for (const Category& c : st.all)
			if (areaOf(c.name) == st.area)
				st.cats.push_back(c);
	}
	else if (st.area == AreaPinned)
	{
		Category pinned{ ICON_FA_THUMBTACK, "Pinned" };
		for (const Category& c : st.all)
			for (const Row& r : c.rows)
				if (r.kind != Row::Heading && isPinned(r))
					pinned.rows.push_back(r);
		if (pinned.rows.empty())
			pinned.rows.push_back(Row{ Row::Info, "Nothing is pinned", "Press Triangle on a setting to pin it here, and on a pinned one to take it off." });
		st.cats.push_back(pinned);
	}
	else if (st.area == AreaSearch)
	{
		Category found{ ICON_FA_MAGNIFYING_GLASS, "Search" };
		std::vector<std::string> words;
		std::string word;
		for (const char c : lowerText(st.query) + " ")
			if (c == ' ')
			{
				if (!word.empty())
					words.push_back(word);
				word.clear();
			}
			else
				word += c;
		int shown = 0;
		for (const Category& c : st.all)
		{
			bool headed = false;
			for (const Row& r : c.rows)
			{
				if (r.kind == Row::Heading || shown >= 80)
					continue;
				const std::string hay = lowerText(r.label + " " + r.desc + " " + c.name);
				bool all = !words.empty();
				for (const std::string& w : words)
					all = all && hay.find(w) != std::string::npos;
				if (!all)
					continue;
				if (!headed)
				{
					found.rows.push_back(heading(c.name));
					headed = true;
				}
				found.rows.push_back(r);
				shown++;
			}
		}
		if (found.rows.empty())
			found.rows.push_back(Row{ Row::Info, "Nothing found", "No setting has all of those words in its name or its description." });
		st.cats.push_back(found);
	}
	else
		st.cats = st.all;
	st.cat = std::clamp(st.cat, 0, std::max(0, (int)st.cats.size() - 1));
	if (!st.cats.empty())
		st.row = std::clamp(st.row, 0, std::max(0, (int)st.cats[st.cat].rows.size() - 1));
}

void goHome()
{
	st.area = AreaHome;
	st.query.clear();
	st.inRows = false;
	refilter();
	st.cat = 0;
	st.row = 0;
	st.shownCat = -1;
}

void enterArea(int area)
{
	st.area = area;
	st.cat = 0;
	st.row = 0;
	st.scroll = 0;
	st.shownCat = -1;
	refilter();
	st.row = st.cats.empty() ? 0 : settle(st.cats[0], 0, 1);
	// An area of one category goes straight to its rows.
	st.inRows = st.cats.size() == 1;
}

const Row *rowByLabel(const std::string& label)
{
	for (const Category& c : st.all)
		for (const Row& r : c.rows)
			if (r.kind != Row::Heading && r.label == label)
				return &r;
	return nullptr;
}

std::string summaryValue(const Row& r)
{
	if (r.kind == Row::Toggle)
		return r.get() ? "On" : "Off";
	if (r.kind == Row::Action)
		return r.info ? r.info() : "";
	return valueText(r);
}

void leaveSettings()
{
	// What was changed is saved: for the running game's Settings, to its
	// section of emu.cfg (per-game config is on).
	const bool stored = st.forGame && !storedGame.id.empty();
	const GuiState from = storedGame.from;
	if (stored)
		config::setAutoSave(true);		// writes what was changed
	else if (st.dirty)
		SaveSettings();
	st.dirty = false;
	st.inRows = false;
	if (st.forGame)
	{
		storedGame = {};
		// Back to the Settings for every game, as they were, for the next time.
		st.forGame = false;
		st.cats.clear();
		st.cat = st.keptCat;
		st.row = st.keptRow;
		st.shownCat = -1;
	}
	// They open at the home again.
	st.area = AreaHome;
	st.query.clear();
	gui_setState(stored ? from : game_started ? GuiState::Commands : GuiState::Main);
}

// Opens the Settings for the running game (the quick menu's "Game options").
// A change is in effect at once (a few at the game's next start) and is kept
// for this game only: per-game config is on, so SaveSettings writes the
// game's section of emu.cfg, with an entry for each option that differs from
// the Settings. Circle and OPTIONS go back to the quick menu.
// With a game: for that one, which is not running, from its details; closed, they go back there.
void openGameSettings(const StoredGame& game = {})
{
	storedGame = game;
	if (game.id.empty())
		config::Settings::instance().setPerGameConfig(true);
	else
		config::setAutoSave(false);		// one write of emu.cfg for all that is changed
	if (!st.forGame)
	{
		st.keptCat = st.cat;
		st.keptRow = st.row;
	}
	st.forGame = true;
	st.cats = buildGameCategories();
	st.cat = 0;
	st.row = st.cats.empty() ? 0 : settle(st.cats[0], 0, 1);
	st.inRows = false;
	st.dirty = false;
	st.scroll = 0;
	st.shownCat = -1;
	st.allAsked = -10;
	gui_setState(GuiState::Settings);
}

// "Game options" of a game's details: the same screen as the quick menu's.
void openGameSettingsOf(const Game& g)
{
	if (game_started && ::settings.content.path == g.media.path)
		openGameSettings();
	else
		openGameSettings({ det.gameId, g.media.fileName, g.title, gui_state });
}

// The Settings home: a search bar, a card for each area with two of its values, and the pinned rows.
void settingsHome(ImDrawList *dl)
{
	const auto& defs = areaDefs();
	const int areas = (int)defs.size();
	const int cards = areas + 1;		// the last is the pinned rows
	const int cols = 4;
	int& f = st.homeFocus;
	f = std::clamp(f, -1, cards - 1);
	if (in.left && f > 0 && f % cols > 0) f--;
	if (in.right && f >= 0 && f % cols < cols - 1 && f < cards - 1) f++;
	if (in.down) f = f < 0 ? 0 : (f + cols < cards ? f + cols : f);
	if (in.up) f = f >= cols ? f - cols : -1;
	if (in.triangle || (in.accept && f < 0))
		openKeyboard(KeyboardSettings, "Search the settings", "A setting's name, or what it does", st.query, 40);
	else if (in.accept)
		enterArea(f == areas ? AreaPinned : f);
	if (in.back)
		leaveSettings();
	if (in.square && !st.restartFor.empty())
	{
		ps5::restartOnExit = true;
		dc_exit();
	}
	// OPTIONS, which opened the Settings, closes them from anywhere in them.
	if (in.options && gui_state == GuiState::Settings)
		leaveSettings();
	if (gui_state != GuiState::Settings)
	{
		endScreen();
		return;
	}

	const float e = entered(200);
	const Layer content = beginLayer(dl);
	text(dl, bold(), 54, 96, 140, col::text, "Settings");
	// The search bar.
	const float sx = 96, sy = 222, sw = W - 192, sh = 68;
	if (f < 0)
		glow(dl, sx, sy, sw, sh, sh / 2, alpha(col::accent, 0.35f), 12);
	rect(dl, sx, sy, sw, sh, f < 0 ? col::panelHi : col::panel, sh / 2);
	if (f < 0)
		outline(dl, sx, sy, sw, sh, col::accent, sh / 2, 3.f);
	text(dl, regular(), 26, sx + 32, sy + sh / 2 - 17, col::faint, ICON_FA_MAGNIFYING_GLASS "    Search the settings");
	glyph(dl, Glyph::Triangle, sx + sw - 44, sy + sh / 2, 30);

	const float gap = 24, top = 326;
	const float cw = (W - 192 - gap * (cols - 1)) / cols;
	const float ch = std::min(300.f, (H - 72 - top - 56 - gap) / 2);
	for (int i = 0; i < cards; i++)
	{
		const float x = 96 + (i % cols) * (cw + gap), y = top + (i / cols) * (ch + gap);
		const bool on = f == i;
		if (on)
			glow(dl, x, y, cw, ch, 20, alpha(col::accent, 0.35f), 14);
		rect(dl, x, y, cw, ch, on ? col::panelHi : col::panel, 20);
		if (on)
			outline(dl, x, y, cw, ch, col::accent, 20, 3.f);
		const float tw = cw - 56;
		if (i < areas)
		{
			int rows = 0;
			for (const Category& c : st.all)
				if (areaOf(c.name) == i)
					for (const Row& r : c.rows)
						rows += r.kind != Row::Heading;
			text(dl, bold(), 40, x + 28, y + 22, col::accent, defs[i].icon);
			text(dl, bold(), 32, x + 28, y + 80, col::text, defs[i].name);
			text(dl, regular(), 20, x + 28, y + 122, col::faint, (std::to_string(rows) + " settings").c_str());
			float ly = y + 160;
			for (const char *label : defs[i].summary)
			{
				const Row *r = rowByLabel(label);
				if (r == nullptr || ly + 50 > y + ch)
					continue;
				text(dl, regular(), 20, x + 28, ly, col::faint, label);
				text(dl, bold(), 24, x + 28, ly + 24, on ? col::text : col::dim, fit(bold(), 24, summaryValue(*r), tw).c_str());
				ly += 54;
			}
		}
		else
		{
			int pinned = 0;
			float ly = y + 160;
			text(dl, bold(), 40, x + 28, y + 22, col::accent, ICON_FA_THUMBTACK);
			text(dl, bold(), 32, x + 28, y + 80, col::text, "Pinned");
			for (const Category& c : st.all)
				for (const Row& r : c.rows)
					if (r.kind != Row::Heading && isPinned(r))
					{
						if (pinned < 3 && ly + 30 <= y + ch)
						{
							text(dl, regular(), 22, x + 28, ly, on ? col::text : col::dim,
									fit(regular(), 22, r.label + "  \xC2\xB7  " + summaryValue(r), tw).c_str());
							ly += 34;
						}
						pinned++;
					}
			text(dl, regular(), 20, x + 28, y + 122, col::faint, (std::to_string(pinned) + " pinned").c_str());
			if (pinned == 0)
				text(dl, regular(), 20, x + 28, y + 160, col::faint, "Press Triangle on a setting to pin it here.", tw);
		}
	}
	endEntrance(content, e);

	if (!st.restartFor.empty())
	{
		std::string names;
		for (const std::string& n : st.restartFor)
			names += (names.empty() ? "" : ", ") + n;
		text(dl, bold(), 24, 96, H - 72 - 44, col::warm, fit(bold(), 24, "Start PSFlyCast again to apply: " + names, W - 192).c_str());
	}
	topBar(dl, activePlace(), game_started, Reach::None);
	std::vector<Hint> hints = { { Glyph::DPadUD, "Move" }, { Glyph::Cross, "Open" }, { Glyph::Triangle, "Search" },
			{ Glyph::Options, "Close" }, { Glyph::Circle, "Back" } };
	if (!st.restartFor.empty())
		hints.push_back({ Glyph::Square, "Restart now" });
	hintBar(dl, hints);
	endScreen();
}

} // namespace

// ---- the new interface's Settings (shell/ps5/ui)
#include "bigpicture_newui.inc"

// A pinned row that has another name now, or is a choice of another row, keeps its place.
void renamePins()
{
	static const std::pair<const char *, const char *> renamed[] = { { "Upscaling", "Screen upscaling" },
			{ "SMAA", "Anti-aliasing" }, { "Down-sampling", "Anti-aliasing" }, { "Upscale textures up to", "Texture upscaling" } };
	auto& pins = ps5::options().pins;
	bool changed = false;
	for (const auto& [before, now] : renamed)
	{
		int *const pin = std::find(std::begin(pins), std::end(pins), pinId("Video", before));
		if (pin == std::end(pins))
			continue;
		const int id = pinId("Video", now);
		*pin = std::find(std::begin(pins), std::end(pins), id) == std::end(pins) ? id : 0;
		changed = true;
	}
	if (changed)
		ps5::saveOptions();
}

void captureSettingDefaults()
{
	const ps5::Options kept = ps5::options();
	// The options set below are put back exactly afterwards: load() keeps a value of its own for a
	// key emu.cfg does not have, and these would then keep PSFlyCast's default.
	std::vector<std::function<void()>> putBack;
	// The user's settings come back whatever happens while the defaults are read: an exception
	// in between must not leave the run (and the next save) on the defaults.
	bool changed = false;
	const auto restore = [&] {
		if (!changed)
			return;
		changed = false;
		ps5::options() = kept;
		try {
			config::Settings::instance().load(false);
		} catch (const std::exception& e) {
			ps5::diag::mark("settings: emu.cfg could not be read again (%s)", e.what());
		}
		for (const auto& back : putBack)
			back();
		ps5::applyFolders();
	};
	try {
		const int language = config::Language;
		const auto keep = [&putBack](auto& option) {
			const auto value = option.get();
			putBack.push_back([&option, value] { option.set(value); });
		};
		keep(config::RendererType); keep(config::RenderResolution); keep(config::ThreadedRendering); keep(config::VSync);
		keep(config::AnisotropicFiltering); keep(config::DSPEnabled); keep(config::DynarecEnabled); keep(config::AutoSaveState);
		keep(config::AutoLoadState); keep(config::ScaleVertexPos); keep(config::MapleExpansionDevices[0][1]);
		keep(config::EnableUPnP); keep(config::Language); keep(config::PerPixelLayers); keep(config::TranslucentPolygonDepthMask);
		keep(config::TextureFiltering); keep(config::AccurateMipmaps); keep(config::Original16Bit); keep(config::FlickerFilter);
		keep(ps5::SidePicture); keep(ps5::VmuScreenSize); keep(ps5::Upscaling); keep(config::AudioBufferSize);
		keep(config::VmuSound); keep(ps5::VmuSoundOutput); keep(config::Cable); keep(config::WidescreenGameHacks);
		changed = true;
		ps5::options() = ps5::Options();
		config::Settings::instance().reset();
		// PSFlyCast's defaults over Flycast's: the emu.cfg a new install is given and the defaults
		// moved since (ps5_main.cpp).
		config::RendererType.set(RenderType::Vulkan_OIT);
		config::RenderResolution.set(1920);
		config::ThreadedRendering.set(true);
		config::VSync.set(true);
		config::AnisotropicFiltering.set(16);
		config::DSPEnabled.set(true);
		config::DynarecEnabled.set(true);
		config::AutoSaveState.set(true);
		config::AutoLoadState.set(false);
		config::ScaleVertexPos.set(true);
		config::MapleExpansionDevices[0][1].set(MDT_PurupuruPack);
		config::EnableUPnP.set(false);
		config::Language.set(language);
		config::PerPixelLayers.set(96);
		config::TranslucentPolygonDepthMask.set(true);
		config::TextureFiltering.set(2);
		config::AccurateMipmaps.set(false);
		config::Original16Bit.set(false);
		config::FlickerFilter.set(false);
		ps5::SidePicture.set(1);
		ps5::VmuScreenSize.set(200);
		ps5::Upscaling.set((int)ps5::UpscalingFsrSharp);
		config::AudioBufferSize.set(2822);
		config::VmuSound.set(true);
		ps5::VmuSoundOutput.set(1);
		config::Cable.set(2);
		config::WidescreenGameHacks.set(false);
		const std::vector<Category> cats = buildCategories();
		for (const Category& c : cats)
			for (const Row& r : c.rows)
				if ((r.kind == Row::Toggle || r.kind == Row::Choice || r.kind == Row::Slider) && r.get)
					settingDefaults.emplace(r.label, r.get());
		restore();
		ps5::diag::mark("settings: %d defaults read for the Settings' changed marks", (int)settingDefaults.size());
	} catch (const std::exception& e) {
		settingDefaults.clear();
		restore();
		ps5::diag::mark("settings: the defaults could not be read (%s)", e.what());
	} catch (...) {
		settingDefaults.clear();
		restore();
		ps5::diag::mark("settings: the defaults could not be read");
	}
}

void settings()
{
	if (st.cats.empty())
	{
		if (st.forGame)
			st.cats = buildGameCategories();
		else
		{
			st.all = buildCategories();
			refilter();
		}
	}
	if (st.cats.empty())
	{
		// A game with no options of its own to offer: nothing to show.
		leaveSettings();
		return;
	}
	if (rebuildCategories)
	{
		rebuildCategories = false;
		const int keepCat = st.cat, keepRow = st.row;
		if (st.forGame)
			st.cats = buildGameCategories();
		else
		{
			st.all = buildCategories();
			refilter();
		}
		st.cat = std::max(0, std::min(keepCat, (int)st.cats.size() - 1));
		st.row = st.cats.empty() ? 0 : std::min(keepRow, std::max(0, (int)st.cats[st.cat].rows.size() - 1));
	}
	ImDrawList *dl = beginScreen("##bp-settings", true);

	// The console's keyboard takes the pad while it is up; what was typed goes
	// where it was asked for.
	{
		std::string typed;
		const int keyboard = keyboardState(typed);
		if (keyboard == KeyboardAddress)
			addressTyped(typed);
		else if (keyboard == KeyboardName)
		{
			// As Flycast keeps it: printable characters, no spaces.
			typed.erase(std::remove_if(typed.begin(), typed.end(), [](char c) { return c <= ' ' || c > '~'; }), typed.end());
			config::ISPUsername.set(typed);
			st.dirty = true;
		}
		else if (keyboard == KeyboardNetPath)
		{
			std::string why;
			if (ps5::smb::addFolder(typed, why))
			{
				os_notify("Network folder added", 3000, "Scanning it for games");
				rebuildCategories = true;
				scannedCount = (size_t)-1;
				scanNetwork();
			}
			else
			{
				ps5::sound::cue(ps5::sound::Cue::Refuse);
				os_notify("Not added", 5000, why.c_str());
			}
		}
		else if (keyboard == KeyboardNetUser)
		{
			ps5::smb::setUser(typed);
			os_notify("Network user set", 2500);
		}
		else if (keyboard == KeyboardNetPassword)
		{
			ps5::smb::setPassword(typed);
			std::fill(typed.begin(), typed.end(), '\0');
			os_notify("Network password set", 2500);
		}
		else if (keyboard == KeyboardSettings && ns.open)
		{
			// Nothing typed: no search (the screen it was asked from stays, or the Settings' home).
			ns.host.query = trimmed(typed);
			if (!ns.host.query.empty())
				pui::show(pui::Screen::Search);
			else if (pui::current() == pui::Screen::Search)
				pui::show(pui::Screen::SettingsHome);
		}
		else if (keyboard == KeyboardSettings)
		{
			st.query = trimmed(typed);
			if (st.query.empty())
				goHome();
			else
			{
				st.area = AreaSearch;
				st.cat = 0;
				st.row = 0;
				st.scroll = 0;
				st.shownCat = -1;
				refilter();
				st.row = settle(st.cats[0], 0, 1);
				st.inRows = true;
			}
		}
		else if (keyboard == KeyboardRaUser || keyboard == KeyboardRaPassword)
		{
			accountTyped(keyboard, typed);
			// A password is in the dialog's keeping only.
			std::fill(typed.begin(), typed.end(), '\0');
		}
		if (keyboard == -1)
			in = Input{};
	}
	// A dialog over the Settings takes the pad.
	const Input given = in;
	const bool dialog = updateUi.open || addressUi.open || cardsUi.open || accountUi.open || bindsUi.open || hdrCal.open
			|| pickUi.open || foundUi.open;
	if (dialog)
		in = Input{};
	if (pickUi.open)
		pickDialog(ImGui::GetForegroundDrawList(), given);
	else if (foundUi.open)
		foundDialog(ImGui::GetForegroundDrawList(), given);
	else if (hdrCal.open)
		hdrDialog(ImGui::GetForegroundDrawList(), given);
	else if (updateUi.open)
		updateDialog(ImGui::GetForegroundDrawList(), given);
	else if (addressUi.open)
	{
		addressDialog(ImGui::GetForegroundDrawList(), given);
		st.dirty = true;
	}
	else if (cardsUi.open)
		cardsDialog(ImGui::GetForegroundDrawList(), given);
	else if (bindsUi.open)
		bindsDialog(ImGui::GetForegroundDrawList(), given);
	else if (accountUi.open)
	{
		accountDialog(ImGui::GetForegroundDrawList(), given);
		st.dirty = true;
	}

	// The Settings, for every game and for the running game, are the new interface's
	// (classic_ui = 1 in frontend.cfg keeps the ones before).
	if (!ps5::options().classicUi)
	{
		// (A press, not L2 still held from a page or a letter jump: in.l2 repeats while held.)
		if (!dialog && !st.forGame && !st.restartFor.empty() && in.l2Pressed)
		{
			ps5::restartOnExit = true;
			dc_exit();
		}
		if (gui_state != GuiState::Settings)
		{
			endScreen();
			return;
		}
		newSettings(dl);
		return;
	}
	if (!st.forGame && st.area == AreaHome)
	{
		settingsHome(dl);
		return;
	}
	// goHome and the pins make the categories again (refilter): what is held of them is let go of
	// first, and the frame goes on with the new ones.
	bool wentHome = false;
	{
	Category& cat = st.cats[st.cat];
	// ---- input
	if (!st.inRows)
	{
		if (in.up && st.cat > 0) { st.cat--; st.row = settle(st.cats[st.cat], 0, 1); }
		if (in.down && st.cat < (int)st.cats.size() - 1) { st.cat++; st.row = settle(st.cats[st.cat], 0, 1); }
		if (in.accept || in.right) st.inRows = true;
		if (in.back)
		{
			if (st.forGame)
				leaveSettings();
			else
				wentHome = true;
		}
	}
	else
	{
		st.row = settle(cat, st.row, 1);
		Row& r = cat.rows[st.row];
		if (in.up && st.row > 0) st.row = settle(cat, st.row - 1, -1);
		if (in.down && st.row < (int)cat.rows.size() - 1) st.row = settle(cat, st.row + 1, 1);
		if (in.left)
		{
			if (r.kind == Row::Choice || r.kind == Row::Slider || r.kind == Row::Toggle)
				change(r, -1);
			else if (!st.forGame && st.cats.size() == 1)
				wentHome = true;
			else
				st.inRows = false;
		}
		if (in.right)
			change(r, 1);
		if (in.accept)
		{
			if (r.kind == Row::Action && r.action)
				r.action();
			else
				change(r, 1);
		}
		// The running game's Settings: Square gives the option back to the
		// Settings (the game's own value leaves its section when saved).
		if (in.square && ownValue(r))
		{
			r.set(settingsValue(*r.game));
			st.dirty = true;
		}
		// Triangle pins a row to the Settings home, or takes it off.
		if (in.triangle && !st.forGame && !r.from.empty())
		{
			if (!togglePin(r))
			{
				ps5::sound::cue(ps5::sound::Cue::Refuse);
				os_notify("Eight settings are pinned", 3500, "Take one off first (Triangle on it)");
			}
			else if (st.area == AreaPinned)
			{
				refilter();
				st.row = settle(st.cats[0], st.row, 1);
			}
		}
		if (in.back)
		{
			if (!st.forGame && st.cats.size() == 1)
				wentHome = true;
			else
				st.inRows = false;
		}
	}
	}
	if (wentHome)
	{
		goHome();
		in = Input{};		// the press that came home is not pressed again there
		settingsHome(dl);
		return;
	}
	Category& cat = st.cats[st.cat];
	if (st.forGame && in.triangle)
	{
		// Every option of the game as in Settings: asked twice, as all of the
		// game's own values go.
		if (timeNow < st.allAsked + 4)
		{
			for (Category& c : st.cats)
				for (Row& one : c.rows)
					if (ownValue(one))
						one.set(settingsValue(*one.game));
			st.dirty = true;
			st.allAsked = -10;
			os_notify("Every option of this game is as in Settings", 2500);
		}
		else
			st.allAsked = timeNow;
	}
	if (!dialog && !st.forGame && in.square && !st.restartFor.empty())
	{
		// Starts PSFlyCast again, as the updater does.
		ps5::restartOnExit = true;
		dc_exit();
	}
	// OPTIONS, which opened the Settings, closes them from anywhere in them.
	if (in.options && gui_state == GuiState::Settings)
		leaveSettings();
	if (gui_state != GuiState::Settings)
	{
		endScreen();
		return;
	}

	// ---- categories
	const float listX = 96, listW = 440, top = 150;
	const float e = entered(200);
	const Layer content = beginLayer(dl);
	st.catAnim = motion() == MotionOff ? (float)st.cat : approach(st.catAnim, (float)st.cat, 18);
	text(dl, bold(), 54, listX, top - 10, col::text, "Settings");
	if (st.forGame)
	{
		// Whose they are, beside the title: the running game's only.
		const char *scope = ICON_FA_GAMEPAD "   For this game only";
		const ImVec2 ss = textSize(bold(), 22, scope);
		const float sx = listX + textSize(bold(), 54, "Settings").x + 32, sh = 40, sy = top - 10 + 31 - sh / 2;
		rect(dl, sx, sy, ss.x + 36, sh, col::accent, sh / 2);
		text(dl, bold(), 22, sx + 18, sy + (sh - ss.y) / 2, col::text, scope);
		const std::string title = !storedGame.title.empty() ? storedGame.title
				: !::settings.content.title.empty() ? ::settings.content.title : ::settings.content.fileName;
		const float tx = sx + ss.x + 36 + 24;
		const std::string shown = fit(regular(), 26, title, W - 96 - tx);
		text(dl, regular(), 26, tx, sy + (sh - textSize(regular(), 26, shown.c_str()).y) / 2, col::dim, shown.c_str());
	}
	// The highlight slides from one category to the next.
	rect(dl, listX - 16, top + 90 + st.catAnim * 76, listW, 64, st.inRows ? col::panelHi : col::accent, 12);
	for (int i = 0; i < (int)st.cats.size(); i++)
	{
		const float y = top + 90 + i * 76;
		const bool on = i == st.cat;
		const std::string label = std::string(st.cats[i].icon) + "     " + st.cats[i].name;
		text(dl, bold(), 28, listX + 12, y + 16, on ? col::text : col::dim, label.c_str());
	}
	if (st.forGame)
	{
		// How the game's own values work, under the categories.
		const float ny = top + 90 + st.cats.size() * 76 + 28;
		rect(dl, listX, ny, listW - 32, 1, col::line);
		text(dl, regular(), 22, listX, ny + 20, col::faint,
				"A change is in effect at once and kept for this game only; the Settings stay as they are. "
				"A dot marks a value of the game's own; \"As in Settings\", one that follows the Settings. "
				"Square gives an option back to the Settings, Triangle (twice) all of them.", listW - 32);
	}

	// ---- rows
	const float px = listX + listW + 48, pw = W - px - 96;
	const float rowsTop = top + 90;
	const float viewH = H - 72 - rowsTop - 24;
	rect(dl, px, rowsTop - 24, pw, viewH + 24, col::panel, 18);
	// Row heights: a description adds a line.
	std::vector<float> heights;
	float total = 0;
	for (const auto& r : cat.rows)
	{
		// A long description wraps onto as many lines as it needs, so all of it can be read.
		const float descH = r.desc.empty() ? 0.f : textSize(regular(), 22, r.desc.c_str(), pw * 0.86f).y;
		const float h = r.kind == Row::Heading ? 70.f : r.desc.empty() ? 76.f : std::max(104.f, 82.f + descH);
		heights.push_back(h);
		total += h;
	}
	float focusY = 0;
	for (int i = 0; i < st.row; i++)
		focusY += heights[i];
	float target = std::clamp(focusY - viewH * 0.4f, 0.f, std::max(0.f, total - viewH + 24));
	st.scroll = approach(st.scroll, target, 14);
	dl->PushClipRect(V(px, rowsTop - 12), V(px + pw, rowsTop + viewH), true);
	// Another category's rows come up in place of the last one's.
	if (st.shownCat != st.cat)
	{
		st.shownCat = st.cat;
		st.catAt = timeNow;
		st.rowY = focusY;
	}
	const float rowsIn = motion() == MotionOff ? 1.f : easeOut((float)(timeNow - st.catAt) / 0.22f);
	const Layer rowsLayer = beginLayer(dl);
	float y = rowsTop - st.scroll;
	// The highlight slides from row to row.
	if (st.inRows && !cat.rows.empty())
	{
		const float h = heights[std::clamp(st.row, 0, (int)heights.size() - 1)];
		st.rowY = motion() == MotionOff ? focusY : approach(st.rowY, focusY, 20);
		st.rowH = motion() == MotionOff ? h : approach(st.rowH, h, 20);
		rect(dl, px + 16, y + st.rowY, pw - 32, st.rowH - 8, alpha(col::accent, 0.16f), 12);
		rect(dl, px + 16, y + st.rowY + 10, 6, st.rowH - 28, col::accent, 3);
	}
	for (int i = 0; i < (int)cat.rows.size(); i++)
	{
		const Row& r = cat.rows[i];
		const float h = heights[i];
		const bool on = st.inRows && i == st.row;
		const float tx = px + 52;
		if (r.kind == Row::Heading)
		{
			std::string upper = r.label;
			for (char& c : upper)
				c = (char)toupper((unsigned char)c);
			text(dl, bold(), 21, tx, y + 34, col::accent, upper.c_str());
			rect(dl, tx + textSize(bold(), 21, upper.c_str()).x + 20, y + 46, pw - 104 - textSize(bold(), 21, upper.c_str()).x - 20, 1, col::line);
			y += h;
			continue;
		}
		text(dl, bold(), 28, tx, y + 16, r.kind == Row::Info ? col::dim : col::text, r.label.c_str());
		if (!r.desc.empty())
			text(dl, regular(), 22, tx, y + 56, col::faint, r.desc.c_str(), pw * 0.86f);

		const float right = px + pw - 52;
		const float cy = r.desc.empty() ? y + (h - 8) / 2 : y + 34;		// beside the name, above the description
		// The running game's Settings: a dot marks a value of the game's own;
		// one that follows the Settings is fainter and says so, left of it.
		const bool own = ownValue(r);
		// (A patch, which only a game can have, has nothing to follow: it is off.)
		const bool follows = r.game != nullptr && !own && r.game->category != GameOption::Patch;
		if (own)
			dl->AddCircleFilled(V(px + 32, y + 34), 6 * S, col::accent);
		else if (!st.forGame && isPinned(r))
			text(dl, regular(), 20, px + 22, y + 24, col::accent, ICON_FA_THUMBTACK);
		auto followNote = [&](float valueX) {
			if (!follows)
				return;
			const char *note = "As in Settings";
			const ImVec2 ns = textSize(regular(), 22, note);
			text(dl, regular(), 22, valueX - 24 - ns.x, cy - ns.y / 2, col::faint, note);
		};
		switch (r.kind)
		{
		case Row::Toggle:
		{
			const bool v = r.get() != 0;
			const float sw = 84, sh = 44;
			rect(dl, right - sw, cy - sh / 2, sw, sh, v ? (follows ? alpha(col::accent, 0.45f) : col::accent)
					: col::rgba(255, 255, 255, 40), sh / 2);
			dl->AddCircleFilled(V(right - sw + (v ? sw - sh / 2 : sh / 2), cy), (sh / 2 - 5) * S, col::text);
			followNote(right - sw);
			break;
		}
		case Row::Choice:
		case Row::Slider:
		{
			const std::string v = valueText(r);
			const ImVec2 vs = textSize(bold(), 26, v.c_str());
			float x = right - vs.x;
			if (r.kind == Row::Slider)
			{
				const float bw = 260;
				const float frac = (float)(r.get() - r.minValue) / std::max(1, r.maxValue - r.minValue);
				x = right - bw;
				rect(dl, x, cy - 4, bw, 8, col::rgba(255, 255, 255, 40), 4);
				rect(dl, x, cy - 4, bw * frac, 8, follows ? alpha(col::accent, 0.45f) : col::accent, 4);
				dl->AddCircleFilled(V(x + bw * frac, cy), 13 * S, col::text);
				x -= vs.x + 28;
			}
			text(dl, bold(), 26, x, cy - vs.y / 2, on && !follows ? col::text : col::dim, v.c_str());
			if (on && r.kind == Row::Choice)
			{
				const ImU32 a = col::accent;
				dl->AddTriangleFilled(V(x - 30, cy), V(x - 18, cy - 10), V(x - 18, cy + 10), a);
				dl->AddTriangleFilled(V(right + 30, cy), V(right + 18, cy - 10), V(right + 18, cy + 10), a);
			}
			followNote(on && r.kind == Row::Choice ? x - 30 : x);
			break;
		}
		case Row::Heading:
			break;
		case Row::Info:
		{
			const std::string v = fit(regular(), 24, valueText(r), pw * 0.55f);
			const ImVec2 vs = textSize(regular(), 24, v.c_str());
			text(dl, regular(), 24, right - vs.x, cy - vs.y / 2, col::text, v.c_str());
			break;
		}
		case Row::Action:
		{
			const char *s = ICON_FA_CHEVRON_RIGHT;
			const ImVec2 vs = textSize(regular(), 24, s);
			text(dl, regular(), 24, right - vs.x, cy - vs.y / 2, on ? col::accent : col::faint, s);
			if (r.info)
			{
				// What it is now, before the arrow.
				const std::string v = fit(regular(), 24, r.info(), pw * 0.55f);
				const ImVec2 is = textSize(regular(), 24, v.c_str());
				text(dl, regular(), 24, right - vs.x - 22 - is.x, cy - is.y / 2, on ? col::text : col::dim, v.c_str());
			}
			break;
		}
		}
		if (i + 1 < (int)cat.rows.size() && !on && !(st.inRows && i + 1 == st.row))
			rect(dl, px + 40, y + h - 4, pw - 80, 1, col::line);
		y += h;
	}
	endLayer(rowsLayer, rowsIn, 0, (1 - rowsIn) * 16);
	dl->PopClipRect();
	endEntrance(content, e);

	// Settings that only take effect when PSFlyCast is started again: said once, with the way to do it.
	// (Not in a game's Settings: none of its options needs it.)
	if (!st.forGame && !st.restartFor.empty())
	{
		std::string names;
		for (const std::string& n : st.restartFor)
			names += (names.empty() ? "" : ", ") + n;
		const float bw = pw - 32, bh = 64, bx = px + 16, by = rowsTop + viewH - bh - 8;
		rect(dl, bx, by, bw, bh, col::rgba(24, 28, 40, 245), 14);
		rect(dl, bx, by, bw, bh, alpha(col::accent, 0.22f), 14);
		text(dl, bold(), 24, bx + 24, by + 16, col::text,
				fit(bold(), 24, "Start PSFlyCast again to apply: " + names, bw - 330).c_str());
		const float gx = bx + bw - 290;
		glyph(dl, Glyph::Square, gx + 16, by + bh / 2, 32);
		text(dl, bold(), 24, gx + 44, by + 16, col::text, "Restart now");
	}

	// Over the library's tab, which stays lit: the Settings are not a tab.
	topBar(dl, activePlace(), game_started, Reach::None);
	std::vector<Hint> hints;
	if (st.forGame)
	{
		// The running game's: Square and Triangle give its options back to the Settings.
		const char *all = timeNow < st.allAsked + 4 ? "Again: all as in Settings" : "All as in Settings";
		if (!st.inRows)
			hints = { { Glyph::DPadUD, "Category" }, { Glyph::Cross, "Select" }, { Glyph::Triangle, all },
					{ Glyph::Circle, "Back to the menu" } };
		else
		{
			hints = { { Glyph::DPadUD, "Move" }, { Glyph::DPadLR, "Change" } };
			if (ownValue(cat.rows[st.row]))
				hints.push_back({ Glyph::Square, "As in Settings" });
			hints.push_back({ Glyph::Triangle, all });
			hints.push_back({ Glyph::Circle, "Back" });
		}
	}
	else if (!st.inRows)
		hints = { { Glyph::DPadUD, "Category" }, { Glyph::Cross, "Select" }, { Glyph::Options, "Close" }, { Glyph::Circle, "Back" } };
	else
	{
		const Row& r = cat.rows[st.row];
		if (r.kind == Row::Action)
			hints = { { Glyph::DPadUD, "Move" }, { Glyph::Cross, "Run" }, { Glyph::Circle, "Back" } };
		else if (r.kind == Row::Info)
			hints = { { Glyph::DPadUD, "Move" }, { Glyph::Circle, "Back" } };
		else
			hints = { { Glyph::DPadUD, "Move" }, { Glyph::DPadLR, "Change" }, { Glyph::Circle, "Back" } };
		if (!r.from.empty() && r.kind != Row::Heading)
			hints.push_back({ Glyph::Triangle, isPinned(r) ? "Unpin" : "Pin" });
	}
	if (!st.forGame && !st.restartFor.empty())
		hints.push_back({ Glyph::Square, "Restart now" });
	hintBar(dl, hints);
	endScreen();
}

// ---------------------------------------------------------------- quick menu

namespace
{

struct QuickItem
{
	const char *icon;
	std::string label;
	std::string detail;
	bool enabled = true;
	std::function<void()> run;
	std::function<void(int)> side;	// left/right
	bool stays = false;				// running it keeps the menu open
	const char *sideHint = "Change";	// what left and right do, for the hints
};

struct QuickState
{
	int focus = 0;
	bool arranging = false;			// Triangle: the entries moved and hidden (from OGBox)
	float open = 0;
	float focusAnim = 0;
	// The Cheats page.
	bool cheats = false;
	float cheatsAnim = 0;
	int cheatFocus = 0;				// 0 is the file row
	float cheatScroll = 0;
	std::vector<std::string> cheatFiles;	// best match first
	int cheatFile = -1;				// index in cheatFiles, -1 for none
	bool cheatNotUsable = false;		// the codes that are not cheats listed (else one row says how many)
	CheatRow cheatRow = CheatRow::File;	// the focused row's kind (the hints)
	std::string cheatCode;				// a code typed in, while its name is asked for
	std::string cheatName;				// the name offered for it
	double cheatNameAt = -1;			// its keyboard opens then (not in the frame the code's closed)
	std::string cheatNote;				// what the last code typed in came to
	bool cheatDownloaded = false;		// the download row says Update
	// "Game options" opens the Settings for the running game: the row the
	// menu comes back to when they are left (the menu opens again then).
	int backTo = 0;
	// The game's options were changed on the Controls page: saved when it is left.
	bool optionsDirty = false;
	// The Controls page.
	bool controls = false;
	float controlsAnim = 0;
	int controlFocus = 0;
	float controlScroll = 0;
	int listening = -1;				// the row waiting for a button; -1 for none
	std::string controlCross, controlSquare;	// what the Controls page offers on Cross and Square now
	bool listenArmed = false;		// every button was let go since it began to wait
	double listenAt = 0;
	// "Restart game" was chosen once: until then, choosing it again restarts.
	double restartAsked = -10;
	// The Rewind page: the moments there were when it was opened.
	bool rewind = false;
	float rewindAnim = 0;
	int rewindFocus = 0;
	float rewindScroll = 0;
	std::vector<ps5::rewind::Point> rewindPoints;
	std::string rewindNote;
	// The tools pages: 0 none, 1 the speedrun timer, 2 find in memory.
	int tool = 0;
	float toolAnim = 0;
	int toolFocus = 0;
	float toolScroll = 0;
	int toolIndex = 0;				// the split a typed condition is for
	int memCompare = 0;
	std::string memValueText = "0";
	std::vector<ps5::memsearch::Result> memResults;
	double memAt = -10;
	std::string toolNote;
	std::string toolCross, toolSquare, toolTriangle;	// what the focused row's buttons do
	// The Achievements page: the game's, asked for once when it is opened
	// (each asking has the pictures still missing downloaded).
	bool trophies = false;
	float trophiesAnim = 0;
	int trophyFocus = 0;
	float trophyScroll = 0;
	achievements::Game trophyGame;
	std::vector<achievements::Achievement> trophyList;
	// What the menu's own row says, asked for once as the menu opens.
	bool trophiesActive = false;
	std::string trophiesDetail;
} qm;

bool cheatDownloadRow();

void openCheats()
{
	qm.cheats = true;
	// The first cheat, after the file's row, the download's (Dreamcast discs) and the pages offered.
	const bool gh = cheatDownloadRow();
	const size_t pages = gh && !ps5::gamehacking::busy() ? ps5::gamehacking::choices(ps5::gamehacking::running()).size() : 0;
	qm.cheatFocus = cheatManager.cheatCount() != 0 ? (gh ? 3 : 2) + (int)pages : 0;
	qm.cheatNote.clear();
	qm.cheatCode.clear();
	qm.cheatNameAt = -1;
	qm.cheatScroll = 0;
	qm.cheatNotUsable = false;
	qm.cheatFiles = ps5::cheats::candidates(::settings.content.fileName);
	const std::string current = ps5::cheats::current();
	qm.cheatFile = -1;
	for (size_t i = 0; i < qm.cheatFiles.size(); i++)
		if (qm.cheatFiles[i] == current)
			qm.cheatFile = (int)i;
}

std::string cheatFileLabel()
{
	if (qm.cheatFile < 0 || qm.cheatFile >= (int)qm.cheatFiles.size())
		return "None";
	const std::string& file = qm.cheatFiles[qm.cheatFile];
	return file.substr(0, file.size() - 4);
}

// The Cheats page, in the quick menu's panel: the cheat file on top (left and
// right change it, best match first), then each cheat with its switch.
// A page's name, at the top of the quick menu's panel (drawn with the kit, as the panel).
void pageName(float px, float top, const char *icon, const char *name)
{
	const pui::Palette& p = pui::kit::palette();
	pui::kit::text(false, 26, px + 48, top - 60, p.accent, icon);
	pui::kit::text(true, 32, px + 94, top - 64, p.text, name);
}

// The focus on a line a page draws itself: the kit's (lit, rounded).
void focusBar(float x, float y, float w, float h, ImU32 c)
{
	pui::kit::shadow(x, y + 6, w, h, 18, pui::kit::alpha(c, 0.5f), 16);
	pui::kit::fill(x, y, w, h, c, 18);
}

// A line of a page, in the panel's width.
void pageLine(float px, float pw, float y, float h, const pui::kit::Line& l, bool on)
{
	pui::kit::line(on ? px + 26 : px + 32, y + 2, on ? pw - 52 : pw - 64, h - 6, l, on);
}

// The Cheats page's row that downloads the game's codes from GameHacking.org (Dreamcast discs).
bool cheatDownloadRow()
{
	return ::settings.platform.isConsole() && !::settings.content.gameId.empty();
}

// The cheat files again, the chosen one found among them (after a download chose one).
void refreshCheatFiles(const std::string& chosen)
{
	qm.cheatFiles = ps5::cheats::candidates(::settings.content.fileName);
	qm.cheatFile = -1;
	for (size_t i = 0; i < qm.cheatFiles.size(); i++)
		if (qm.cheatFiles[i] == chosen)
			qm.cheatFile = (int)i;
	if (qm.cheatFile < 0 && !chosen.empty())
	{
		qm.cheatFiles.insert(qm.cheatFiles.begin(), chosen);
		qm.cheatFile = 0;
	}
}

void cheatsPage(ImDrawList *dl, float px, float pw, float top)
{
	const ps5::gamehacking::Game ghGame = ps5::gamehacking::running();
	// A download that has ended with codes: they are made the game's cheats, and its file chosen.
	const bool working = ps5::gamehacking::busy();
	if (!working)
	{
		const std::string made = ps5::gamehacking::finish(ghGame);
		if (!made.empty())
		{
			refreshCheatFiles(made);
			os_notify(ps5::gamehacking::note(ghGame).c_str(), 4000);
		}
	}
	// A code typed in (Action Replay / GameShark): first the code, then its name; added to the
	// game's own typed codes, which come after whichever file is chosen.
	{
		std::string typed;
		const int purpose = keyboardState(typed);
		if (purpose == KeyboardCheatCode)
		{
			qm.cheatCode = ps5::cheats::normalCode(typed);
			if (qm.cheatCode.empty())
			{
				if (typed.find_first_not_of(" \t\r\n") != std::string::npos)
					qm.cheatNote = "Not a code: a code is groups of 8 hexadecimal digits (0-9, A-F), such as 0C123456 00000063.";
			}
			else
			{
				// A name of its own: one already there would make the code a part of that cheat.
				std::set<std::string> names;
				for (size_t i = 0; i < cheatManager.cheatCount(); i++)
					names.insert(cheatManager.cheatDescription(i));
				for (const std::string& n : ps5::cheats::typedNames(::settings.content.gameId))
					names.insert(n);
				std::string name;
				for (int n = 1; name.empty() || names.count(name) != 0; n++)
					name = "My code " + std::to_string(n);
				qm.cheatName = name;
				qm.cheatNameAt = timeNow + 0.3;
			}
		}
		else if (purpose == 0 && keyboardFor == KeyboardNone && qm.cheatNameAt >= 0)
		{
			if (timeNow >= qm.cheatNameAt)
			{
				qm.cheatNameAt = -1;
				if (!openKeyboard(KeyboardCheatName, "The code's name", qm.cheatName.c_str(), qm.cheatName, 60, ps5::ime::Kind::Text))
					qm.cheatCode.clear();
			}
		}
		else if (purpose == KeyboardCheatName && !qm.cheatCode.empty())
		{
			std::string name = typed;
			const size_t from = name.find_first_not_of(" \t\r\n");
			name = from == std::string::npos ? std::string() : name.substr(from, name.find_last_not_of(" \t\r\n") - from + 1);
			std::string why;
			if (!ps5::cheats::addCode(name, qm.cheatCode, why))
				qm.cheatNote = "The code was not added: " + why + ".";
			else
				qm.cheatNote = "\"" + name + "\" added to this game's own codes, off until you switch it on.";
			qm.cheatCode.clear();
		}
		else if (purpose == 0 && keyboardFor == KeyboardNone)
			qm.cheatCode.clear();		// the name's keyboard was closed without a name
		if (purpose == KeyboardCheatCode && qm.cheatCode.empty())
			qm.cheatNameAt = -1;
	}
	// The rows: the file; Download or Update (Dreamcast discs); Add a code; the pages to choose
	// from when the download could not tell which is the disc's; the cheats, a code's parts as one
	// row, in name order; one row saying how many codes are not cheats, which lists them when chosen.
	const bool gh = cheatDownloadRow();
	const std::vector<std::string> choices = gh && !working ? ps5::gamehacking::choices(ghGame) : std::vector<std::string>();
	const std::vector<std::string> notUsable = gh ? ps5::gamehacking::notUsable(ghGame) : std::vector<std::string>();
	const int addAt = gh ? 2 : 1;		// "Add an Action Replay or GameShark code"
	const int first = addAt + 1;		// the first page to choose from
	const int cheatsAt = first + (int)choices.size();	// the first cheat's row
	auto cheatRows = [] {
		std::vector<std::string> names;
		for (size_t i = 0; i < cheatManager.cheatCount(); i++)
			names.push_back(cheatManager.cheatDescription(i));
		return ps5::cheatrows::rows(names);
	};
	std::vector<ps5::cheatrows::Row> list = cheatRows();
	auto rowOn = [](const ps5::cheatrows::Row& r) {
		for (size_t i : r.parts)
			if (i < cheatManager.cheatCount() && cheatManager.cheatEnabled(i))
				return true;
		return false;
	};
	auto rowCount = [&] {
		return cheatsAt + (int)list.size() + (notUsable.empty() ? 0 : 1 + (qm.cheatNotUsable ? (int)notUsable.size() : 0));
	};
	const int notUsableAt = cheatsAt + (int)list.size();	// the row that says how many are not cheats
	int rows = rowCount();
	if (in.up && qm.cheatFocus > 0) qm.cheatFocus--;
	if (in.down && qm.cheatFocus < rows - 1) qm.cheatFocus++;
	if (in.l2) qm.cheatFocus = std::max(0, qm.cheatFocus - 8);
	if (in.r2) qm.cheatFocus = std::min(rows - 1, qm.cheatFocus + 8);
	if (qm.cheatFocus == 0)
	{
		int next = qm.cheatFile;
		if (in.left) next--;
		if (in.right || in.accept) next++;
		next = std::clamp(next, -1, (int)qm.cheatFiles.size() - 1);
		if (next != qm.cheatFile)
		{
			qm.cheatFile = next;
			qm.cheatNote.clear();
			ps5::cheats::select(next < 0 ? "" : qm.cheatFiles[next]);
		}
	}
	else if (qm.cheatFocus == addAt)
	{
		if (in.accept)
		{
			qm.cheatNote.clear();
			openKeyboard(KeyboardCheatCode, "Action Replay or GameShark code", "0C123456 00000063", "", 255, ps5::ime::Kind::Name);
		}
	}
	else if (gh && qm.cheatFocus == 1)
	{
		if (in.accept && !working)
		{
			qm.cheatNote.clear();		// the download's own note shown from now on
			if (ps5::gamehacking::downloaded(ghGame))
				ps5::gamehacking::update(ghGame);
			else
			{
				ps5::gamehacking::start(ghGame);
				refreshCheatFiles(ps5::cheats::current());	// a file downloaded before is chosen at once
			}
		}
	}
	else if (qm.cheatFocus < cheatsAt)
	{
		if (in.accept && !working)
		{
			qm.cheatNote.clear();
			ps5::gamehacking::choose(ghGame, (size_t)(qm.cheatFocus - first));
		}
	}
	else if (qm.cheatFocus < notUsableAt)
	{
		if (in.accept || in.left || in.right)
		{
			// Every part of the code on, or every part off.
			const ps5::cheatrows::Row& r = list[(size_t)(qm.cheatFocus - cheatsAt)];
			const bool on = !rowOn(r);
			for (size_t i : r.parts)
				if (i < cheatManager.cheatCount())
					cheatManager.enableCheat(i, on);
		}
	}
	else if (qm.cheatFocus == notUsableAt)
	{
		if (in.accept || in.left || in.right)
			qm.cheatNotUsable = !qm.cheatNotUsable;
	}
	if (in.back || in.options)
	{
		ps5::cheats::saveStates();
		qm.cheats = false;
	}
	// Another file chosen above has another list: counted again.
	list = cheatRows();
	rows = rowCount();
	qm.cheatFocus = std::clamp(qm.cheatFocus, 0, rows - 1);
	{
		const int f = qm.cheatFocus, listEnd = cheatsAt + (int)list.size();
		qm.cheatRow = f == 0 ? CheatRow::File : f == addAt ? CheatRow::AddCode : f < first ? CheatRow::Download : f < cheatsAt ? CheatRow::Page
				: f < listEnd ? CheatRow::Cheat : f == listEnd ? CheatRow::NotUsableCount : CheatRow::NotUsable;
		qm.cheatDownloaded = gh && ps5::gamehacking::downloaded(ghGame);
	}

	pageName(px, top, ICON_FA_BOLT, "Cheats");
	const float rowH = 66;
	const float viewH = H - 96 - top;
	const float visible = viewH / rowH;
	const float target = std::clamp((float)qm.cheatFocus - (visible - 1) / 2, 0.f, std::max(0.f, (float)rows - visible));
	qm.cheatScroll = approach(qm.cheatScroll, target, 18);
	dl->PushClipRect(V(px, top - 8), V(px + pw, top + viewH), true);
	for (int i = 0; i < rows; i++)
	{
		const float y = top + (i - qm.cheatScroll) * rowH;
		if (y > H || y + rowH < top - rowH)
			continue;
		pui::kit::Line l;
		if (i == 0)
		{
			l.icon = ICON_FA_FOLDER_OPEN;
			l.label = "Cheat file";
			l.value = cheatFileLabel();
			l.kind = pui::kit::Line::Choice;
		}
		else if (i == addAt)
		{
			l.icon = ICON_FA_PLUS;
			l.label = "Add an Action Replay or GameShark code";
			l.kind = pui::kit::Line::Opens;
		}
		else if (i < first)
		{
			l.icon = ICON_FA_DOWNLOAD;
			l.label = ps5::gamehacking::downloaded(ghGame) ? "Update cheats from GameHacking.org" : "Download cheats from GameHacking.org";
			l.value = working ? "Working..." : "";
		}
		else if (i < cheatsAt)
		{
			l.icon = ICON_FA_DOWNLOAD;
			l.label = choices[i - first];
			l.value = "Use this page";
		}
		else if (i < cheatsAt + (int)list.size())
		{
			const ps5::cheatrows::Row& r = list[(size_t)(i - cheatsAt)];
			l.label = r.label;
			l.kind = pui::kit::Line::Toggle;
			l.on = rowOn(r);
		}
		else if (i == cheatsAt + (int)list.size())
		{
			l.icon = ICON_FA_CIRCLE_INFO;
			l.label = std::to_string(notUsable.size()) + (notUsable.size() == 1 ? " code is not a cheat Flycast can use"
					: " codes are not cheats Flycast can use");
			l.value = qm.cheatNotUsable ? "Hide" : "Show";
		}
		else
		{
			l.icon = ICON_FA_CIRCLE_INFO;
			l.label = "Not a cheat: " + notUsable[(size_t)(i - cheatsAt - (int)list.size() - 1)];
		}
		pageLine(px, pw, y, rowH, l, i == qm.cheatFocus);
	}
	dl->PopClipRect();
	const std::string download = !qm.cheatNote.empty() ? qm.cheatNote : gh ? ps5::gamehacking::note(ghGame) : std::string();
	if (cheatManager.cheatCount() == 0 && choices.empty() && notUsable.empty())
		text(dl, regular(), 22, px + 56, top + first * rowH + 24, col::faint,
				!download.empty() ? download.c_str()
				: cheatsEmptyText(qm.cheatFiles.empty(), qm.cheatFile >= 0, gh), pw - 112);
	else if (!download.empty())
		text(dl, regular(), 20, px + 56, top + viewH + 8, col::faint, download.c_str(), pw - 112);
}

// ---------------------------------------------------- tools: speedrun, memory

struct ToolRow
{
	std::string label, value;
	bool info = false;				// shown only
	std::string cross, square, triangle;	// what the buttons do here, for the hints
	std::function<void(int)> act;	// 0 Cross; -1 and 1 Left and Right
	std::function<void()> onSquare, onTriangle;
};

void openTool(int which)
{
	qm.tool = which;
	qm.toolFocus = 0;
	qm.toolScroll = 0;
	qm.toolNote.clear();
	qm.memAt = -10;
}

u32 memValue()
{
	return (u32)strtoul(qm.memValueText.c_str(), nullptr, 0);
}

std::vector<ToolRow> speedrunRows()
{
	using namespace ps5::speedrun;
	std::vector<ToolRow> rows;
	const State state = ps5::speedrun::state();
	{
		ToolRow r;
		r.label = state == Running ? "Split" : state == Finished ? "Start again" : "Start";
		r.value = timeText(elapsed()) + (practice() ? "  (practice)" : "");
		r.cross = state == Running ? "Split" : "Start";
		r.act = [](int dir) { if (dir == 0) { ps5::speedrun::startOrSplit(); qm.toolNote.clear(); } };
		rows.push_back(r);
	}
	rows.push_back({ "Undo the last split", "", false, "Undo", "", "", [](int d) { if (d == 0) ps5::speedrun::undo(); } });
	rows.push_back({ "Skip this split", "", false, "Skip", "", "", [](int d) { if (d == 0) ps5::speedrun::skip(); } });
	rows.push_back({ "Stop and reset", "", false, "Reset", "", "", [](int d) { if (d == 0) ps5::speedrun::reset(); } });
	{
		ToolRow r;
		r.label = "Clock";
		r.value = clockMode() == 0 ? "Game time" : "Real time";
		r.cross = "Change";
		r.act = [](int) { ps5::speedrun::setClock(clockMode() == 0 ? 1 : 0); };
		rows.push_back(r);
	}
	{
		ToolRow r;
		r.label = "Timer on the picture";
		r.value = shown() ? "On" : "Off";
		r.cross = "Change";
		r.act = [](int) { setShown(!shown()); };
		rows.push_back(r);
	}
	{
		ToolRow r;
		r.label = "Starts by itself when";
		r.value = startWhen().empty() ? "By hand" : startWhen();
		r.cross = "Type a condition";
		r.act = [](int d) {
			if (d == 0)
				openKeyboard(KeyboardStartWhen, "Start when", "0x8C01A2B4 u8 == 1 (empty: by hand)", ps5::speedrun::startWhen(), 60);
		};
		rows.push_back(r);
	}
	std::vector<Split>& list = splits();
	for (size_t i = 0; i < list.size(); i++)
	{
		ToolRow r;
		r.label = std::to_string(i + 1) + ".  " + list[i].name;
		r.value = list[i].time >= 0 ? timeText(list[i].time) : list[i].best >= 0 ? "best " + timeText(list[i].best) : "";
		if (!list[i].when.empty())
			r.value += std::string(r.value.empty() ? "" : "   ") + ICON_FA_BOLT;
		r.cross = "Splits by itself when...";
		r.act = [i](int d) {
			if (d != 0 || i >= ps5::speedrun::splits().size())
				return;
			qm.toolIndex = (int)i;
			openKeyboard(KeyboardSplitWhen, "Split when", "0x8C07A3B4 u8 == 2 (empty: by hand)",
					ps5::speedrun::splits()[i].when, 60);
		};
		rows.push_back(r);
	}
	rows.push_back({ "Add a split", "", false, "Name it", "", "", [](int d) {
		if (d == 0) openKeyboard(KeyboardSplitName, "Name of the split", "Boss", "", 40, ps5::ime::Kind::Name); } });
	rows.push_back({ "Remove the last split", "", false, "Remove", "", "", [](int d) { if (d == 0) ps5::speedrun::removeLast(); } });
	rows.push_back({ "Forget the best times", "", false, "Forget", "", "", [](int d) { if (d == 0) ps5::speedrun::forgetBest(); } });
	if (!qm.toolNote.empty())
		rows.push_back({ qm.toolNote, "", true, "", "", "", nullptr });
	return rows;
}

std::vector<ToolRow> memoryRows()
{
	using namespace ps5::memsearch;
	std::vector<ToolRow> rows;
	{
		ToolRow r;
		r.label = "Size";
		const int bytes = size();
		r.value = bytes == 1 ? "1 byte" : bytes == 2 ? "2 bytes" : "4 bytes";
		r.cross = "Change";
		r.act = [](int dir) {
			const int bytes = ps5::memsearch::size();
			const int next = dir < 0 ? (bytes == 1 ? 4 : bytes / 2) : (bytes == 4 ? 1 : bytes * 2);
			setSize(next);
			qm.memResults.clear();
			qm.toolNote.clear();
		};
		rows.push_back(r);
	}
	{
		ToolRow r;
		r.label = "Look for";
		r.value = compareName((Compare)qm.memCompare);
		r.cross = "Change";
		r.act = [](int dir) { qm.memCompare = (qm.memCompare + (dir < 0 ? CompareCount - 1 : 1)) % CompareCount; };
		rows.push_back(r);
	}
	{
		ToolRow r;
		r.label = "The value";
		r.value = compareNeedsValue((Compare)qm.memCompare) ? qm.memValueText : "not needed";
		r.cross = "Type a number";
		r.act = [](int d) {
			if (d == 0)
				openKeyboard(KeyboardMemValue, "The value", "A number, or 0x and hexadecimal", qm.memValueText, 12, ps5::ime::Kind::Name);
		};
		rows.push_back(r);
	}
	{
		ToolRow r;
		r.label = searching() ? "Narrow the search" : "Start the search";
		r.value = searching() ? std::to_string(count()) + " left after " + std::to_string(steps()) + " step"
				+ (steps() == 1 ? "" : "s") : "";
		r.cross = searching() ? "Search" : "Start";
		r.act = [](int d) {
			if (d != 0)
				return;
			const Compare how = (Compare)qm.memCompare;
			if (!searching())
			{
				begin();
				if (!compareNeedsValue(how))
				{
					qm.toolNote = "The memory is noted. Play on, then search again";
					return;
				}
			}
			narrow(how, memValue());
			qm.toolNote = count() == 0 ? "Nothing is left: start a new search" : "";
			qm.memAt = -10;
		};
		rows.push_back(r);
	}
	rows.push_back({ "Start over", "", false, "New search", "", "", [](int d) {
		if (d == 0) { begin(); qm.memResults.clear(); qm.toolNote = "Every place is a candidate again"; } } });
	if (!qm.toolNote.empty())
		rows.push_back({ qm.toolNote, "", true, "", "", "", nullptr });
	if (searching() && count() > 0)
	{
		if (count() > qm.memResults.size())
			rows.push_back({ "The first " + std::to_string(qm.memResults.size()) + " of them:", "", true, "", "", "", nullptr });
		const int bytes = size();
		for (const Result& hit : qm.memResults)
		{
			ToolRow r;
			r.label = addressText(hit.address);
			char hex[16];
			snprintf(hex, sizeof(hex), "%X", hit.value);
			r.value = std::to_string(hit.value) + "  (0x" + hex + ")";
			if (hit.previous != hit.value)
				r.value += "   was " + std::to_string(hit.previous);
			if (frozen(hit.address, bytes))
				r.value += std::string("   ") + ICON_FA_LOCK;
			r.cross = "Hold at its value";
			r.square = "Make a cheat";
			r.triangle = "Split when it is this";
			const u32 address = hit.address, value = hit.value;
			r.act = [address, bytes](int d) {
				if (d == 0) ps5::memsearch::freeze(address, bytes, !ps5::memsearch::frozen(address, bytes));
			};
			r.onSquare = [address, bytes, value] {
				const std::string name = ps5::cheats::addFound("Found " + ps5::memsearch::addressText(address) + " = "
						+ std::to_string(value), address, bytes, value);
				if (name.empty())
				{
					qm.toolNote = "The cheat file could not be written";
					return;
				}
				// The cheats that were on stay on.
				ps5::cheats::saveStates();
				ps5::cheats::select(name);
				qm.toolNote = "Added to " + name + ", off until you switch it on in Cheats";
			};
			r.onTriangle = [address, bytes, value] {
				const std::string when = "0x" + ps5::memsearch::addressText(address) + " u" + std::to_string(bytes * 8) + " == "
						+ std::to_string(value);
				ps5::speedrun::addSplit("Found " + ps5::memsearch::addressText(address));
				const size_t last = ps5::speedrun::splits().size() - 1;
				ps5::speedrun::setWhen(last, when);
				qm.toolNote = "A split was added that triggers on " + when;
			};
			rows.push_back(r);
		}
	}
	return rows;
}

// The typed text of a tool's keyboard, once accepted.
void toolKeyboard()
{
	std::string typed;
	const int purpose = keyboardState(typed);
	if (purpose <= 0)
		return;
	while (!typed.empty() && isspace((unsigned char)typed.back()))
		typed.pop_back();
	switch (purpose)
	{
	case KeyboardMemValue:
		if (!typed.empty())
			qm.memValueText = std::to_string(strtoul(typed.c_str(), nullptr, 0));
		break;
	case KeyboardSplitName:
		ps5::speedrun::addSplit(typed);
		break;
	case KeyboardStartWhen:
		if (typed.empty() || ps5::speedrun::validCondition(typed))
			ps5::speedrun::setStartWhen(typed);
		else
			qm.toolNote = "A condition is: address, u8 or u16 or u32, ==, !=, >, <, >= or <=, number";
		break;
	case KeyboardSplitWhen:
	{
		auto& list = ps5::speedrun::splits();
		if (qm.toolIndex < 0 || qm.toolIndex >= (int)list.size())
			break;
		if (typed.empty() || ps5::speedrun::validCondition(typed))
			ps5::speedrun::setWhen((size_t)qm.toolIndex, typed);
		else
			qm.toolNote = "A condition is: address, u8 or u16 or u32, ==, !=, >, <, >= or <=, number";
		break;
	}
	default:
		break;
	}
}

// The Speedrun timer and Find in memory pages, in the quick menu's panel.
void toolsPage(ImDrawList *dl, float px, float pw, float top)
{
	toolKeyboard();
	if (qm.tool == 2 && timeNow > qm.memAt + 0.3)
	{
		qm.memResults = ps5::memsearch::searching() ? ps5::memsearch::results(40) : std::vector<ps5::memsearch::Result>();
		qm.memAt = timeNow;
	}
	const std::vector<ToolRow> rows = qm.tool == 1 ? speedrunRows() : memoryRows();
	const int n = (int)rows.size();
	qm.toolFocus = std::clamp(qm.toolFocus, 0, std::max(0, n - 1));
	if (in.up)
		for (int i = qm.toolFocus - 1; i >= 0; i--)
			if (!rows[i].info) { qm.toolFocus = i; break; }
	if (in.down)
		for (int i = qm.toolFocus + 1; i < n; i++)
			if (!rows[i].info) { qm.toolFocus = i; break; }
	if (in.l2) qm.toolFocus = std::max(0, qm.toolFocus - 8);
	if (in.r2) qm.toolFocus = std::min(n - 1, qm.toolFocus + 8);
	qm.toolFocus = std::clamp(qm.toolFocus, 0, std::max(0, n - 1));
	const ToolRow *row = n > 0 ? &rows[qm.toolFocus] : nullptr;
	qm.toolCross = row != nullptr && !row->info ? row->cross : "";
	qm.toolSquare = row != nullptr ? row->square : "";
	qm.toolTriangle = row != nullptr ? row->triangle : "";
	if (row != nullptr && !row->info)
	{
		if (row->act && in.accept) row->act(0);
		else if (row->act && in.left) row->act(-1);
		else if (row->act && in.right) row->act(1);
		if (row->onSquare && in.square) row->onSquare();
		if (row->onTriangle && in.triangle) row->onTriangle();
	}
	if (in.back || in.options)
		qm.tool = 0;

	pageName(px, top, qm.tool == 1 ? ICON_FA_STOPWATCH : ICON_FA_MAGNIFYING_GLASS, qm.tool == 1 ? "Speedrun timer" : "Find in memory");
	const float rowH = 66;
	const float viewH = H - 96 - top;
	const float visible = viewH / rowH;
	const float target = std::clamp((float)qm.toolFocus - (visible - 1) / 2, 0.f, std::max(0.f, (float)n - visible));
	qm.toolScroll = approach(qm.toolScroll, target, 18);
	dl->PushClipRect(V(px, top - 8), V(px + pw, top + viewH), true);
	for (int i = 0; i < n; i++)
	{
		const float y = top + (i - qm.toolScroll) * rowH;
		if (y > H || y + rowH < top - rowH)
			continue;
		const bool on = i == qm.toolFocus && !rows[i].info;
		pui::kit::Line l;
		l.label = rows[i].label;
		l.value = rows[i].value;
		l.kind = rows[i].info ? pui::kit::Line::Info : pui::kit::Line::Plain;
		l.enabled = !rows[i].info;
		pageLine(px, pw, y, rowH, l, on);
	}
	dl->PopClipRect();
}

// How many options the running game has of its own, of those its Settings
// ("Game options") show.
int ownOptions()
{
	int own = 0;
	for (const GameOption& option : gameSettingsOptions(::settings.content.fileName))
		own += option.get() != settingsValue(option) ? 1 : 0;
	return own;
}

// "Game options": the Settings screen for the running game only
// (openGameSettings). Leaving them comes back to the quick menu, on this row.
void openGameOptions()
{
	qm.backTo = qm.focus;
	openGameSettings();
}

// ---- the Controls page: which DualSense button is which Dreamcast one
//
// For the running game. The layout every game has is the pad's (Settings >
// Controls restores it); a button changed here makes a layout of the game's
// own, Flycast's per-game mapping, kept beside the pad's and loaded whenever
// the game starts. The touch pad stays the quick menu's and the sticks stay
// the sticks.

struct PadControl
{
	const char *console;	// what the control is on a Dreamcast pad
	const char *arcade;		// and on an arcade board (null: not there)
	DreamcastKey key;
	// The emulator's own, not the Dreamcast's: on no button until it is given
	// one, and Square takes it off again.
	bool emulator = false;
};

const PadControl padControls[] = {
	{ "A", "Button 1", DC_BTN_A }, { "B", "Button 2", DC_BTN_B }, { "X", "Button 4", DC_BTN_X },
	{ "Y", "Button 5", DC_BTN_Y }, { "Left trigger", "Left trigger", DC_AXIS_LT },
	{ "Right trigger", "Right trigger", DC_AXIS_RT }, { "Start", "Start", DC_BTN_START },
	{ "D-pad up", "Up", DC_DPAD_UP }, { "D-pad down", "Down", DC_DPAD_DOWN },
	{ "D-pad left", "Left", DC_DPAD_LEFT }, { "D-pad right", "Right", DC_DPAD_RIGHT },
	{ "C (six-button pad)", "Button 3", DC_BTN_C }, { "Z (six-button pad)", "Button 6", DC_BTN_Z },
	{ nullptr, "Insert coin", DC_BTN_D }, { nullptr, "Service", DC_DPAD2_UP },
	// Flycast's own (core/input/gamepad_device.cpp): a press turns fast forward
	// on and the next one off. (Its screenshot control is not offered: the
	// console's Create button takes them.)
	{ "Fast forward", "Fast forward", EMU_BTN_FFORWARD, true },
};

std::vector<PadControl> controlsShown()
{
	std::vector<PadControl> rows;
	const bool arcade = ::settings.platform.isArcade();
	if (!arcade)
	{
		for (const PadControl& control : padControls)
			if (control.console != nullptr)
				rows.push_back(control);
		return rows;
	}
	// An arcade game's controls by the names the game gives them ("R UP", "SHOT1"), in
	// the order of its buttons; then the ones it has that are not buttons. The game's
	// fourth to fourteenth buttons are here too where it has them (a twin stick's second
	// lever is its fifth to eighth).
	static const DreamcastKey order[] = { DC_BTN_A, DC_BTN_B, DC_BTN_C, DC_BTN_X, DC_BTN_Y, DC_BTN_Z,
			DC_DPAD2_LEFT, DC_DPAD2_RIGHT, DC_BTN_9, DC_BTN_10, DC_BTN_11, DC_BTN_12, DC_BTN_13, DC_BTN_14 };
	for (DreamcastKey key : order)
	{
		const char *name = GetCurrentGameButtonName(key);
		const PadControl *known = nullptr;
		for (const PadControl& control : padControls)
			if (control.key == key && control.arcade != nullptr)
				known = &control;
		if (name != nullptr)
			rows.push_back({ nullptr, name, key });
		else if (known != nullptr)
			rows.push_back(*known);
	}
	for (const PadControl& control : padControls)
	{
		if (control.arcade == nullptr)
			continue;
		bool listed = false;
		for (const PadControl& row : rows)
			listed = listed || row.key == control.key;
		if (!listed)
		{
			PadControl row = control;
			if (const char *name = GetCurrentGameButtonName(control.key); name != nullptr && !control.emulator)
				row.arcade = name;
			rows.push_back(row);
		}
	}
	return rows;
}

// Whether a pad input code is one of the sticks' directions (ps5_pad.h).
bool isStickCode(u32 code)
{
	return code >= ps5::pad::StickCodeBase && code < ps5::pad::StickCodeBase + ps5::pad::StickDirections;
}

// The short name of a pad input code: "Square", "R stick left".
std::string inputCodeName(GamepadDevice& pad, u32 code)
{
	if (isStickCode(code))
	{
		static const char *const names[ps5::pad::StickDirections] = {
			"L stick up", "L stick down", "L stick left", "L stick right",
			"R stick up", "R stick down", "R stick left", "R stick right",
		};
		return names[code - ps5::pad::StickCodeBase];
	}
	const char *name = pad.get_button_name(code);
	return name != nullptr ? name : "Button " + std::to_string(code);
}

// The single-input button codes a control is on, in the game's layout: its
// buttons and, with sticks = true, the stick directions instead.
std::vector<u32> buttonCodesOf(const InputMapping& mapping, DreamcastKey key, bool sticks)
{
	std::vector<u32> codes;
	for (const InputMapping::ButtonCombo& combo : mapping.get_button_combos(0, key))
		if (combo.inputs.size() == 1 && combo.inputs.begin()->is_button()
				&& isStickCode(combo.inputs.begin()->code) == sticks)
			codes.push_back(combo.inputs.begin()->code);
	return codes;
}

// What drives a control besides the stick directions: its buttons (a combo of
// several as "A & B"), and the axis it is on. Empty when there is none.
std::string buttonsOf(GamepadDevice& pad, InputMapping& mapping, DreamcastKey key)
{
	std::string out;
	auto add = [&](const std::string& part) { out += (out.empty() ? "" : " + ") + part; };
	for (const InputMapping::ButtonCombo& combo : mapping.get_button_combos(0, key))
	{
		if (combo.inputs.size() == 1 && combo.inputs.begin()->is_button() && isStickCode(combo.inputs.begin()->code))
			continue;
		std::string part;
		for (const InputMapping::InputDef& input : combo.inputs)
		{
			std::string name;
			if (input.is_button())
				name = inputCodeName(pad, input.code);
			else
			{
				const char *axis = pad.get_axis_name(input.code);
				name = axis != nullptr ? axis : "Axis " + std::to_string(input.code);
			}
			part += (part.empty() ? "" : " & ") + name;
		}
		add(part);
	}
	const u32 axis = mapping.get_axis_code(0, key).first;
	if (axis != InputMapping::INVALID_CODE)
	{
		const char *name = pad.get_axis_name(axis);
		add(name != nullptr ? name : "Axis " + std::to_string(axis));
	}
	return out;
}

// The stick directions a control is on, as "R stick left + R stick up". Empty when none.
std::string sticksOf(GamepadDevice& pad, const InputMapping& mapping, DreamcastKey key)
{
	std::string out;
	for (u32 code : buttonCodesOf(mapping, key, true))
		out += (out.empty() ? "" : " + ") + inputCodeName(pad, code);
	return out;
}

// Everything a control is on: "Square + R stick left"; "Not set" for nothing.
std::string boundTo(GamepadDevice& pad, DreamcastKey key)
{
	const std::shared_ptr<InputMapping> mapping = pad.get_input_mapping();
	if (mapping == nullptr)
		return "";
	std::string out = buttonsOf(pad, *mapping, key);
	const std::string sticks = sticksOf(pad, *mapping, key);
	if (!sticks.empty())
		out += (out.empty() ? "" : " + ") + sticks;
	return out.empty() ? "Not set" : out;
}

// Whether a control has any stick direction in the game's layout.
bool hasStick(GamepadDevice& pad, DreamcastKey key)
{
	const std::shared_ptr<InputMapping> mapping = pad.get_input_mapping();
	return mapping != nullptr && !buttonCodesOf(*mapping, key, true).empty();
}

// Puts a control on a DualSense button, in the game's own layout (made now if
// the game had none). What the button did before, it no longer does. The
// control's other button leaves it; the stick directions it is on stay (they
// are added one by one, bindStick).
void bindControl(GamepadDevice& pad, DreamcastKey key, u32 bit)
{
	if (!pad.isPerGameMapping())
		pad.setPerGameMapping(true);
	const std::shared_ptr<InputMapping> mapping = pad.get_input_mapping();
	if (mapping == nullptr)
		return;
	const std::vector<u32> sticks = buttonCodesOf(*mapping, key, true);
	const bool onTrigger = bit == ps5::pad::L2 || bit == ps5::pad::R2;
	const u32 axis = bit == ps5::pad::L2 ? ps5::pad::AxisCodeL2 : ps5::pad::AxisCodeR2;
	if (onTrigger)
	{
		// L2 and R2 are an axis as well as a button: whatever was on the axis leaves it.
		const DreamcastKey before = mapping->get_axis_id(0, axis, true);
		if (before != EMU_AXIS_NONE)
			pad.clearAxisMapping(0, before);
	}
	// The button (this also takes it from the control that had it).
	mapping->set_button(0, key, ps5::pad::buttonCode(bit));
	pad.clearAxisMapping(0, key);
	if (onTrigger && (key == DC_AXIS_LT || key == DC_AXIS_RT))
	{
		// A Dreamcast trigger on L2 or R2 is pressed as far as they are.
		pad.clearButtonMapping(0, key);
		mapping->set_axis(0, key, axis, true);
	}
	// The stick directions it had, back on it.
	for (u32 code : sticks)
		mapping->add_button(0, key, code);
	mapping->set_dirty();
	pad.save_mapping();
}

// Adds a direction of a stick to a control, in the game's own layout: the
// control keeps its button (a camera on X and Y turned with the right stick as
// well). A control that had the direction before no longer has it.
void bindStick(GamepadDevice& pad, DreamcastKey key, u32 code)
{
	if (!pad.isPerGameMapping())
		pad.setPerGameMapping(true);
	const std::shared_ptr<InputMapping> mapping = pad.get_input_mapping();
	if (mapping == nullptr)
		return;
	mapping->add_button(0, key, code);
	mapping->set_dirty();
	pad.save_mapping();
}

// Takes the stick directions off a control, in the game's own layout; its button stays.
void unbindSticks(GamepadDevice& pad, DreamcastKey key)
{
	if (!pad.isPerGameMapping())
		pad.setPerGameMapping(true);
	const std::shared_ptr<InputMapping> mapping = pad.get_input_mapping();
	if (mapping == nullptr)
		return;
	std::vector<InputMapping::ButtonCombo> keep;
	for (const InputMapping::ButtonCombo& combo : mapping->get_button_combos(0, key))
		if (!(combo.inputs.size() == 1 && combo.inputs.begin()->is_button() && isStickCode(combo.inputs.begin()->code)))
			keep.push_back(combo);
	// Cleared (which also lets the control go, if a direction held it), then the rest back.
	pad.clearButtonMapping(0, key);
	for (const InputMapping::ButtonCombo& combo : keep)
		mapping->add_button(0, key, combo);
	mapping->set_dirty();
	pad.save_mapping();
}

// Takes a control off everything it is on (its button and its stick
// directions), in the game's own layout.
void unbindControl(GamepadDevice& pad, DreamcastKey key)
{
	if (!pad.isPerGameMapping())
		pad.setPerGameMapping(true);
	const std::shared_ptr<InputMapping> mapping = pad.get_input_mapping();
	if (mapping == nullptr)
		return;
	pad.clearButtonMapping(0, key);
	pad.clearAxisMapping(0, key);
	mapping->set_dirty();
	pad.save_mapping();
}

std::vector<GameOption> controlOptions()
{
	std::vector<GameOption> rows;
	for (const GameOption& option : gameOptions())
		if (isControlOption(option) && option.patch == nullptr)
			rows.push_back(option);
	// The profile first, then the right stick's, then the rest as the Settings have them.
	auto rank = [](const GameOption& option) {
		const std::string key = option.key != nullptr ? option.key : "";
		if (key == "ps5.PadProfile")
			return 0;
		if (key == "ps5.PadType" || key.rfind("ps5.PadMouse", 0) == 0 || key.rfind("ps5.PadAxis", 0) == 0
				|| key == "ps5.PadSmoothing" || key == "ps5.PadRightTurns" || key == "ps5.PadRightTriggers")
			return 1;
		return 2;
	};
	std::stable_sort(rows.begin(), rows.end(), [&](const GameOption& a, const GameOption& b) { return rank(a) < rank(b); });
	return rows;
}

void openControls()
{
	qm.controls = true;
	qm.controlFocus = 0;
	qm.controlScroll = 0;
	qm.listening = -1;
	qm.optionsDirty = false;
	// What is changed here is kept for this game: a setting that is the same as the Settings' leaves its section.
	config::Settings::instance().setPerGameConfig(true);
}

// ---- the picture: the Dreamcast controller, and what drives each of its controls
//
// A plain drawing of the Dreamcast controller's layout (the stick and the
// D-pad on the left, A B X Y on the right, Start between them, the triggers on
// top and the two slots in the middle), each control with the DualSense input
// that drives it. What the profile gives to the mouse or the keyboard is shown
// in the warm colour with what it does there instead: the controller no longer
// has it. Below the controller, what the DualSense has that the Dreamcast's
// does not: the right stick, L1, R1, L3, R3, the touch pad. The control the
// focused row is about is lit.

// What the picture lights.
enum class PadPart { None, A, B, X, Y, Start, Up, Down, Left, Right, Stick, LT, RT, Slot1, Slot2, RightStick, Extras, C, Z };

PadPart partOfKey(DreamcastKey key)
{
	switch (key)
	{
	case DC_BTN_A: return PadPart::A;
	case DC_BTN_B: return PadPart::B;
	case DC_BTN_X: return PadPart::X;
	case DC_BTN_Y: return PadPart::Y;
	case DC_BTN_C: return PadPart::C;
	case DC_BTN_Z: return PadPart::Z;
	case DC_BTN_START: return PadPart::Start;
	case DC_DPAD_UP: return PadPart::Up;
	case DC_DPAD_DOWN: return PadPart::Down;
	case DC_DPAD_LEFT: return PadPart::Left;
	case DC_DPAD_RIGHT: return PadPart::Right;
	case DC_AXIS_LT: return PadPart::LT;
	case DC_AXIS_RT: return PadPart::RT;
	default: return PadPart::Extras;
	}
}

PadPart partOfOption(const GameOption& option)
{
	const std::string key = option.key != nullptr ? option.key : "";
	if (key == "input.device1.1")
		return PadPart::Slot1;
	if (key == "input.device1.2")
		return PadPart::Slot2;
	if (key == "ps5.MicVolume")
		return config::MapleExpansionDevices[0][0] == MDT_Microphone ? PadPart::Slot1 : PadPart::Slot2;
	if (key.rfind("ps5.PadMouse", 0) == 0 || key.rfind("ps5.PadAxis", 0) == 0 || key == "ps5.PadSmoothing"
			|| key == "ps5.PadRightTurns" || key == "ps5.PadRightTriggers" || key == "ps5.PadType")
		return PadPart::RightStick;
	if (key == "ps5.TurboButtons" || key == "ps5.TurboRate")
		return PadPart::A;
	if (key == "ps5.StickAsDpad" || key == "ps5.LightGunAim")
		return PadPart::Stick;
	if (key == "ps5.PadProfile")
		return PadPart::Extras;
	return PadPart::None;
}

// What drives a Dreamcast control: the DualSense input's name, the stick
// directions it is on as well, and when the profile gives that input away,
// what it is there instead.
struct Driver
{
	std::string name;		// "Cross", "Not set"
	std::string sticks;		// "R stick left": also on these, under the name
	std::string instead;	// "Key Space": the controller no longer has it
};

Driver driverOf(GamepadDevice *pad, DreamcastKey key, const ps5::pad::bind::Profile& profile, bool profileLive)
{
	namespace B = ps5::pad::bind;
	Driver d;
	if (pad == nullptr)
	{
		d.name = "No controller";
		return d;
	}
	const std::shared_ptr<InputMapping> mapping = pad->get_input_mapping();
	if (mapping == nullptr)
		return d;
	d.name = buttonsOf(*pad, *mapping, key);
	d.sticks = sticksOf(*pad, *mapping, key);
	if (d.name.empty())
	{
		// On stick directions only: they are its name.
		d.name = d.sticks.empty() ? "Not set" : d.sticks;
		d.sticks.clear();
	}
	if (!profileLive)
		return d;
	int input = -1;
	const std::vector<u32> buttons = buttonCodesOf(*mapping, key, false);
	const u32 axis = mapping->get_axis_code(0, key).first;
	auto onButton = [&](u32 bit) {
		return std::find(buttons.begin(), buttons.end(), ps5::pad::buttonCode(bit)) != buttons.end();
	};
	for (int i = 0; i < B::Inputs && input < 0; i++)
	{
		const u32 bit = B::inputButton(i);
		if (bit != 0 && onButton(bit))
			input = i;
	}
	if (input < 0 && axis != InputMapping::INVALID_CODE)
		input = axis == ps5::pad::AxisCodeL2 ? 6 : axis == ps5::pad::AxisCodeR2 ? 7 : -1;
	if (input < 0)
	{
		// L2 and R2 as buttons.
		if (onButton(ps5::pad::L2))
			input = 6;
		else if (onButton(ps5::pad::R2))
			input = 7;
	}
	if (input >= 0 && profile.action[input] != B::Controller)
		d.instead = B::actionName(profile.action[input]);
	return d;
}

// The name of the control a pad input code is on in a layout ("X", "Button 4"), or "" for none.
std::string controlOnCode(InputMapping& mapping, u32 code)
{
	const InputMapping::InputSet input{ InputMapping::InputDef::from_button(code) };
	const DreamcastKey key = mapping.get_button_id(0, input);
	if (key == EMU_BTN_NONE)
		return "";
	const bool arcade = ::settings.platform.isArcade();
	for (const PadControl& control : controlsShown())
		if (control.key == key)
		{
			const char *name = arcade ? control.arcade : control.console;
			if (name != nullptr)
				return name;
		}
	return "a control";
}

const char *slotText(int device)
{
	switch (device)
	{
	case MDT_SegaVMU: return "Memory card";
	case MDT_PurupuruPack: return "Rumble pack";
	case MDT_Microphone: return "Microphone";
	case MDT_None: return "Empty";
	default: return "Other";
	}
}

void drawPadPicture(ImDrawList *dl, float x, float y, float w, PadPart lit)
{
	namespace B = ps5::pad::bind;
	const std::shared_ptr<GamepadDevice> pad = pad1();
	const B::Profile profile = B::current();
	// The profile's mouse and keys reach the game only in a Dreamcast game.
	const bool live = !::settings.platform.isArcade();
	const float h = w * 0.66f;
	const float cx = x + w / 2;
	const ImU32 body = col::rgba(226, 226, 232, 240);
	const ImU32 part = col::rgba(70, 72, 80, 255);
	const ImU32 partHi = col::rgba(150, 152, 160, 255);
	auto litColor = [&](PadPart p) { return p == lit ? col::accent : part; };
	auto P = [&](float fx, float fy) { return ImVec2(x + w * fx, y + h * fy); };

	// The triggers, behind the body.
	rect(dl, P(0.13f, 0).x, P(0, 0.02f).y, w * 0.20f, h * 0.16f, litColor(PadPart::LT), 14);
	rect(dl, P(0.67f, 0).x, P(0, 0.02f).y, w * 0.20f, h * 0.16f, litColor(PadPart::RT), 14);
	// The body: a wide top and two grips below it.
	dl->AddCircleFilled(V(P(0.25f, 0.70f).x, P(0, 0.70f).y), w * 0.17f * S, body, 48);
	dl->AddCircleFilled(V(P(0.75f, 0.70f).x, P(0, 0.70f).y), w * 0.17f * S, body, 48);
	rect(dl, P(0.04f, 0).x, P(0, 0.12f).y, w * 0.92f, h * 0.50f, body, h * 0.20f);

	// The slots, one opening in the middle of the top with the two in it.
	const float slotX = P(0.38f, 0).x, slotY = P(0, 0.18f).y, slotW = w * 0.24f, slotH = h * 0.26f;
	rect(dl, slotX, slotY, slotW, slotH, col::rgba(40, 42, 48, 255), 10);
	const int slots[2] = { config::MapleExpansionDevices[0][0], config::MapleExpansionDevices[0][1] };
	for (int i = 0; i < 2; i++)
	{
		const bool on = lit == (i == 0 ? PadPart::Slot1 : PadPart::Slot2);
		const float ry = slotY + 8 + i * (slotH - 8) / 2;
		if (on)
			rect(dl, slotX + 4, ry - 2, slotW - 8, (slotH - 8) / 2 - 2, col::accent, 8);
		text(dl, bold(), 16, slotX + 12, ry + 2, col::text, i == 0 ? "1" : "2");
		text(dl, regular(), 16, slotX + 30, ry + 2, on ? col::text : col::dim,
				fit(regular(), 16, slotText(slots[i]), slotW - 38).c_str());
	}

	// The stick, the D-pad, Start, A B X Y.
	const ImVec2 stick = P(0.19f, 0.34f);
	const float stickR = w * 0.062f;
	dl->AddCircleFilled(V(stick.x, stick.y), (stickR + 5) * S, partHi, 40);
	dl->AddCircleFilled(V(stick.x, stick.y), stickR * S, litColor(PadPart::Stick), 40);
	const ImVec2 dpad = P(0.27f, 0.66f);
	const float arm = w * 0.030f, len = w * 0.050f;
	const float dX = dpad.x, dY = dpad.y;
	rect(dl, dX - arm, dY - len - arm, arm * 2, (len + arm) * 2, part, 4);
	rect(dl, dX - len - arm, dY - arm, (len + arm) * 2, arm * 2, part, 4);
	if (lit == PadPart::Up) rect(dl, dX - arm, dY - len - arm, arm * 2, len, col::accent, 4);
	if (lit == PadPart::Down) rect(dl, dX - arm, dY + arm, arm * 2, len, col::accent, 4);
	if (lit == PadPart::Left) rect(dl, dX - len - arm, dY - arm, len, arm * 2, col::accent, 4);
	if (lit == PadPart::Right) rect(dl, dX + arm, dY - arm, len, arm * 2, col::accent, 4);
	const ImVec2 start = P(0.5f, 0.54f);
	if (lit == PadPart::Start)
		dl->AddCircleFilled(V(start.x, start.y), 20 * S, col::accent, 32);
	dl->AddTriangleFilled(V(start.x - 10, start.y - 11), V(start.x - 10, start.y + 11), V(start.x + 12, start.y), part);
	const ImVec2 faceAt = P(0.78f, 0.36f);
	const float fd = w * 0.058f, fr = w * 0.032f;
	struct Face { PadPart p; DreamcastKey key; float dx, dy; const char *n; ImU32 c; };
	const Face faces[4] = {
		{ PadPart::Y, DC_BTN_Y, 0, -fd, "Y", col::rgba(60, 170, 90, 255) },
		{ PadPart::B, DC_BTN_B, fd, 0, "B", col::rgba(60, 120, 220, 255) },
		{ PadPart::X, DC_BTN_X, -fd, 0, "X", col::rgba(236, 196, 50, 255) },
		{ PadPart::A, DC_BTN_A, 0, fd, "A", col::rgba(206, 62, 62, 255) },
	};
	for (const Face& f : faces)
	{
		if (f.p == lit)
			dl->AddCircleFilled(V(faceAt.x + f.dx, faceAt.y + f.dy), (fr + 7) * S, col::accent, 32);
		dl->AddCircleFilled(V(faceAt.x + f.dx, faceAt.y + f.dy), fr * S, f.c, 32);
		const ImVec2 ts = textSize(bold(), 19, f.n);
		text(dl, bold(), 19, faceAt.x + f.dx - ts.x / 2, faceAt.y + f.dy - ts.y / 2, col::rgba(255, 255, 255, 255), f.n);
	}

	// The captions: what drives each control, in a column on each side.
	// The stick directions a control is also on go on a line of their own under its name.
	auto caption = [&](PadPart p, const std::string& name, const std::string& instead, ImVec2 from, float ty, bool leftSide,
			const std::string& sticks = "") {
		const bool on = p == lit;
		const ImU32 c = on ? col::text : !instead.empty() ? col::warm : name == "Not set" ? col::faint : col::dim;
		const float edge = leftSide ? x - 16 : x + w + 16;
		dl->AddLine(V(from.x, from.y), V(edge + (leftSide ? 6 : -6), ty + 11), alpha(on ? col::accent : col::line, 0.95f), 1.5f * S);
		const std::string second = instead.empty() ? "" : "now " + instead;
		const std::string third = sticks.empty() ? "" : "+ " + sticks;
		const float nw = textSize(bold(), 19, name.c_str()).x;
		const float sw = second.empty() ? 0.f : textSize(regular(), 16, second.c_str()).x;
		const float tw = third.empty() ? 0.f : textSize(regular(), 16, third.c_str()).x;
		const float widest = std::max({ nw, sw, tw });
		const float lx = leftSide ? edge - widest : edge;
		const float thirdY = ty + (second.empty() ? 24 : 44);
		if (on)
			rect(dl, lx - 8, ty - 4, widest + 16, third.empty() ? (second.empty() ? 30 : 50) : thirdY - ty + 26,
					alpha(col::accent, 0.85f), 8);
		text(dl, bold(), 19, leftSide ? edge - nw : lx, ty, c, name.c_str());
		if (!second.empty())
		{
			// The controller no longer has it: struck through, and what it is now under it.
			const float nx = leftSide ? edge - nw : lx;
			dl->AddLine(V(nx, ty + 12), V(nx + nw, ty + 12), on ? col::text : col::warm, 1.5f * S);
			text(dl, regular(), 16, leftSide ? edge - sw : lx, ty + 24, on ? col::text : col::warm, second.c_str());
		}
		if (!third.empty())
			text(dl, regular(), 16, leftSide ? edge - tw : lx, thirdY, on ? col::text : col::dim, third.c_str());
	};
	auto control = [&](PadPart p, DreamcastKey key, ImVec2 from, float ty, bool leftSide) {
		const Driver d = driverOf(pad.get(), key, profile, live);
		caption(p, d.name, d.instead, from, ty, leftSide, d.sticks);
	};
	// The right stick's directions the layout has a control on: those axes are the
	// controls' alone (ps5_pad.cpp), not the triggers, the turn or the mouse as well.
	const std::shared_ptr<InputMapping> layout = pad != nullptr ? pad->get_input_mapping() : nullptr;
	const u32 sticksBound = ps5::pad::boundStickDirections(layout.get());
	const bool rightXBound = (sticksBound & ps5::pad::RightStickX) != 0;
	const bool rightYBound = (sticksBound & ps5::pad::RightStickY) != 0;
	// Left: the left trigger, the stick, the D-pad.
	// With the right stick as the triggers, each trigger has it as well.
	const bool stickTriggers = live && ps5::pad::PadRightTriggers != 0 && !profile.mouse && !rightXBound;
	auto trigger = [&](PadPart p, DreamcastKey key, ImVec2 from, float ty, bool leftSide, const char *side) {
		Driver d = driverOf(pad.get(), key, profile, live);
		if (stickTriggers)
			d.name += std::string(" or right stick ") + side;
		caption(p, d.name, d.instead, from, ty, leftSide, d.sticks);
	};
	trigger(PadPart::LT, DC_AXIS_LT, P(0.18f, 0.06f), y - 8, true, "left");
	{
		std::string keys;
		if (live)
			for (int i = 16; i < 20; i++)
				if (profile.action[i] != B::Controller)
					keys += (keys.empty() ? "" : ", ") + B::actionName(profile.action[i]);
		caption(PadPart::Stick, "Left stick", keys, ImVec2(stick.x - stickR, stick.y), y + h * 0.20f, true);
	}
	control(PadPart::Up, DC_DPAD_UP, ImVec2(dX, dY - len), y + h * 0.40f, true);
	control(PadPart::Left, DC_DPAD_LEFT, ImVec2(dX - len, dY), y + h * 0.56f, true);
	control(PadPart::Down, DC_DPAD_DOWN, ImVec2(dX, dY + len), y + h * 0.72f, true);
	control(PadPart::Right, DC_DPAD_RIGHT, ImVec2(dX + len, dY), y + h * 0.88f, true);
	// Right: the right trigger, Y, B, X, A, Start.
	trigger(PadPart::RT, DC_AXIS_RT, P(0.82f, 0.06f), y - 8, false, "right");
	control(PadPart::Y, DC_BTN_Y, ImVec2(faceAt.x + fr, faceAt.y - fd), y + h * 0.16f, false);
	control(PadPart::B, DC_BTN_B, ImVec2(faceAt.x + fd + fr, faceAt.y), y + h * 0.32f, false);
	control(PadPart::X, DC_BTN_X, ImVec2(faceAt.x - fd, faceAt.y + fr), y + h * 0.48f, false);
	control(PadPart::A, DC_BTN_A, ImVec2(faceAt.x + fr, faceAt.y + fd), y + h * 0.64f, false);
	control(PadPart::Start, DC_BTN_START, ImVec2(start.x + 12, start.y), y + h * 0.88f, false);

	// What the DualSense has beyond the Dreamcast controller.
	float ey = y + h + 40;
	text(dl, bold(), 20, x, ey, col::text, "Beyond the Dreamcast controller");
	ey += 34;
	auto extra = [&](const char *name, const std::string& what, bool warm, bool on) {
		const std::string line = fit(regular(), 19, what, w - 170);
		if (on)
			rect(dl, x - 8, ey - 4, w + 16, 30, alpha(col::accent, 0.85f), 8);
		text(dl, bold(), 19, x, ey, on ? col::text : col::dim, name);
		text(dl, regular(), 19, x + 160, ey, on ? col::text : warm ? col::warm : col::faint, line.c_str());
		ey += 30;
	};
	std::string right;
	if (rightXBound || rightYBound)
	{
		// The controls of the layout on its directions: "X (left), Y (right)". An axis with
		// none of them on it does what the options say, which is shown after them.
		static const struct { int direction; const char *name; } dirs[] = {
			{ ps5::pad::StickRightUp, "up" }, { ps5::pad::StickRightDown, "down" },
			{ ps5::pad::StickRightLeft, "left" }, { ps5::pad::StickRightRight, "right" },
		};
		for (const auto& dir : dirs)
			if (sticksBound & (1u << dir.direction))
			{
				const std::string name = controlOnCode(*layout, ps5::pad::StickCodeBase + (u32)dir.direction);
				right += (right.empty() ? "" : ", ") + name + " (" + dir.name + ")";
			}
		if (live && profile.mouse)
			right += rightXBound && rightYBound ? "" : rightXBound ? "; up, down: the mouse" : "; left, right: the mouse";
		else if (!rightXBound && live && ps5::pad::PadRightTriggers != 0)
			right += "; left, right: the L and R triggers";
		else if (!rightXBound && ps5::pad::PadRightTurns != 0)
			right += "; left, right: turns";
	}
	else if (live && profile.mouse)
		right = "The mouse";
	else if (live && ps5::pad::PadRightTriggers != 0)
		right = "The L and R triggers (left, right)";
	else if (ps5::pad::PadRightTurns != 0)
		right = "Turns, as the left stick does";
	else if (ps5::pad::PadType == ps5::pad::PadTypeSecondStick)
		right = "The second stick";
	else
		right = "Nothing in most games";
	extra("Right stick", right, live && profile.mouse && !(rightXBound && rightYBound), lit == PadPart::RightStick);
	// L1, R1, L3, R3, touch pad: the Dreamcast control on them, or the profile's action.
	struct Extra { int input; u32 bit; };
	const Extra extras[] = { { 4, ps5::pad::L1 }, { 5, ps5::pad::R1 }, { 8, ps5::pad::L3 }, { 9, ps5::pad::R3 } };
	for (const Extra& e : extras)
	{
		std::string what;
		bool warm = false;
		if (live && profile.action[e.input] != B::Controller)
		{
			what = B::actionName(profile.action[e.input]);
			warm = true;
		}
		else if (pad != nullptr)
		{
			// The control of the layout that is on this button, if one is.
			const std::shared_ptr<InputMapping> mapping = pad->get_input_mapping();
			what = "Nothing";
			if (mapping != nullptr)
				for (const PadControl& control : padControls)
				{
					// A control can be on more than one input: any of them.
					const std::vector<u32> codes = buttonCodesOf(*mapping, control.key, false);
					if (std::find(codes.begin(), codes.end(), ps5::pad::buttonCode(e.bit)) != codes.end())
					{
						const char *name = ::settings.platform.isArcade() ? control.arcade : control.console;
						if (name != nullptr)
							what = name;
					}
				}
		}
		const bool on = lit == PadPart::Extras || (lit == PadPart::C && e.input == 5) || (lit == PadPart::Z && e.input == 4);
		extra(B::inputName(e.input), what, warm, on && lit != PadPart::Extras ? true : false);
	}
	extra("Touch pad", "The quick menu", false, false);
	text(dl, regular(), 18, x, ey + 6, col::faint,
			std::string("Profile: ").append(B::profileName(B::chosen())).append(live ? "" : " (Dreamcast games only)").c_str(), w);
}

void controlsPage(ImDrawList *dl, float px, float pw, float top)
{
	namespace B = ps5::pad::bind;
	const std::shared_ptr<GamepadDevice> pad = pad1();
	const std::vector<PadControl> controls = controlsShown();
	const std::vector<GameOption> options = controlOptions();
	const bool arcade = ::settings.platform.isArcade();
	const int count = (int)controls.size();
	const int optionCount = (int)options.size();
	// A dialog over the page (the profiles) takes the pad.
	if (bindsUi.open)
	{
		const Input given = in;
		in = Input{};
		bindsDialog(ImGui::GetForegroundDrawList(), given);
	}
	// The rows: whose layout this is and the profiles' screen; then the
	// controller's options (the profile among them); then the Dreamcast's
	// controls, each on its DualSense button.
	enum { RowLayout, RowProfiles, Head };
	const int optionsAt = Head;
	const int controlsAt = optionsAt + optionCount;
	const int rows = controlsAt + count;
	const bool own = pad != nullptr && pad->isPerGameMapping();
	const int f = qm.controlFocus;
	const bool onOption = f >= optionsAt && f < controlsAt;
	const bool onControl = f >= controlsAt && f < rows;
	const PadControl *focusedControl = onControl ? &controls[f - controlsAt] : nullptr;
	// The focused row is one of the emulator's own controls, and is on a button.
	const bool removable = pad != nullptr && qm.listening < 0 && focusedControl != nullptr && focusedControl->emulator
			&& boundTo(*pad, focusedControl->key) != "Not set";
	// The focused row is on a stick direction as well: Square takes those off it (first).
	const bool sticksOff = pad != nullptr && qm.listening < 0 && focusedControl != nullptr && hasStick(*pad, focusedControl->key);

	if (qm.listening >= 0)
	{
		// Waiting for the button: the first one pressed once all were let go.
		const ps5::pad::State& state = ps5::pad::player1();
		const u32 held = state.buttons & ~ps5::pad::Intercepted;
		// A stick pushed most of its way is taken as a button: a lever's direction. It is
		// added to the control (bindStick), which keeps its button; a button replaces the
		// control's button and keeps its directions (bindControl).
		const int stick = ps5::pad::stickDirectionHeld(state, 0.75f);
		if (!qm.listenArmed)
			qm.listenArmed = held == 0 && ps5::pad::stickDirectionHeld(state, 0.3f) < 0;
		else if (state.pressed & ps5::pad::TouchPad)
			qm.listening = -1;
		else if (const u32 pressed = state.pressed & ~(ps5::pad::Intercepted | ps5::pad::TouchPad); pressed != 0 && pad != nullptr)
		{
			bindControl(*pad, controls[qm.listening - controlsAt].key, pressed & (0u - pressed));
			qm.listening = -1;
		}
		else if (stick >= 0 && pad != nullptr)
		{
			bindStick(*pad, controls[qm.listening - controlsAt].key, ps5::pad::StickCodeBase + (u32)stick);
			qm.listening = -1;
		}
		if (qm.listening >= 0 && timeNow > qm.listenAt + 8)
			qm.listening = -1;
	}
	else
	{
		// A move is the whole of this frame's input: what is below was worked out for the row
		// the focus was on (onOption, focusedControl), and is not used on another one.
		const int before = qm.controlFocus;
		if (in.up && qm.controlFocus > 0) qm.controlFocus--;
		if (in.down && qm.controlFocus < rows - 1) qm.controlFocus++;
		if (in.l2) qm.controlFocus = std::max(0, qm.controlFocus - 8);
		if (in.r2) qm.controlFocus = std::min(rows - 1, qm.controlFocus + 8);
		if (qm.controlFocus != before)
			;
		else if (qm.controlFocus == RowLayout && pad != nullptr && own && (in.accept || in.square))
		{
			// Back to the layout every game has: the game's own is deleted.
			pad->setPerGameMapping(false);
			GamepadDevice::load_system_mappings();
		}
		else if (qm.controlFocus == RowProfiles && in.accept)
			openBinds();
		else if (onOption)
		{
			const GameOption& option = options[qm.controlFocus - optionsAt];
			const int choice = choiceOf(option, option.get());
			const int last = (int)option.values.size() - 1;
			int next = choice;
			if (in.left && choice > 0) next = choice - 1;
			else if (in.right && choice < last) next = choice + 1;
			else if (in.accept) next = choice >= last ? 0 : choice + 1;
			if (next != choice && next >= 0)
			{
				option.set(option.values[next]);
				qm.optionsDirty = true;
			}
			else if (in.square && option.get() != settingsValue(option))
			{
				option.set(settingsValue(option));
				qm.optionsDirty = true;
			}
		}
		else if (pad != nullptr && onControl && in.accept)
		{
			qm.listening = qm.controlFocus;
			qm.listenArmed = false;
			qm.listenAt = timeNow;
		}
		else if (sticksOff && in.square)
			unbindSticks(*pad, focusedControl->key);
		else if (removable && in.square)
			unbindControl(*pad, focusedControl->key);
		if (in.back || in.options)
		{
			qm.controls = false;
			if (qm.optionsDirty)
				SaveSettings();
			qm.optionsDirty = false;
		}
	}

	// From here on, the row the focus is on now.
	const bool onOptionNow = qm.controlFocus >= optionsAt && qm.controlFocus < controlsAt;
	const PadControl *controlNow = qm.controlFocus >= controlsAt && qm.controlFocus < rows ? &controls[qm.controlFocus - controlsAt] : nullptr;
	const bool removableNow = pad != nullptr && qm.listening < 0 && controlNow != nullptr && controlNow->emulator
			&& boundTo(*pad, controlNow->key) != "Not set";
	// What the bottom bar offers for this row (the hints are drawn with the menu's).
	qm.controlCross = qm.controlFocus == RowLayout ? (own ? "As for every game" : "")
			: qm.controlFocus == RowProfiles ? "Open" : onOptionNow ? "Next" : "Change";
	const bool sticksOffNow = pad != nullptr && qm.listening < 0 && controlNow != nullptr && hasStick(*pad, controlNow->key);
	qm.controlSquare = sticksOffNow ? "No stick"
			: removableNow ? "No button"
			: onOptionNow && options[qm.controlFocus - optionsAt].get() != settingsValue(options[qm.controlFocus - optionsAt]) ? "As in Settings"
			: "";

	pageName(px, top, ICON_FA_GAMEPAD, "Controls");
	{
		const char *scope = "For this game only";
		const ImVec2 ss = textSize(regular(), 22, scope);
		text(dl, regular(), 22, px + pw - 60 - ss.x, top - 52, col::faint, scope);
	}

	// The list on the left, the picture on the right (when the panel is wide enough for it).
	const bool picture = pw >= 1400;
	const float listW = picture ? 760.f : pw;
	const float rowH = 58, noteH = 92;
	const float viewH = H - 96 - noteH - top;
	const float visible = viewH / rowH;
	const float target = std::clamp((float)qm.controlFocus - (visible - 1) / 2, 0.f, std::max(0.f, (float)rows - visible));
	qm.controlScroll = approach(qm.controlScroll, target, 18);
	dl->PushClipRect(V(px, top), V(px + listW, top + viewH), true);
	for (int i = 0; i < rows; i++)
	{
		const float y = top + (i - qm.controlScroll) * rowH;
		if (y > top + viewH || y + rowH < top - rowH)
			continue;
		const bool on = i == qm.controlFocus;
		const bool waiting = i == qm.listening;
		// A thin line where the controller's options end and the controls begin.
		if (i == controlsAt || i == optionsAt)
			rect(dl, px + 48, y - 1, listW - 96, 1, col::line);
		if (on)
			focusBar(px + 26, y + 2, listW - 52, rowH - 6, waiting ? col::warm : col::accent);
		const float right = px + listW - 60, cy = y + rowH / 2 - 1;
		std::string label, value;
		bool dot = false, amiss = false, arrows = false;
		if (i == RowLayout)
		{
			label = "Layout";
			value = own ? "This game's own" : "As for every game";
			dot = own;
		}
		else if (i == RowProfiles)
		{
			label = "Controller profiles";
			value = "Open";
		}
		else if (i < controlsAt)
		{
			const GameOption& option = options[i - optionsAt];
			const int v = option.get();
			label = option.label;
			const int choice = choiceOf(option, v);
			value = choice < 0 ? oddValue(option, v) : option.names[choice];
			dot = v != settingsValue(option);
			arrows = on;
		}
		else
		{
			const PadControl& control = controls[i - controlsAt];
			label = arcade ? control.arcade : control.console;
			value = waiting ? "Press a button..." : pad != nullptr ? boundTo(*pad, control.key) : "No controller";
			// A Dreamcast control on no button is amiss; one of the emulator's own is not.
			amiss = value == "Not set" && !control.emulator;
		}
		if (dot)
			dl->AddCircleFilled(V(px + 54, cy), 5 * S, on ? col::text : col::accent);
		text(dl, bold(), 23, px + 72, y + 15, on || dot ? col::text : col::dim, fit(bold(), 23, label, listW * 0.5f).c_str());
		value = fit(regular(), 23, value, listW * 0.36f);
		const ImVec2 vs = textSize(regular(), 23, value.c_str());
		const float pulse = waiting ? 0.6f + 0.4f * std::sin((float)timeNow * 6.f) : 1.f;
		const float vx = right - (arrows ? 22 : 0) - vs.x;
		text(dl, regular(), 23, vx, cy - vs.y / 2,
				alpha(on || dot ? col::text : amiss ? col::warm : col::faint, pulse), value.c_str());
		if (arrows)
		{
			dl->AddTriangleFilled(V(vx - 20, cy), V(vx - 8, cy - 10), V(vx - 8, cy + 10), col::text);
			dl->AddTriangleFilled(V(right, cy), V(right - 12, cy - 10), V(right - 12, cy + 10), col::text);
		}
	}
	dl->PopClipRect();

	// The note under the list.
	std::string note;
	bool nextStart = false;
	if (qm.listening >= 0)
		note = "Press the DualSense button for it (in place of its button), or push a stick all the way to add that "
				"direction (it keeps its button). The touch pad leaves it as it is.";
	else if (qm.controlFocus == RowLayout)
		note = own ? "This game has a layout of its own. Cross puts it back to the one every game has."
				: "This game uses the layout every game has. Changing a button below gives it one of its own.";
	else if (qm.controlFocus == RowProfiles)
		note = "The profiles themselves: the four built in, and four of your own to change. Controller profile, below, picks this game's.";
	else if (onOptionNow)
	{
		const GameOption& option = options[qm.controlFocus - optionsAt];
		note = option.desc;
		nextStart = option.nextStart;
		if (option.nextStart)
			note += ".\nTakes effect the next time this game starts.";
		else if (option.key == nullptr)
			note += ".\nThe controller's own: the same for every game.";
	}
	else if (controlNow != nullptr && controlNow->emulator)
		note = "A press turns fast forward on, the next one off: not in netplay. Cross, then the button for it; "
				"Square takes it off its stick directions, then off its button. L3 and R3 are free in Dreamcast games.";
	else
	{
		note = "Cross, then a button for it, or push a stick to add that direction (it keeps its button). "
				"Square takes the directions off. An input another control had leaves it.";
		// The right stick can be a control's and something of the options' at once: the control has it.
		const u32 bound = ps5::pad::boundStickDirections(pad != nullptr ? pad->get_input_mapping().get() : nullptr);
		const bool xBound = (bound & ps5::pad::RightStickX) != 0, yBound = (bound & ps5::pad::RightStickY) != 0;
		const ps5::pad::bind::Profile profile = B::current();
		if (!arcade && (xBound || yBound) && profile.mouse)
			note += "\nThe right stick's bound directions do not move the mouse.";
		else if (!arcade && xBound && (ps5::pad::PadRightTriggers != 0 || ps5::pad::PadRightTurns != 0))
			note += ps5::pad::PadRightTriggers != 0 ? "\nRight stick as the triggers is off while its left or right has a control."
					: "\nRight stick turns is off while its left or right has a control.";
	}
	text(dl, regular(), 20, px + 56, top + viewH + 14, nextStart ? col::dim : col::faint, note.c_str(), listW - 112);

	if (picture)
	{
		PadPart lit = PadPart::None;
		if (controlNow != nullptr)
			lit = partOfKey(controlNow->key);
		else if (onOptionNow)
			lit = partOfOption(options[qm.controlFocus - optionsAt]);
		else if (qm.controlFocus == RowProfiles)
			lit = PadPart::Extras;
		const float area = pw - listW;
		const float w = std::min(560.f, area - 340);
		drawPadPicture(dl, px + listW + (area - w) / 2, top + 30, w, lit);
	}
}

// ---- the Rewind page: the moments of the last minutes, the newest first

std::string agoText(double seconds)
{
	const int whole = std::max(1, (int)std::lround(seconds));
	if (whole < 60)
		return std::to_string(whole) + (whole == 1 ? " second ago" : " seconds ago");
	const int minutes = whole / 60, rest = whole % 60;
	return std::to_string(minutes) + " min" + (rest == 0 ? "" : " " + std::to_string(rest) + " s") + " ago";
}

void openRewind()
{
	qm.rewind = true;
	qm.rewindFocus = 0;
	qm.rewindScroll = 0;
	qm.rewindNote.clear();
	// The emulator is stopped while the menu is up: the list stays as it is.
	qm.rewindPoints = ps5::rewind::points();
}

// True when the game went back and the menu closes.
bool rewindPage(ImDrawList *dl, float px, float pw, float top)
{
	const int rows = (int)qm.rewindPoints.size();
	bool went = false;
	if (in.up && qm.rewindFocus > 0) qm.rewindFocus--;
	if (in.down && qm.rewindFocus < rows - 1) qm.rewindFocus++;
	if (in.l2) qm.rewindFocus = std::max(0, qm.rewindFocus - 8);
	if (in.r2) qm.rewindFocus = std::min(std::max(0, rows - 1), qm.rewindFocus + 8);
	if (in.accept && rows > 0)
	{
		using ps5::rewind::Result;
		switch (ps5::rewind::restore((size_t)qm.rewindFocus))
		{
		case Result::Ok:
			went = true;
			break;
		case Result::NoMemory:
			qm.rewindNote = "Not enough memory to go back now.";
			break;
		case Result::LoadFailed:
			// As a state that did not load: the machine is part one moment and part another.
			qm.rewindNote = "Going back failed, and the game may no longer run right: load a state, or restart it.";
			qm.rewindPoints.clear();
			break;
		case Result::Unavailable:
			qm.rewindNote = "This game cannot be rewound now.";
			break;
		case Result::Corrupt:
			qm.rewindNote = "That moment could not be read back. Nothing was changed.";
			break;
		case Result::EmulatorRunning:
			qm.rewindNote = "The game was not stopped. Nothing was changed.";
			break;
		default:
			qm.rewindNote = "That moment is no longer kept.";
			qm.rewindPoints = ps5::rewind::points();
			break;
		}
		if (!went)
			ps5::sound::cue(ps5::sound::Cue::Refuse);
		qm.rewindFocus = std::clamp(qm.rewindFocus, 0, std::max(0, (int)qm.rewindPoints.size() - 1));
	}
	if (in.back || in.options)
		qm.rewind = false;

	pageName(px, top, ICON_FA_BACKWARD, "Rewind");
	const float rowH = 62;
	const float noteH = 92;
	const float viewH = H - 96 - noteH - top;
	const float visible = viewH / rowH;
	const int count = (int)qm.rewindPoints.size();
	const float target = std::clamp((float)qm.rewindFocus - (visible - 1) / 2, 0.f, std::max(0.f, (float)count - visible));
	qm.rewindScroll = approach(qm.rewindScroll, target, 18);
	dl->PushClipRect(V(px, top - 8), V(px + pw, top + viewH), true);
	for (int i = 0; i < count; i++)
	{
		const float y = top + (i - qm.rewindScroll) * rowH;
		if (y > top + viewH || y + rowH < top - rowH)
			continue;
		pui::kit::Line l;
		l.icon = ICON_FA_CLOCK_ROTATE_LEFT;
		l.label = agoText(qm.rewindPoints[i].secondsAgo);
		pageLine(px, pw, y, rowH, l, i == qm.rewindFocus);
	}
	dl->PopClipRect();
	if (count == 0 && qm.rewindNote.empty())
		text(dl, regular(), 22, px + 56, top + 24, col::faint,
				"Nothing to go back to yet: a moment is kept every few seconds of play.", pw - 112);
	text(dl, regular(), 20, px + 56, top + viewH + 14, qm.rewindNote.empty() ? col::faint : col::warm,
			!qm.rewindNote.empty() ? qm.rewindNote.c_str()
			: "The whole machine goes back to that moment, its memory cards too: what the game saved since is undone.\nThe moments after it are forgotten.",
			pw - 112);
	return went;
}

// ---- the Achievements page: the running game's, as the site groups them

void openAchievements()
{
	qm.trophies = true;
	qm.trophyFocus = 0;
	qm.trophyScroll = 0;
	qm.trophyGame = achievements::getCurrentGame();
	qm.trophyList = achievements::getAchievementList();
}

void achievementsPage(ImDrawList *dl, float px, float pw, float top)
{
	const int count = (int)qm.trophyList.size();
	if (in.up && qm.trophyFocus > 0) qm.trophyFocus--;
	if (in.down && qm.trophyFocus < count - 1) qm.trophyFocus++;
	if (in.l2) qm.trophyFocus = std::max(0, qm.trophyFocus - 6);
	if (in.r2) qm.trophyFocus = std::min(std::max(0, count - 1), qm.trophyFocus + 6);
	if (in.back || in.options)
		qm.trophies = false;

	pageName(px, top, ICON_FA_TROPHY, "Achievements");
	{
		const achievements::Game& game = qm.trophyGame;
		const std::string sum = std::to_string(game.unlockedAchievements) + " of " + std::to_string(game.totalAchievements)
				+ ", " + std::to_string(game.points) + " of " + std::to_string(game.totalPoints) + " points";
		const ImVec2 ss = textSize(regular(), 22, sum.c_str());
		text(dl, regular(), 22, px + pw - 60 - ss.x, top - 52, col::dim, sum.c_str());
	}
	// Each achievement is a row; where the site's group changes, its name is a
	// line above the row.
	const auto newGroup = [&](int i) {
		return i == 0 || qm.trophyList[i].bucketType != qm.trophyList[i - 1].bucketType
				|| qm.trophyList[i].subset != qm.trophyList[i - 1].subset;
	};
	// The set's name is only said when the game has more than one.
	const bool subsets = std::any_of(qm.trophyList.begin(), qm.trophyList.end(),
			[&](const achievements::Achievement& a) { return a.subset != qm.trophyList.front().subset; });
	const float rowH = 92, headH = 46;
	const float noteH = 92;
	const float viewH = H - 96 - noteH - top;
	std::vector<float> at(count + 1, 0.f);
	float total = 0;
	for (int i = 0; i < count; i++)
	{
		if (newGroup(i))
			total += headH;
		at[i] = total;
		total += rowH;
	}
	const float focusY = count > 0 ? at[std::clamp(qm.trophyFocus, 0, count - 1)] : 0;
	const float target = std::clamp(focusY - (viewH - rowH) / 2, 0.f, std::max(0.f, total - viewH));
	qm.trophyScroll = approach(qm.trophyScroll, target, 18);
	dl->PushClipRect(V(px, top), V(px + pw, top + viewH), true);
	for (int i = 0; i < count; i++)
	{
		const achievements::Achievement& one = qm.trophyList[i];
		const float y = top + at[i] - qm.trophyScroll;
		if (y > top + viewH || y + rowH < top - headH)
			continue;
		if (newGroup(i))
		{
			// The names rcheevos gives its groups (rc_client.h's RC_CLIENT_ACHIEVEMENT_BUCKET_*).
			static const char * const groups[] = { "Achievements", "Locked", "Unlocked", "Unsupported", "Unofficial",
					"Recently Unlocked", "Active Challenges", "Almost There", "Unlocks Not Synced to Server" };
			const bool known = one.bucketType > 0 && one.bucketType < (int)std::size(groups);
			const std::string group = groups[known ? one.bucketType : 0];
			const bool open = group == "Unlocked" || group == "Recently Unlocked";
			const std::string head = std::string(open ? ICON_FA_LOCK_OPEN : ICON_FA_LOCK) + "   " + group + (subsets ? one.subset : "");
			text(dl, bold(), 20, px + 56, y - headH + 14, col::faint, head.c_str());
		}
		const bool on = i == qm.trophyFocus;
		if (on)
			focusBar(px + 26, y + 2, pw - 52, rowH - 6, col::accent);
		const float side = 68;
		ImguiFileTexture picture(one.image);
		const ImTextureID id = picture.getId();
		if (id != ImTextureID())
			imageFill(dl, id, px + 48, y + (rowH - 4 - side) / 2, side, side, 8);
		else
		{
			rect(dl, px + 48, y + (rowH - 4 - side) / 2, side, side, on ? alpha(col::text, 0.2f) : col::card, 8);
			const ImVec2 is = textSize(regular(), 26, ICON_FA_TROPHY);
			text(dl, regular(), 26, px + 48 + (side - is.x) / 2, y + (rowH - 4 - is.y) / 2, on ? col::text : col::faint, ICON_FA_TROPHY);
		}
		const float tx = px + 48 + side + 20;
		float tw = pw - (tx - px) - 64;
		if (!one.status.empty())
		{
			// How far along it is ("12/50"), on the right.
			const ImVec2 ps = textSize(regular(), 22, one.status.c_str());
			text(dl, regular(), 22, px + pw - 60 - ps.x, y + 16, on ? col::text : col::dim, one.status.c_str());
			tw -= ps.x + 24;
		}
		text(dl, bold(), 24, tx, y + 12, on ? col::text : col::dim, fit(bold(), 24, one.title, tw).c_str());
		text(dl, regular(), 20, tx, y + 48, on ? col::text : col::faint,
				fit(regular(), 20, one.description, pw - (tx - px) - 64).c_str());
	}
	dl->PopClipRect();
	if (count == 0)
		text(dl, regular(), 22, px + 56, top + 24, col::faint, "The site has no achievements for this game.", pw - 112);
	else
	{
		// The focused one's description in full, when its row cut it short.
		const achievements::Achievement& one = qm.trophyList[std::clamp(qm.trophyFocus, 0, count - 1)];
		if (fit(regular(), 20, one.description, pw - (48 + 68 + 20) - 64) != one.description)
			text(dl, regular(), 20, px + 56, top + viewH + 14, col::dim, one.description.c_str(), pw - 112);
	}
}

// ---- the running game's discs
//
// What "Insert disc" offers first: the discs of the running game's set. A set
// is the library's (discs named "Disc 1", "Disc 2"), else the discs in the
// same folder whose header (IP.BIN) says they are of the same set as the disc
// that was in the drive ("1/2" and "2/2" of one product number). A game is
// on several discs when it has such a set or its header says so; only then
// has the quick menu "Open disc lid".
struct RunningDisc
{
	std::string path;
	int number = 0;			// 1 for the first disc, 0 when not known
	std::string title;
};

struct RunningDiscs
{
	std::string forPath;	// the disc in the drive these were found for
	bool several = false;	// the game is on more than one disc
	std::vector<RunningDisc> discs;		// the set, in disc order (the one in the drive too)
} runningDiscs;

// Looked for again when another disc went in, and not while the lid is open
// (the drive's header is then empty).
const RunningDiscs& findRunningDiscs()
{
	RunningDiscs& r = runningDiscs;
	const std::string path = !insertedPath.empty() ? insertedPath : ::settings.content.path;
	if (path == r.forPath || gdr::isOpen())
		return r;
	r = RunningDiscs();
	r.forPath = path;
	if (!::settings.platform.isConsole() || path.empty())
		return r;
	for (const Game& g : games)
		if (g.media.path == path && !g.set.empty())
		{
			const auto set = discSets.find(g.set);
			if (set != discSets.end())
				for (size_t i : set->second)
					r.discs.push_back({ games[i].media.path, games[i].discOrder,
							!games[i].fullTitle.empty() ? games[i].fullTitle : games[i].title });
		}
	const ip_meta_t meta = currentDiscMeta();
	r.several = r.discs.size() > 1 || meta.discCount() > 1;
	if (r.discs.empty() && meta.discCount() > 1)
	{
		// The disc's header says it is one of several and the file names make no
		// set: the discs beside it, from a local folder (a share's would each be
		// a wait), whose header is of its set.
		const std::string folder = path.substr(0, path.find_last_of('/') + 1);
		for (const Game& g : games)
		{
			if (!g.disc || g.media.arcade || g.source == Network || g.source == Disc
					|| g.media.path.compare(0, folder.size(), folder) != 0
					|| g.media.path.find('/', folder.size()) != std::string::npos)
				continue;
			ip_meta_t other;
			if (g.media.path == path)
				r.discs.push_back({ path, meta.discNumber(), g.title });
			else if (readDiscMeta(g.media.path, other) && sameDiscSet(meta, other))
				r.discs.push_back({ g.media.path, other.discNumber(), g.title });
		}
		std::sort(r.discs.begin(), r.discs.end(), [](const RunningDisc& a, const RunningDisc& b) { return a.number < b.number; });
		if (r.discs.size() < 2)
			r.discs.clear();
	}
	ps5::diag::mark("discs: the running game is %s (header %d of %d); %zu discs of its set found",
			r.several ? "on several discs" : "on one disc", meta.discNumber(), meta.discCount(), r.discs.size());
	return r;
}

// One of the set into the open drive, as the library's disc list does it.
void insertRunningDisc(const std::string& path)
{
	if (discSwap.active)
	{
		ps5::sound::cue(ps5::sound::Cue::Refuse);
		return;
	}
	for (Game& g : games)
		if (g.media.path == path)
		{
			launch(g, true);
			// A network disc goes in off this thread: the disc list's screen waits for it, as
			// it does for one chosen there. The touch pad resumes the game from the quick menu,
			// not from there, so the game stays stopped until the disc is in.
			if (discSwap.active)
			{
				discSwap.fromQuickMenu = true;
				gui_setState(GuiState::SelectDisk);
			}
			return;
		}
	insertedPath = path;
	try {
		emu.insertGdrom(path);
		gui_setState(GuiState::Closed);
	} catch (const FlycastException& e) {
		gui_error(e.what());
	}
}

// ---- a memory card swapped while the game runs
//
// "Swap memory card" pulls the card out of the first controller's first slot
// and puts another card file in, as a hand would (maple_unplug_expansion and
// maple_plug_expansion, core/hw/maple/maple_cfg.h). The quick menu is open,
// so the emulator is stopped: the Maple devices may be changed from here.
//
// The slot's own card is the file hostfs::getVmuPath() names for it (the
// game's own card or vmu_save_A1.bin); another card is handed to
// maple_plug_expansion as its file, since the console has no file links.
// Nothing of this is saved: the next start of the game (or a change of the
// controller's devices, or loading a state) has its own card back.
struct CardSwap
{
	std::mutex mutex;
	std::string inSlot;			// the card in the slot now; empty: the one the settings give
	std::string forGame;		// the game it is for
	bool waiting = false;		// VMUPath and the link wait for the card to go in
	std::string vmuPath;		// VMUPath to give back
	std::string link;
	bool listening = false;
	// The quick menu's choice: each card's path and name, and the one shown.
	std::vector<std::pair<std::string, std::string>> choices;
	int choice = 0;
	bool stale = true;			// read again as the menu opens
} cardSwap;

// On the emulator's thread (or when it has stopped): the folder given back.
void cardSwapDone(bool loaded)
{
	std::lock_guard<std::mutex> lock(cardSwap.mutex);
	if (cardSwap.waiting)
	{
		config::VMUPath.override(cardSwap.vmuPath);
		if (!cardSwap.link.empty())
			unlink(cardSwap.link.c_str());
		cardSwap.waiting = false;
		ps5::diag::mark("cards: the card swapped into port A, slot 1 is in");
	}
	if (loaded)
		cardSwap.inSlot.clear();	// a state has the card it was saved with
}

void listenCardSwap()
{
	if (cardSwap.listening)
		return;
	cardSwap.listening = true;
	EventManager::listen(Event::VBlank, [](Event, void *) {
		if (cardSwap.waiting && maple_expansion_device(0, 0) == MDT_SegaVMU)
			cardSwapDone(false);
	});
	EventManager::listen(Event::LoadState, [](Event, void *) { cardSwapDone(true); });
	EventManager::listen(Event::Terminate, [](Event, void *) {
		cardSwapDone(true);
		std::lock_guard<std::mutex> lock(cardSwap.mutex);
		cardSwap.forGame.clear();
	});
}

// The card the settings put in the slot.
std::string settingsCard()
{
	std::lock_guard<std::mutex> lock(cardSwap.mutex);
	if (cardSwap.waiting)
		return "";
	return hostfs::getVmuPath("A1", true);
}

// The cards that can go in: every card that can be read, but those another
// slot has (a shared card for a port and slot with a memory card in it).
void readSwapChoices()
{
	CardSwap& c = cardSwap;
	const std::string own = settingsCard();
	std::string now;
	{
		std::lock_guard<std::mutex> lock(c.mutex);
		if (c.forGame != ::settings.content.path)
		{
			c.forGame = ::settings.content.path;
			c.inSlot.clear();
		}
		now = c.inSlot.empty() ? own : c.inSlot;
	}
	c.choices.clear();
	c.choice = 0;
	c.stale = false;
	const std::map<std::string, std::string> titles = cardTitles();
	for (const ps5::vmu::Card& card : ps5::vmu::cards(get_writable_data_path("")))
	{
		if (!card.readable && card.path != own)
			continue;
		if (!card.perGame && card.port >= 0 && card.slot >= 0 && card.path != own && card.port < 4
				&& config::MapleMainDevices[card.port] != MDT_None
				&& config::MapleExpansionDevices[card.port][card.slot] == MDT_SegaVMU)
			continue;
		const auto title = card.perGame ? titles.find(card.game) : titles.end();
		std::string name = title != titles.end() ? title->second : card.perGame ? card.game : card.label;
		if (card.path == own && card.perGame)
			name = "This game's own card";
		if (card.path == now)
			c.choice = (int)c.choices.size();
		c.choices.emplace_back(card.path, name);
	}
	if (c.choices.empty() || c.choices[c.choice].first != now)
	{
		// The slot's card has no file yet (the game has not written it): it is listed all the same.
		c.choices.insert(c.choices.begin(), { now, now == own ? "This game's own card" : get_file_basename(now) });
		c.choice = 0;
	}
}

std::string cardInSlot()
{
	std::lock_guard<std::mutex> lock(cardSwap.mutex);
	return cardSwap.inSlot;
}

// Pulls the card out and puts the chosen one in. False, with the reason, when it cannot.
bool swapCard(const std::string& path, std::string& why)
{
	CardSwap& c = cardSwap;
	if (!game_started || emu.running())
	{
		why = "The game must be paused";
		return false;
	}
	if (maple_expansion_device(0, 0) != MDT_SegaVMU)
	{
		why = "There is no memory card in slot 1 of port A";
		return false;
	}
	listenCardSwap();
	const std::string own = settingsCard();
	if (own.empty())
	{
		why = "The last card is still going in: resume the game for a moment first";
		return false;
	}
	std::lock_guard<std::mutex> lock(c.mutex);
	if (!maple_unplug_expansion(0, 0))
	{
		why = "The card could not be pulled out";
		return false;
	}
	reset_vmus();		// the card's screen goes with it
	// The new card opens the chosen file itself (the console has no file
	// links); the slot's own card is its usual file.
	if (!maple_plug_expansion(0, 0, MDT_SegaVMU, path == own ? std::string() : path))
	{
		why = "The card was pulled out, and no other could go in";
		ps5::diag::mark("cards: port A, slot 1 pulled out; no card could go in");
		return false;
	}
	c.inSlot = path == own ? "" : path;
	ps5::diag::mark("cards: port A, slot 1 swapped to %s", path.c_str());
	return true;
}

} // namespace

// The game asked to go back to the console's menu, which the built-in BIOS
// does not have, and the emulator stopped for it (emuReturnedToBios): as
// "Quit game", without an error. Once a frame, from os_DoEvents; acted on the
// frame after it is first seen, once the emulator has finished stopping.
void returnedToMenuCheck()
{
	static int seen = 0;
	if (!game_started || !emuReturnedToBios() || emu.running())
	{
		seen = 0;
		return;
	}
	if (++seen < 2)
		return;
	seen = 0;
	ps5::diag::mark("game: it went back to the console menu: back to the library");
	::settings.input.fastForwardMode = false;
	ps5::net::gameEnding(true);
	gui_stop_game();
	ps5::net::gameEnding(false);
	if (ps5::smb::CardBackup)
		startCardBackup(false);
	os_notify("The game went back to the console menu", 3000);
}

void quickMenu()
{
	// A network disc still going in: waited for here too, whichever way the menu came back.
	if (discSwapScreen())
		return;
	ImDrawList *dl = beginScreen("##bp-quick", false);
	// The entry to be focused again once the list is built anew (arranging begun or ended shows
	// or leaves out the hidden ones, and the focus is a place in the list): its icon and label.
	static std::string refocusIcon, refocusLabel;
	{
		// Not drawn the frame before: the menu is being opened, whichever way it
		// was closed. (The touch pad, which is the emulator's own menu button,
		// resumes the game from any page without the menu hearing of it; its
		// pages would come back as they were, the Rewind page with a list of
		// moments that are older by now.)
		static int lastFrame = -2;
		const int frame = ImGui::GetFrameCount();
		if (frame != lastFrame + 1)
		{
			qm.arranging = false;
			refocusIcon.clear();
			refocusLabel.clear();
			if (qm.optionsDirty)
			{
				SaveSettings();
				qm.optionsDirty = false;
			}
			if (qm.cheats)
				ps5::cheats::saveStates();
			qm.open = 0;
		}
		lastFrame = frame;
	}
	if (qm.open < 0.01f)
	{
		// The first row, or "Game options" when its Settings were just left.
		qm.focus = qm.backTo;
		qm.backTo = 0;
		qm.focusAnim = (float)qm.focus;
		qm.cheats = false;
		qm.cheatsAnim = 0;
		qm.controls = false;
		qm.controlsAnim = 0;
		qm.listening = -1;
		// The profiles dialog of the Controls page, left open when the touch pad resumed the game:
		// closed, and what it changed saved, as its Circle does.
		if (bindsUi.open)
		{
			bindsUi.open = false;
			SaveSettings();
		}
		qm.rewind = false;
		qm.rewindAnim = 0;
		qm.trophies = false;
		qm.trophiesAnim = 0;
		qm.tool = 0;
		qm.toolAnim = 0;
		cardSwap.stale = true;
		// Asked once as the menu opens: every asking has the game's picture
		// downloaded again while it is missing.
		qm.trophiesActive = config::EnableAchievements && achievements::isActive();
		if (qm.trophiesActive)
		{
			const achievements::Game game = achievements::getCurrentGame();
			qm.trophiesDetail = game.totalAchievements == 0 ? "None for this game"
					: std::to_string(game.unlockedAchievements) + " of " + std::to_string(game.totalAchievements);
		}
		else
			// Signed in and none here: the site has none for this game, or they
			// are still being fetched, or could not be.
			qm.trophiesDetail = !config::EnableAchievements ? "" : !achievements::isLoggedOn() ? "Not signed in" : "None loaded";
	}
	qm.open = approach(qm.open, 1, 14);
	const float t = qm.open;

	const bool canState = dc_savestateAllowed();
	const time_t stateDate = dc_getStateCreationDate(config::SavestateSlot);
	std::vector<QuickItem> items;
	items.push_back({ ICON_FA_PLAY, "Resume", "", true, [] {
		GamepadDevice::load_system_mappings();
		gui_setState(GuiState::Closed);
	} });
	items.push_back({ ICON_FA_DOWNLOAD, "Save state", "", canState, [] {
		gui_setState(GuiState::Closed);
		saveState();
	} });
	items.push_back({ ICON_FA_CLOCK_ROTATE_LEFT, "Load state", stateDate == 0 ? "Empty slot" : "", canState && stateDate != 0, [] {
		gui_setState(GuiState::Closed);
		dc_loadstate(config::SavestateSlot);
	} });
	{
		QuickItem slot{ ICON_FA_LAYER_GROUP, "State slot", "Slot " + std::to_string((int)config::SavestateSlot + 1), true, nullptr };
		slot.sideHint = "Slot";
		slot.side = [](int d) {
			config::SavestateSlot = (config::SavestateSlot + 10 + d) % 10;
			SaveSettings();
		};
		slot.run = [slot] { slot.side(1); };
		slot.stays = true;
		items.push_back(slot);
	}
	if (ps5::options().rewind)
	{
		// Settings > System > Rewind is on: back to a moment of the last minutes.
		const bool any = ps5::rewind::available();
		QuickItem rewind{ ICON_FA_BACKWARD, "Rewind", any ? "" : "Nothing yet", any, [] { openRewind(); } };
		rewind.stays = true;
		items.push_back(rewind);
	}
	{
		// Flycast's fast forward: the game is no longer held to its own pace,
		// and has no sound unless "Sound while fast-forwarding" is on. It is
		// held to "Fast forward speed" (ps5_timing.cpp), and on this console
		// to the display's pace too: the driver shows every frame for a
		// refresh (twice a 60 fps game's speed with 120 Hz output, and none
		// gained at 60 Hz). Its rules are the button's
		// (core/input/gamepad_device.cpp): not in netplay, not on linked
		// arcade boards. A game that starts has it off.
		const bool allowed = !::settings.network.online && !::settings.naomi.multiboard;
		const bool on = ::settings.input.fastForwardMode;
		const int times = ps5::FastForwardSpeed;
		const std::string speed = times >= 2 ? " (" + std::to_string(times) + "x)" : "";
		QuickItem fast{ ICON_FA_FORWARD, "Fast forward", !allowed ? (::settings.network.online ? "Not while online"
				: "Not on linked boards") : (on ? "On" : "Off") + speed, allowed, [on] {
			::settings.input.fastForwardMode = !on;
			if (!on)
			{
				// Turned on: straight back to the game.
				GamepadDevice::load_system_mappings();
				gui_setState(GuiState::Closed);
			}
		} };
		fast.stays = on;
		items.push_back(fast);
	}
	if (::settings.platform.isConsole())
	{
		// The disc lid, for a game on several discs. With the lid open, the
		// discs of its set first, then any disc from the library.
		const RunningDiscs& discs = findRunningDiscs();
		if (gdr::isOpen())
		{
			// The other discs first, then the one that was taken out.
			const std::string out = discs.forPath;
			std::vector<RunningDisc> order;
			for (const RunningDisc& disc : discs.discs)
				if (disc.path != out)
					order.push_back(disc);
			for (const RunningDisc& disc : discs.discs)
				if (disc.path == out)
					order.push_back(disc);
			for (const RunningDisc& disc : order)
			{
				const std::string path = disc.path;
				items.push_back({ ICON_FA_COMPACT_DISC,
						disc.number > 0 ? "Insert disc " + std::to_string(disc.number) : "Insert " + disc.title,
						disc.path == out ? "Taken out" : "", true, [path] { insertRunningDisc(path); } });
			}
			items.push_back({ ICON_FA_FOLDER_OPEN, discs.discs.empty() ? "Insert disc" : "Insert another disc", "", true,
					[] { gui_setState(GuiState::SelectDisk); } });
		}
		else if (discs.several)
			items.push_back({ ICON_FA_COMPACT_DISC, "Open disc lid", "", true, [] {
				emu.openGdrom();
				gui_setState(GuiState::Closed);
			} });
	}
	if (::settings.platform.isConsole() && !::settings.network.online && maple_expansion_device(0, 0) == MDT_SegaVMU)
	{
		// Another card into the first controller's first slot. Left and right
		// choose it, Cross swaps.
		if (cardSwap.stale)
			readSwapChoices();
		CardSwap& c = cardSwap;
		c.choice = std::clamp(c.choice, 0, std::max(0, (int)c.choices.size() - 1));
		const std::string inSlot = cardInSlot().empty() ? settingsCard() : cardInSlot();
		const bool other = !c.choices.empty() && c.choices[c.choice].first != inSlot;
		QuickItem swap{ ICON_FA_SD_CARD, "Swap memory card",
				c.choices.empty() ? "" : c.choices[c.choice].second + (other ? "" : " (in)"), other, [] {
			const std::string path = cardSwap.choices[cardSwap.choice].first;
			std::string why;
			if (swapCard(path, why))
			{
				os_notify("Memory card swapped", 3000, cardSwap.choices[cardSwap.choice].second.c_str());
				GamepadDevice::load_system_mappings();
				gui_setState(GuiState::Closed);
			}
			else
			{
				ps5::sound::cue(ps5::sound::Cue::Refuse);
				os_notify("The card was not swapped", 4000, why.c_str());
			}
		} };
		swap.side = [](int d) {
			const int count = (int)cardSwap.choices.size();
			if (count > 0)
				cardSwap.choice = (cardSwap.choice + count + d) % count;
		};
		swap.sideHint = "Card";
		items.push_back(swap);
	}
	{
		// Codes on, a code of several parts counted once (as the Cheats page shows them).
		int on = 0;
		for (size_t i = 0; i < cheatManager.cheatCount(); i++)
			on += cheatManager.cheatEnabled(i) && (i == 0 || !cheatManager.cheatEnabled(i - 1)
					|| ps5::cheatrows::base(cheatManager.cheatDescription(i)) != ps5::cheatrows::base(cheatManager.cheatDescription(i - 1))) ? 1 : 0;
		QuickItem cheats{ ICON_FA_BOLT, "Cheats", cheatManager.cheatCount() == 0 ? "None" : on == 0 ? "Off"
				: std::to_string(on) + " on", true, [] { openCheats(); } };
		cheats.stays = true;
		items.push_back(cheats);
	}
	{
		// The speedrun timer and the cheat search: tools for a game that runs.
		const bool run = ps5::speedrun::state() == ps5::speedrun::Running;
		QuickItem timer{ ICON_FA_STOPWATCH, "Speedrun timer", run ? ps5::speedrun::timeText(ps5::speedrun::elapsed()) : "", true,
				[] { openTool(1); } };
		timer.stays = true;
		items.push_back(timer);
		QuickItem search{ ICON_FA_MAGNIFYING_GLASS, "Find in memory", ps5::memsearch::searching()
				? std::to_string(ps5::memsearch::count()) + " left" : "", true, [] { openTool(2); } };
		search.stays = true;
		items.push_back(search);
	}
	if (config::EnableAchievements)
	{
		QuickItem trophies{ ICON_FA_TROPHY, "Achievements", qm.trophiesDetail, qm.trophiesActive, [] { openAchievements(); } };
		trophies.stays = true;
		items.push_back(trophies);
	}
	{
		// This game's own options. (The Settings, for every game, are in the
		// library.)
		const bool hasId = !::settings.content.gameId.empty();
		const int own = hasId ? ownOptions() : 0;
		QuickItem options{ ICON_FA_SLIDERS, "Game options", own == 0 ? "" : std::to_string(own) + " of its own", hasId,
				[] { openGameOptions(); } };
		options.stays = true;
		items.push_back(options);
	}
	{
		// Which DualSense button is which, for this game.
		const std::shared_ptr<GamepadDevice> pad = pad1();
		QuickItem controls{ ICON_FA_GAMEPAD, "Controls", pad != nullptr && pad->isPerGameMapping() ? "Its own" : "", true,
				[] { openControls(); } };
		controls.stays = true;
		items.push_back(controls);
	}
	{
		// The console's reset button, and more: the game is loaded again from
		// its beginning, with the options that wait for a start. Asked twice,
		// as what was not saved is lost.
		const bool asked = timeNow < qm.restartAsked + 4;
		QuickItem restart{ ICON_FA_POWER_OFF, asked ? "Restart: press again" : "Restart game", "", true, [asked] {
			if (!asked)
			{
				qm.restartAsked = timeNow;
				return;
			}
			qm.restartAsked = -10;
			ps5::net::gameEnding(true);
			const std::string path = !insertedPath.empty() ? insertedPath : ::settings.content.path;
			ps5::games::startFresh();
			for (Game& g : games)
				if (g.media.path == path)
				{
					launch(g, false);
					return;
				}
			loadingPath = path;
			loadingTitle = ::settings.content.title;
			gui_start_game(path);
		} };
		restart.stays = !asked;
		items.push_back(restart);
	}
	items.push_back({ ICON_FA_RIGHT_FROM_BRACKET, "Quit game", "", true, [] {
		::settings.input.fastForwardMode = false;
		// The achievements' pictures still to come are not waited for.
		ps5::net::gameEnding(true);
		gui_stop_game();
		ps5::net::gameEnding(false);
		// The game has let go of its memory cards: copies to the network share.
		if (ps5::smb::CardBackup)
			startCardBackup(false);
	} });

	// ---- the entries as arranged (Triangle, from OGBox 0.7): each kind by its icon, its place and
	// whether it is hidden kept in frontend.cfg. Resume and Quit game are always there.
	static const char *const QuickKinds[ps5::Options::QuickKinds] = { ICON_FA_PLAY, ICON_FA_DOWNLOAD,
			ICON_FA_CLOCK_ROTATE_LEFT, ICON_FA_LAYER_GROUP, ICON_FA_BACKWARD, ICON_FA_FORWARD, ICON_FA_COMPACT_DISC,
			ICON_FA_FOLDER_OPEN, ICON_FA_SD_CARD, ICON_FA_BOLT, ICON_FA_STOPWATCH, ICON_FA_MAGNIFYING_GLASS,
			ICON_FA_TROPHY, ICON_FA_SLIDERS, ICON_FA_GAMEPAD, ICON_FA_POWER_OFF, ICON_FA_RIGHT_FROM_BRACKET };
	auto kindOf = [](const QuickItem& it) {
		for (int k = 0; k < ps5::Options::QuickKinds; k++)
			if (std::strcmp(it.icon, QuickKinds[k]) == 0)
				return k;
		return -1;
	};
	auto fixed = [](int kind) { return kind == 0 || kind == ps5::Options::QuickKinds - 1; };
	int (&place)[ps5::Options::QuickKinds] = ps5::options().quickPlace;
	{
		// The order: a kind that was moved at its place, the others where they come, ties as built.
		std::vector<std::pair<int, size_t>> order;
		for (size_t i = 0; i < items.size(); i++)
		{
			const int k = kindOf(items[i]);
			order.push_back({ k >= 0 && place[k] >= 0 ? place[k] / 2 : (int)i, i });
		}
		std::stable_sort(order.begin(), order.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
		std::vector<QuickItem> arranged;
		for (const auto& [at, i] : order)
		{
			const int k = kindOf(items[i]);
			const bool hidden = k >= 0 && !fixed(k) && place[k] >= 0 && (place[k] & 1);
			if (hidden && !qm.arranging)
				continue;
			arranged.push_back(items[i]);
			if (hidden)
			{
				arranged.back().detail = "Hidden";
				arranged.back().enabled = false;
			}
		}
		items.swap(arranged);
	}
	if (!refocusIcon.empty())
	{
		int found = -1;
		for (int i = 0; i < (int)items.size() && found < 0; i++)
			if (refocusIcon == items[i].icon && refocusLabel == items[i].label)
				found = i;
		for (int i = 0; i < (int)items.size() && found < 0; i++)
			if (refocusIcon == items[i].icon)
				found = i;
		if (found >= 0)
			qm.focus = found;
		refocusIcon.clear();
		refocusLabel.clear();
	}

	// ---- input
	const int n = (int)items.size();
	QuickItem& cur = items[std::clamp(qm.focus, 0, n - 1)];
	bool closing = false;
	const bool onCheats = qm.cheats;	// the page handles its own input, below
	const bool onControls = qm.controls;
	const bool onRewind = qm.rewind;
	const bool onTrophies = qm.trophies;
	const bool onTools = qm.tool != 0;
	const bool onPage = onCheats || onControls || onRewind || onTrophies || onTools;
	if (!onPage && qm.arranging)
	{
		// Up and down move the focused entry, Square shows or hides it, Triangle or Circle ends.
		auto keep = [&] {
			for (int i = 0; i < n; i++)
			{
				const int k = kindOf(items[i]);
				if (k >= 0)
					place[k] = i * 2 + (items[i].detail == "Hidden" ? 1 : 0);
			}
		};
		const int step = in.up ? -1 : in.down ? 1 : 0;
		const int to = qm.focus + step;
		if (step != 0 && to >= 0 && to < n)
		{
			std::swap(items[qm.focus], items[to]);
			qm.focus = to;
			keep();
		}
		if (in.square)
		{
			const int k = kindOf(items[qm.focus]);
			if (k < 0 || fixed(k))
				ps5::sound::cue(ps5::sound::Cue::Refuse);
			else
			{
				items[qm.focus].detail = items[qm.focus].detail == "Hidden" ? "" : "Hidden";
				keep();
			}
		}
		if (in.triangle || in.back)
		{
			qm.arranging = false;
			ps5::saveOptions();
			// The focused entry, or when it is hidden now the next one shown (Quit game is never hidden).
			int keepAt = std::clamp(qm.focus, 0, n - 1);
			while (keepAt < n - 1 && items[keepAt].detail == "Hidden")
				keepAt++;
			while (keepAt > 0 && items[keepAt].detail == "Hidden")
				keepAt--;
			refocusIcon = items[keepAt].icon;
			refocusLabel = items[keepAt].label;
		}
	}
	else if (!onPage)
	{
		if (in.triangle)
		{
			qm.arranging = true;
			qm.focus = std::clamp(qm.focus, 0, n - 1);
			refocusIcon = items[qm.focus].icon;
			refocusLabel = items[qm.focus].label;
		}
		if (in.up) qm.focus = (qm.focus + n - 1) % n;
		if (in.down) qm.focus = (qm.focus + 1) % n;
		QuickItem& now = items[std::clamp(qm.focus, 0, n - 1)];
		if (now.side && (in.left || in.right))
			now.side(in.left ? -1 : 1);
		if (in.accept && now.enabled && now.run)
		{
			now.run();
			closing = !now.stays;
		}
		else if (in.back || in.options)
		{
			GamepadDevice::load_system_mappings();
			gui_setState(GuiState::Closed);
			closing = true;
		}
	}
	if (closing)
		qm.open = 0;
	qm.cheatsAnim = approach(qm.cheatsAnim, qm.cheats ? 1.f : 0.f, 16);
	qm.controlsAnim = approach(qm.controlsAnim, qm.controls ? 1.f : 0.f, 16);
	qm.rewindAnim = approach(qm.rewindAnim, qm.rewind ? 1.f : 0.f, 16);
	qm.trophiesAnim = approach(qm.trophiesAnim, qm.trophies ? 1.f : 0.f, 16);
	qm.toolAnim = approach(qm.toolAnim, qm.tool != 0 ? 1.f : 0.f, 16);

	// ---- drawn with the new interface's kit: the panel at the right over the paused game, its
	// list, the state in the slot beside it, or the page that is open in the list's place.
	kitBegin(dl);
	// The entry focused now, after this frame's input moved it (the state card and the hints follow it).
	const QuickItem& now = items[std::clamp(qm.focus, 0, n - 1)];
	pui::QuickView q;
	q.open = t;
	// The pages are wider; the Rewind page, a short list, is not. The Controls page is wider
	// still: the controller's picture is beside its list.
	// (In the panel's units, a screen 1080 high: W is this file's, which UI Scaling changes.)
	const float screenW = W * 1080.f / H;
	q.width = std::max(680 + 260 * std::max({ qm.cheatsAnim, qm.trophiesAnim, qm.toolAnim }),
			680 + (std::min(1700.f, screenW - 120) - 680) * qm.controlsAnim);
	{
		// The game.
		GameMedia media;
		media.path = ::settings.content.path;
		media.fileName = ::settings.content.fileName;
		Game g;
		g.media = media;
		g.media.arcade = ::settings.platform.isArcade();
		g.source = sourceOf(media.path);
		g.art = boxart().getBoxart(media);
		g.title = !::settings.content.title.empty() ? ::settings.content.title : g.art.name;
		q.game = puiGameOf(g);
	}
	q.status = "Paused";
	q.page = onPage;
	q.arranging = qm.arranging;
	q.focus = std::clamp(qm.focus, 0, n - 1);
	for (const QuickItem& it : items)
	{
		pui::kit::Line l;
		l.icon = it.icon;
		l.label = it.label;
		l.value = it.detail;
		l.enabled = it.enabled;
		// Left and right choose (a slot, a card); an entry that opens a page has its arrow (by its
		// icon: Rewind, Cheats, the two tools, Achievements, Game options, Controls); the rest act
		// at once.
		static const char *const pages[] = { ICON_FA_BACKWARD, ICON_FA_BOLT, ICON_FA_STOPWATCH, ICON_FA_MAGNIFYING_GLASS,
				ICON_FA_TROPHY, ICON_FA_SLIDERS, ICON_FA_GAMEPAD };
		bool opens = false;
		for (const char *icon : pages)
			opens = opens || std::strcmp(it.icon, icon) == 0;
		l.kind = it.side ? pui::kit::Line::Choice : opens ? pui::kit::Line::Opens : pui::kit::Line::Plain;
		if (it.detail == "Hidden")
			l.valueColour = col::warm;
		q.lines.push_back(l);
	}
	// The state in the slot, beside the panel while a state line is focused.
	ImguiStateTexture statePicture;
	if (!onPage && (now.label == "Save state" || now.label == "Load state" || now.label == "State slot"))
	{
		q.showState = true;
		q.stateTitle = "Slot " + std::to_string((int)config::SavestateSlot + 1);
		if (stateDate != 0)
		{
			q.stateSaved = true;
			q.statePicture = statePicture.getId();
			q.stateWhen = timeToShortDateTimeString(stateDate);
		}
	}
	// The hints: the page's, else the list's.
	if (onCheats)
	{
		q.hints = cheatHints(qm.cheatRow, qm.cheatDownloaded, qm.cheatNotUsable);
	}
	else if (onRewind)
	{
		q.hints.push_back({ { "circle" }, "Back" });
		if (!qm.rewindPoints.empty())
			q.hints.push_back({ { "cross" }, "Go back to it" });
	}
	else if (onTrophies)
		q.hints = { { { "circle" }, "Back" }, { { "dpad" }, "Move" } };
	else if (onTools)
	{
		q.hints.push_back({ { "circle" }, "Back" });
		if (!qm.toolTriangle.empty())
			q.hints.push_back({ { "triangle" }, qm.toolTriangle });
		if (!qm.toolSquare.empty())
			q.hints.push_back({ { "square" }, qm.toolSquare });
		if (!qm.toolCross.empty())
			q.hints.push_back({ { "cross" }, qm.toolCross });
	}
	else if (onControls && qm.listening >= 0)
		q.hints = { { { "TOUCH PAD" }, "Cancel" } };
	else if (onControls)
	{
		// As controlsPage has it for the focused row.
		q.hints.push_back({ { "circle" }, "Back" });
		if (!qm.controlSquare.empty())
			q.hints.push_back({ { "square" }, qm.controlSquare });
		if (!qm.controlCross.empty() && qm.controlCross == "Next")
			q.hints.push_back({ { "dpad" }, "Change" });
		if (!qm.controlCross.empty())
			q.hints.push_back({ { "cross" }, qm.controlCross });
	}
	else if (qm.arranging)
		q.hints = { { { "triangle" }, "Done" }, { { "square" }, now.detail == "Hidden" ? "Show" : "Hide" }, { { "dpad" }, "Move" } };
	else
	{
		q.hints.push_back({ { "circle" }, "Resume" });
		q.hints.push_back({ { "triangle" }, "Arrange" });
		if (now.side)
			q.hints.push_back({ { "dpad" }, now.sideHint });
		q.hints.push_back({ { "cross" }, "Select" });
	}
	// The panel is drawn for the whole screen (1080 high); the pages are drawn here, in this
	// file's units (UI Scaling), with the kit in those units again.
	const ImVec4 area = pui::drawQuick(ns.host, q, dl);
	kitBegin(dl);
	const float toUnits = H / 1080.f;
	const float px = area.x * toUnits, pw = area.z * toUnits;
	// The pages draw their name 62 above where their rows start.
	const float pageTop = (area.y + 70) * toUnits;
	if (onCheats)
		cheatsPage(dl, px, pw, pageTop);
	else if (onControls)
		controlsPage(dl, px, pw, pageTop);
	else if (onRewind)
	{
		if (rewindPage(dl, px, pw, pageTop))
		{
			// As "Load state": the game goes on from where it now is.
			GamepadDevice::load_system_mappings();
			gui_setState(GuiState::Closed);
			qm.open = 0;
		}
	}
	else if (onTrophies)
		achievementsPage(dl, px, pw, pageTop);
	else if (onTools)
		toolsPage(dl, px, pw, pageTop);
	endScreen();
}

// ----------------------------------------------------------------- the rest

void osd(pui::osd::Frame& frame, float fps)
{
	if (config::ShowFPS)
	{
		const ps5::perf::Numbers n = ps5::perf::numbers();
		frame.stats.counted = n.counted;
		frame.stats.speed = n.speed;
		frame.stats.game = n.counted ? (int)std::lround(n.game) : fps >= 0 && fps < 9999 ? (int)std::lround(fps) : -1;
		frame.stats.shown = (int)std::lround(n.shown);
		frame.stats.made = (int)std::lround(n.made);
		frame.stats.cpu = n.cpu < 0 ? -1 : (int)std::lround(n.cpu);
		frame.stats.gpu = n.gpu < 0 ? -1 : (int)std::lround(n.gpu);
		frame.stats.on = frame.stats.game >= 0;
	}
	frame.stats.fast = ::settings.input.fastForwardMode;
	frame.timer.on = ps5::speedrun::osd(frame.timer.time, frame.timer.line, frame.timer.tone);
	if (frame.empty())
		return;
	if (motion() != MotionFull)
		for (pui::osd::Note& n : frame.notes)
			n.in = 1;
	applySkin();
	frame.good = col::good;
	if (ps5::options().colourBlind)
		frame.bad = col::rgba(230, 159, 0);
	ps5::oledShift((int)ImGui::GetIO().DisplaySize.y, frame.shiftX, frame.shiftY);
	refreshHost();
	pui::osd::draw(kitHost(), frame, ImGui::GetForegroundDrawList());
}

void applyTheme()
{
	ImGuiStyle& s = ImGui::GetStyle();
	s.WindowRounding = 16.f;
	s.ChildRounding = 12.f;
	s.FrameRounding = 10.f;
	s.PopupRounding = 12.f;
	s.GrabRounding = 10.f;
	s.TabRounding = 10.f;
	s.WindowBorderSize = 0.f;
	s.FrameBorderSize = 0.f;
	ImVec4 *c = s.Colors;
	auto f = [](ImU32 u) { return ImGui::ColorConvertU32ToFloat4(u); };
	c[ImGuiCol_WindowBg] = f(col::rgba(18, 23, 31, 250));
	c[ImGuiCol_ChildBg] = f(col::rgba(30, 38, 49, 255));
	c[ImGuiCol_PopupBg] = f(col::rgba(24, 30, 40, 252));
	c[ImGuiCol_ModalWindowDimBg] = f(col::rgba(0, 0, 0, 170));
	c[ImGuiCol_Text] = f(col::text);
	c[ImGuiCol_TextDisabled] = f(col::faint);
	c[ImGuiCol_Border] = f(col::line);
	c[ImGuiCol_FrameBg] = f(col::rgba(255, 255, 255, 20));
	c[ImGuiCol_FrameBgHovered] = f(col::rgba(255, 255, 255, 34));
	c[ImGuiCol_FrameBgActive] = f(col::rgba(255, 255, 255, 44));
	c[ImGuiCol_Button] = f(col::panelHi);
	c[ImGuiCol_ButtonHovered] = f(col::accent);
	c[ImGuiCol_ButtonActive] = f(col::accentDark);
	c[ImGuiCol_Header] = f(alpha(col::accent, 0.35f));
	c[ImGuiCol_HeaderHovered] = f(col::accent);
	c[ImGuiCol_HeaderActive] = f(col::accentDark);
	c[ImGuiCol_CheckMark] = f(col::accent);
	c[ImGuiCol_SliderGrab] = f(col::accent);
	c[ImGuiCol_SliderGrabActive] = f(col::accentDark);
	c[ImGuiCol_PlotHistogram] = f(col::accent);
	c[ImGuiCol_NavCursor] = f(col::text);
	c[ImGuiCol_TitleBg] = f(col::bar);
	c[ImGuiCol_TitleBgActive] = f(col::bar);
}

void feedNav(ImGuiIO& io)
{
	const auto& p = ps5::pad::player1();
	const bool swap = ps5::options().circleConfirms;
	io.AddKeyEvent(ImGuiKey_GamepadFaceDown, p.buttons & (swap ? ps5::pad::Circle : ps5::pad::Cross));
	io.AddKeyEvent(ImGuiKey_GamepadFaceRight, p.buttons & (swap ? ps5::pad::Cross : ps5::pad::Circle));
	io.AddKeyEvent(ImGuiKey_GamepadFaceUp, p.buttons & ps5::pad::Triangle);
	io.AddKeyEvent(ImGuiKey_GamepadFaceLeft, p.buttons & ps5::pad::Square);
	io.AddKeyEvent(ImGuiKey_GamepadDpadUp, p.buttons & ps5::pad::Up);
	io.AddKeyEvent(ImGuiKey_GamepadDpadDown, p.buttons & ps5::pad::Down);
	io.AddKeyEvent(ImGuiKey_GamepadDpadLeft, p.buttons & ps5::pad::Left);
	io.AddKeyEvent(ImGuiKey_GamepadDpadRight, p.buttons & ps5::pad::Right);
	io.AddKeyEvent(ImGuiKey_GamepadL1, p.buttons & ps5::pad::L1);
	io.AddKeyEvent(ImGuiKey_GamepadR1, p.buttons & ps5::pad::R1);
	io.AddKeyAnalogEvent(ImGuiKey_GamepadLStickLeft, p.lx < -0.1f, std::max(0.f, -p.lx));
	io.AddKeyAnalogEvent(ImGuiKey_GamepadLStickRight, p.lx > 0.1f, std::max(0.f, p.lx));
	io.AddKeyAnalogEvent(ImGuiKey_GamepadLStickUp, p.ly < -0.1f, std::max(0.f, -p.ly));
	io.AddKeyAnalogEvent(ImGuiKey_GamepadLStickDown, p.ly > 0.1f, std::max(0.f, p.ly));
}

}
