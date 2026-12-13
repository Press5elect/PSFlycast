/*
	PSFlyCast - the Sinden Lightgun's aim on a PC: ps5_sinden_map.h (the border's room, where the
	tracker's aim falls in Flycast's 640 x 480, the buttons as a device's codes), then the whole way
	from a screen as vulkan_context.cpp draws it (the picture made smaller, the white border round
	it), seen by a drawn camera, through the tracker (ps5_sinden_track.cpp) and toGame, to the
	place in the game's 640 x 480 the gun was pointed at.

	SPDX-FileCopyrightText: 2026 Press5elect
	SPDX-License-Identifier: GPL-3.0-or-later

	PSSwanStation's tests/sinden-aim (PSSwanStation by Press5elect) runs the aim through the
	emulator with a guest program; Flycast's light guns read mo_x_abs and mo_y_abs directly, so
	here the arithmetic that sets them is checked instead.
*/
#include "../../ps5_sinden_map.h"
#include "../../ps5_sinden_track.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <vector>

using namespace ps5::sinden;

namespace
{
int failures = 0, checks = 0;

void check(bool ok, const char *what)
{
	checks++;
	if (ok)
		printf("ok   %s\n", what);
	else
	{
		printf("FAIL %s\n", what);
		failures++;
	}
}

void bandChecks()
{
	check(map::bandPixels(1080, 3) == 32, "band: 3% of 1080 lines is 32 pixels");
	check(map::bandPixels(2160, 3) == 65, "band: 3% of 2160 lines is 65 pixels");
	check(map::bandPixels(1080, 0) == 11 && map::bandPixels(1080, 20) == 86, "band: the per cent kept to 1 .. 8");
	check(map::bandPixels(100, 1) == 2, "band: at least 2 pixels");
}

void fitChecks()
{
	// A 4:3 picture filling a 1080p screen's height.
	const map::Rect pic{ 240, 0, 1440, 1080 };
	const map::Rect r = map::fit(1920, 1080, pic, 32);
	check(r.x >= 32 && r.y >= 32 && r.x + r.w + 32 <= 1920 && r.y + r.h + 32 <= 1080, "fit: the border fits on every side");
	check(std::abs(r.w * 1080 - r.h * 1440) <= 1440, "fit: the picture keeps its shape (within a pixel)");
	check(r.h == 1016 && std::abs((1920 - r.w) - 2 * r.x) <= 1, "fit: as large as the border lets it be, centred");
	// A 16:9 picture filling the screen.
	const map::Rect wide = map::fit(1920, 1080, map::Rect{ 0, 0, 1920, 1080 }, 32);
	check(wide.y == 32 && wide.h == 1016 && wide.x >= 32 && std::abs(wide.w * 9 - wide.h * 16) <= 16,
			"fit: a widescreen picture made smaller too");
	// Room already round it, or no border: as it was.
	const map::Rect small{ 400, 200, 1120, 680 };
	const map::Rect same = map::fit(1920, 1080, small, 32);
	check(same.x == 400 && same.y == 200 && same.w == 1120 && same.h == 680, "fit: a picture with room left alone");
	const map::Rect none = map::fit(1920, 1080, pic, 0);
	check(none.x == pic.x && none.w == pic.w, "fit: no border, no change");
}

void toGameChecks()
{
	const float c43 = 4.f / 3.f, c169 = 16.f / 9.f;
	map::Aim a = map::toGame(true, false, 0, 0, c43);
	check(!a.off && a.x == 320 && a.y == 240, "toGame: the middle is (320, 240)");
	a = map::toGame(true, false, -1, -1, c43);
	check(!a.off && a.x == 0 && a.y == 0, "toGame: the top left corner is (0, 0)");
	a = map::toGame(true, false, 0.999f, 0.998f, c43);
	check(!a.off && a.x == 639 && a.y == 479, "toGame: just inside the bottom right is (639, 479)");
	a = map::toGame(true, false, 0.5f, 0, c169);
	check(!a.off && a.x == 533, "toGame: widescreen, half way right is 533 (the 4:3 middle is the game's 640)");
	a = map::toGame(true, false, 0.8f, 0, c169);
	check(a.off && a.x == 663 && a.y == 240, "toGame: widescreen, beyond the 4:3 middle is off, past the right edge");
	a = map::toGame(false, true, 0, 0, c43);
	check(a.off && a.x == -24 && a.y == -18, "toGame: the screen not found is off");
	a = map::toGame(true, true, -1.2f, 0.f, c43);
	check(a.off && a.x == -24 && a.y == 240, "toGame: off to the left, the row kept");
	a = map::toGame(true, true, 0.3f, -0.99f, c43);
	check(a.off && a.x == 416 && a.y == -18, "toGame: off by the tracker yet inside by rounding goes past the nearer edge");
	a = map::toGame(true, false, NAN, 0, c43);
	check(a.off, "toGame: not a number is off");
}

struct Changes
{
	std::vector<std::pair<uint32_t, bool>> list;
	void operator()(uint32_t code, bool down) { list.push_back({ code, down }); }
	bool has(uint32_t code, bool down) const
	{
		for (const auto& c : list)
			if (c.first == code && c.second == down)
				return true;
		return false;
	}
};

void heldChecks()
{
	map::Held h;
	Buttons b;
	Changes c;
	b.mouse = 1;
	h.update(b, false, std::ref(c));
	check(c.list.size() == 1 && c.has(map::MouseButton, true), "buttons: the trigger on the picture is the trigger");
	c = {};
	b.mouse = 0;
	h.update(b, false, std::ref(c));
	check(c.list.size() == 1 && c.has(map::MouseButton, false), "buttons: let go");
	c = {};
	b.mouse = 1;
	h.update(b, true, std::ref(c));
	check(c.list.size() == 1 && c.has(map::OffTrigger, true), "buttons: the trigger off the picture is OffTrigger (a reload)");
	c = {};
	h.update(b, false, std::ref(c));
	check(c.list.empty() && h.held(map::OffTrigger), "buttons: still OffTrigger while held, back on the picture");
	c = {};
	b.mouse = 0;
	h.update(b, false, std::ref(c));
	check(c.list.size() == 1 && c.has(map::OffTrigger, false), "buttons: OffTrigger let go");
	c = {};
	b.joystick = 1;
	h.update(b, true, std::ref(c));
	check(c.has(map::OffTrigger, true) && !h.held(map::JoystickButton), "buttons: the joystick's trigger off the picture too");
	c = {};
	b.joystick = 0;
	b.mouse = 2;
	b.keys[0] = 0x04;
	b.modifiers = 2;
	h.update(b, true, std::ref(c));
	check(c.has(map::OffTrigger, false) && c.has(map::MouseButton + 1, true) && c.has(map::Key + 0x04, true)
			&& c.has(map::Key + 0xe1, true) && c.list.size() == 4, "buttons: the pump, a key and a modifier");
	c = {};
	h.release(std::ref(c));
	check(c.list.size() == 3 && !h.held(map::MouseButton + 1) && !h.held(map::Key + 0x04), "buttons: all let go");
	c = {};
	h.update(Buttons(), false, std::ref(c));
	check(c.list.empty(), "buttons: nothing more after letting go");

	// The Atomiswave: no reload, the trigger off the picture stays the trigger.
	map::Held aw;
	c = {};
	b = Buttons();
	b.mouse = 1;
	aw.update(b, true, std::ref(c), false);
	check(c.list.size() == 1 && c.has(map::MouseButton, true), "buttons (Atomiswave): the trigger off the picture is the trigger");
	c = {};
	b.mouse = 0;
	aw.update(b, true, std::ref(c), false);
	check(c.list.size() == 1 && c.has(map::MouseButton, false), "buttons (Atomiswave): let go");
}

void moveIntoChecks()
{
	// The crosshair of a 4:3 picture on a 1080p screen, the picture made smaller for a 32 px border.
	const map::Rect plain{ 240, 0, 1440, 1080 };
	const map::Rect drawn = map::fit(1920, 1080, plain, 32);
	float x = 240.f, y = 0.f;
	map::moveInto(plain, drawn, x, y);
	check(std::fabs(x - drawn.x) < 1e-3f && std::fabs(y - drawn.y) < 1e-3f, "crosshair: the top left corner to the picture's");
	x = 960.f;
	y = 540.f;
	map::moveInto(plain, drawn, x, y);
	check(std::fabs(x - (drawn.x + drawn.w / 2.f)) < 1e-3f && std::fabs(y - (drawn.y + drawn.h / 2.f)) < 1e-3f,
			"crosshair: the middle stays the middle");
	x = 1680.f;
	y = 1080.f;
	map::moveInto(plain, drawn, x, y);
	check(std::fabs(x - (drawn.x + drawn.w)) < 1e-3f && std::fabs(y - (drawn.y + drawn.h)) < 1e-3f,
			"crosshair: the bottom right corner inside the border");
}

// ps5_hdr.cpp's pass on the picture's layer (white = 1), as its shader has it.
double hdrShown(double value, int white, int peak)
{
	const double l = std::pow(value, 2.2);
	double gain = 1.0;
	if (peak > white && l > 0.5)
	{
		const double t = (std::min(l, 1.0) - 0.5) / 0.5;
		gain = (l + ((double)peak / white - 1.0) * t * t) / l;
	}
	return l * gain;
}

void hdrChecks()
{
	check(map::hdrBorderLevel(203, 0) == 1.f && map::hdrBorderLevel(203, 203) == 1.f, "hdr border: 1 without highlights");
	bool all = true;
	for (int white : { 80, 203, 400 })
		for (int peak : { 300, 1000, 4000 })
			if (peak > white)
				all = all && std::fabs(hdrShown(map::hdrBorderLevel(white, peak), white, peak) - 1.0) < 1e-4;
	check(all, "hdr border: shown at the white level, not the peak");
	check(hdrShown(1.0, 203, 1000) > 4.9, "hdr border: 1.0 would have been the peak");
}

void reloadShotChecks()
{
	map::ReloadShot r;
	std::vector<bool> pulls;
	auto pull = [&pulls](bool down) { pulls.push_back(down); };
	check(!r.update(false, false, pull) && pulls.empty(), "reload shot: nothing without the reload");
	check(r.update(true, false, pull) && pulls.size() == 1 && pulls[0], "reload shot: the reload pulls the trigger, off the screen");
	check(r.update(true, false, pull) && pulls.size() == 1, "reload shot: held, nothing more");
	check(!r.update(false, false, pull) && pulls.size() == 2 && !pulls[1], "reload shot: let go, the trigger let go");
	pulls.clear();
	check(r.update(true, true, pull) && pulls.empty(), "reload shot: the trigger already down is not pulled again");
	check(!r.update(false, false, pull) && pulls.empty(), "reload shot: nor let go by it");
	pulls.clear();
	r.update(true, false, pull);
	check(!r.update(false, true, pull) && pulls.size() == 1, "reload shot: the trigger pulled meanwhile keeps it down");
	pulls.clear();
	r.update(true, false, pull);
	r.release(pull);
	check(pulls.size() == 2 && !pulls[1] && !r.update(false, false, pull), "reload shot: released with the device");
}

// ---- The whole way

struct Screen
{
	int W = 1920, H = 1080;
	map::Rect picture;		// the game's picture inside the border
	int band = 0;
};

// What the screen shows at (sx, sy): the picture (a mid grey with darker squares), the white
// border, black bars beside it, and the bezel and room beyond the screen.
float screenLevel(const Screen& s, double sx, double sy)
{
	if (sx < 0 || sy < 0 || sx >= s.W || sy >= s.H)
		return 18;		// the bezel and the room
	const map::Rect& p = s.picture;
	const double x0 = p.x, y0 = p.y, x1 = p.x + p.w, y1 = p.y + p.h;
	if (sx >= x0 && sx < x1 && sy >= y0 && sy < y1)
	{
		const int cx = (int)((sx - x0) / (p.w / 8.0)), cy = (int)((sy - y0) / (p.h / 6.0));
		return ((cx + cy) & 1) ? 120 : 70;
	}
	const double b = s.band;
	if (sx >= x0 - b && sx < x1 + b && sy >= y0 - b && sy < y1 + b)
		return 225;		// the border
	return 8;			// the bars
}

// A camera of w x h looking straight at the screen, `scale` camera pixels to a screen pixel, its
// middle on screen pixel (tx, ty). Each pixel the mean of 4 x 4 samples.
std::vector<uint8_t> camera(const Screen& s, int w, int h, double scale, double tx, double ty)
{
	std::vector<uint8_t> frame((size_t)w * (size_t)h);
	const double cx = (w - 1) / 2.0, cy = (h - 1) / 2.0;
	for (int y = 0; y < h; y++)
		for (int x = 0; x < w; x++)
		{
			double sum = 0;
			for (int j = 0; j < 4; j++)
				for (int i = 0; i < 4; i++)
				{
					const double fx = x - 0.5 + (i + 0.5) / 4, fy = y - 0.5 + (j + 0.5) / 4;
					sum += screenLevel(s, tx + (fx - cx) / scale, ty + (fy - cy) / scale);
				}
			frame[(size_t)y * (size_t)w + (size_t)x] = (uint8_t)std::lround(sum / 16);
		}
	return frame;
}

// Points the drawn gun at (gx, gy) of the game's 640 x 480 and reads it back.
void wholeWay(const char *what, bool widescreen, int gx, int gy, bool expectOff)
{
	Screen s;
	const float content = widescreen ? 16.f / 9.f : 4.f / 3.f;
	const map::Rect flycast = widescreen ? map::Rect{ 0, 0, 1920, 1080 } : map::Rect{ 240, 0, 1440, 1080 };
	s.band = map::bandPixels(s.H, 3);
	s.picture = map::fit(s.W, s.H, flycast, s.band);
	// The game's (gx, gy) on the screen: toGame's inverse.
	const double across = content / (4.0 / 3.0);
	const double x = (gx - 320.0) / (320.0 * across), y = (gy - 240.0) / 240.0;
	const double tx = s.picture.x + (x + 1) / 2 * s.picture.w, ty = s.picture.y + (y + 1) / 2 * s.picture.h;
	const int w = 640, h = 480;
	const std::vector<uint8_t> frame = camera(s, w, h, 0.2, tx, ty);

	track::Options o;
	o.pictureAspect = (float)s.picture.w / (float)s.picture.h;
	o.borderX = (float)s.band / (float)s.picture.w;
	o.borderY = (float)s.band / (float)s.picture.h;
	track::Tracker tracker(o);
	track::Result r;
	for (int i = 0; i < 6; i++)
		r = tracker.update(track::Frame{ frame.data(), w, h, w }, track::Calibration(), i / 60.0);
	const map::Aim a = map::toGame(r.found, r.offScreen, r.x, r.y, content);
	char line[256];
	if (expectOff)
	{
		snprintf(line, sizeof(line), "whole way: %s: found %d, off %d at (%d, %d)", what, (int)r.found, (int)a.off, a.x, a.y);
		check(r.found && a.off && (gx < 0 ? a.x == -24 : gx >= 640 ? a.x == 663 : true), line);
	}
	else
	{
		snprintf(line, sizeof(line), "whole way: %s: (%d, %d) read back as (%d, %d)%s, quality %.2f", what, gx, gy, a.x, a.y,
				a.off ? " off" : "", r.quality);
		check(r.found && !a.off && std::abs(a.x - gx) <= 4 && std::abs(a.y - gy) <= 4, line);
	}
}
}

int main()
{
	bandChecks();
	fitChecks();
	toGameChecks();
	heldChecks();
	reloadShotChecks();
	moveIntoChecks();
	hdrChecks();
	wholeWay("4:3, the middle", false, 320, 240, false);
	wholeWay("4:3, top left", false, 60, 50, false);
	wholeWay("4:3, bottom right", false, 590, 430, false);
	wholeWay("widescreen, the middle", true, 320, 240, false);
	wholeWay("widescreen, left of the middle", true, 120, 300, false);
	wholeWay("widescreen, beyond the 4:3 middle on the left", true, -60, 240, true);
	wholeWay("widescreen, beyond the 4:3 middle on the right", true, 700, 200, true);
	printf("sinden-aim: %d checks, %d failed\n", checks, failures);
	return failures == 0 ? 0 : 1;
}
