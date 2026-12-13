/*
	PSFlyCast - the Sinden Lightgun's arithmetic between the screen and Flycast's light guns:
	where the picture goes with the white border round it, where the tracker's aim falls in the
	game's 640 x 480, and the gun's buttons as a device's codes. Pure (no Flycast, no console), so
	shell/ps5/tests/sinden-aim runs it on a PC. ps5_sinden_aim.cpp and vulkan_context.cpp use it.

	SPDX-FileCopyrightText: 2026 Press5elect
	SPDX-License-Identifier: GPL-3.0-or-later

	After PSSwanStation's (PSSwanStation by Press5elect: ui.cpp's border, sinden_aim.cpp's buttons),
	fitted to Flycast's light guns: the Dreamcast's maple light gun and the NAOMI and Atomiswave
	guns all read an absolute place per port in the game's 640 x 480 (mo_x_abs, mo_y_abs), and a
	shot off the screen (a reload) is Flycast's DC_BTN_RELOAD, which each of them turns into its own.
*/
#pragma once

#include "ps5_sinden.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace ps5::sinden::map
{

// The border's thickness on a screen `screenHeight` pixels high: `percent` of it (1 to 8), at
// least 2 pixels.
inline int bandPixels(int screenHeight, int percent)
{
	return std::max(2, (int)std::lround(screenHeight * std::clamp(percent, 1, 8) / 100.0));
}

// The game's picture on the screen (pixels).
struct Rect
{
	int x = 0, y = 0, w = 0, h = 0;
};

// The picture as Flycast places it (`picture`, on a screen of `width` x `height`) made smaller,
// its shape kept, until the border of `band` pixels fits round it on every side; centred. A
// picture that already leaves room for it stays as it is. The border is drawn just outside the
// rectangle returned: none of the picture is covered.
inline Rect fit(int width, int height, const Rect& picture, int band)
{
	if (picture.w <= 0 || picture.h <= 0 || band <= 0)
		return picture;
	const int roomW = width - 2 * band, roomH = height - 2 * band;
	if (roomW <= 0 || roomH <= 0)
		return picture;
	const double scale = std::min({ 1.0, (double)roomW / picture.w, (double)roomH / picture.h });
	Rect r;
	r.w = std::max(1, (int)std::floor(picture.w * scale));
	r.h = std::max(1, (int)std::floor(picture.h * scale));
	if (scale >= 1.0)
	{
		r.x = picture.x;
		r.y = picture.y;
	}
	else
	{
		r.x = (width - r.w) / 2;
		r.y = (height - r.h) / 2;
	}
	return r;
}

// A place on the screen for the picture at `from` moved to the same place in it at `to` (the
// crosshair, osd.cpp's, for a picture made smaller by fit).
inline void moveInto(const Rect& from, const Rect& to, float& x, float& y)
{
	if (from.w <= 0 || from.h <= 0)
		return;
	x = (float)to.x + (x - (float)from.x) * (float)to.w / (float)from.w;
	y = (float)to.y + (y - (float)from.y) * (float)to.h / (float)from.h;
}

// The border's level in the picture's layer with HDR on, so that ps5_hdr.cpp's pass shows it at
// the white level (`whiteNits`) rather than raised to the highlights' peak (`peakNits`), as it
// raises the picture's 1.0. That pass: the luminance l = value^2.2; above KNEE 0.5 it is
// multiplied up to l + (peak / white - 1) * t^2, t = (l - KNEE) / (1 - KNEE); this is the value
// whose result is 1 (the quadratic solved). Without highlights (peak not above white) 1.
inline float hdrBorderLevel(int whiteNits, int peakNits)
{
	const double white = std::max(1, whiteNits), knee = 0.5;
	const double r = (double)peakNits / white;
	if (!(r > 1.0))
		return 1.f;
	const double a = (r - 1.0) / ((1.0 - knee) * (1.0 - knee));
	const double v = (-1.0 + std::sqrt(1.0 + 4.0 * a * (1.0 - knee))) / (2.0 * a);
	return (float)std::pow(knee + v, 1.0 / 2.2);
}

// Where the gun points, in Flycast's light gun coordinates.
struct Aim
{
	int x = -24, y = -18;		// mo_x_abs, mo_y_abs: 0 to 639 and 0 to 479 on the picture
	bool off = true;			// off the game's picture: a shot is a reload
};

// The tracker's aim (-1 to 1 across and down the picture inside the border: found, and whether
// it is off the picture) in the game's 640 x 480. Flycast's 640 x 480 covers the picture's whole
// height and, across, the middle of it as wide as a 4:3 picture of that content would be
// (osd.cpp's getCrosshairPosition, the inverse): `contentAspect` is the picture's shape before
// any stretching, 4:3, or 16:9 (or the display's) with the widescreen rendering, whose sides
// beyond the 4:3 middle are off the game's picture. Off: the place a pad's gun takes past the
// edge nearest the aim (ps5_pad.cpp lets a gun out to -24 .. 663 and -18 .. 497).
inline Aim toGame(bool found, bool offPicture, float x, float y, float contentAspect)
{
	Aim a;
	if (!found || !std::isfinite(x) || !std::isfinite(y))
		return a;
	const float across = contentAspect > 0.f ? contentAspect / (4.f / 3.f) : 1.f;
	const float gx = 320.f + x * 320.f * across, gy = 240.f + y * 240.f;
	a.off = offPicture || gx < 0.f || gx >= 640.f || gy < 0.f || gy >= 480.f;
	if (a.off)
	{
		a.x = gx < 0.f ? -24 : gx >= 640.f ? 663 : (int)std::lround(gx);
		a.y = gy < 0.f ? -18 : gy >= 480.f ? 497 : (int)std::lround(gy);
		if (a.x >= 0 && a.x < 640 && a.y >= 0 && a.y < 480)
		{
			// Off the picture by the tracker but inside the 640 x 480 by rounding: past the nearer edge.
			if (std::fabs(x) >= std::fabs(y))
				a.x = x < 0.f ? -24 : 663;
			else
				a.y = y < 0.f ? -18 : 497;
		}
		return a;
	}
	a.x = std::clamp((int)std::lround(gx), 0, 639);
	a.y = std::clamp((int)std::lround(gy), 0, 479);
	return a;
}

// The gun's buttons as a device's button codes, which Flycast's mappings (and Controls) turn into
// the game's buttons.
enum Code : uint32_t
{
	MouseButton = 0,		// + n: mouse button n + 1 (0 to 15); 0 the trigger, 1 the pump in Sinden's defaults
	JoystickButton = 16,	// + n: joystick button n + 1 (0 to 31), the gun's joystick mode
	Key = 64,				// + HID usage (page 7, 0 to 255): a key the gun sends
	OffTrigger = 320,		// the trigger pulled while the gun points off the picture
	Codes = 321,
};

// The codes held now, from the gun's buttons: the trigger (the first mouse or joystick button)
// pulled while the gun points off the picture is OffTrigger in its place (a reload), decided as it
// is pulled and kept until it is let go. `changed(code, down)` is told each change. With
// `offIsReload` false (the Atomiswave, whose gun has no reload: a shot off the screen is one) the
// trigger stays the trigger off the picture too.
class Held
{
public:
	template<typename Changed>
	void update(const Buttons& b, bool off, Changed changed, bool offIsReload = true)
	{
		bool now[Codes] = {};
		for (uint32_t i = 0; i < 16; i++)
			now[MouseButton + i] = ((b.mouse >> i) & 1u) != 0;
		for (uint32_t i = 0; i < 32; i++)
			now[JoystickButton + i] = ((b.joystick >> i) & 1u) != 0;
		for (uint8_t k : b.keys)
			if (k != 0)
				now[Key + k] = true;
		for (uint32_t i = 0; i < 8; i++)
			if (((b.modifiers >> i) & 1u) != 0)
				now[Key + 0xE0 + i] = true;
		// The trigger (each way it can come): on or off the picture as it is pulled, until let go.
		for (int t = 0; t < 2; t++)
		{
			const uint32_t trigger = t == 0 ? (uint32_t)MouseButton : (uint32_t)JoystickButton;
			const bool pulled = now[trigger];
			if (pulled && !pulled_[t])
				offShot_[t] = off && offIsReload;
			pulled_[t] = pulled;
			if (!pulled)
				offShot_[t] = false;
			else if (offShot_[t])
			{
				now[trigger] = false;
				now[OffTrigger] = true;
			}
		}
		for (uint32_t c = 0; c < Codes; c++)
			if (now[c] != held_[c])
			{
				held_[c] = now[c];
				changed(c, now[c]);
			}
	}
	// Everything let go (the gun gone, the device taken away).
	template<typename Changed>
	void release(Changed changed)
	{
		for (uint32_t c = 0; c < Codes; c++)
			if (held_[c])
			{
				held_[c] = false;
				changed(c, false);
			}
		pulled_[0] = pulled_[1] = offShot_[0] = offShot_[1] = false;
	}
	bool held(uint32_t code) const { return code < Codes && held_[code]; }

private:
	bool held_[Codes] = {};
	bool pulled_[2] = {};		// the mouse's and the joystick's trigger, as the gun sends them
	bool offShot_[2] = {};		// that pull began off the picture
};

// The Atomiswave's gun has no reload of its own (maple_devs.cpp's atomiswave_lightgun reports the
// trigger only, and maple_cfg.cpp's DC_BTN_RELOAD goes nowhere): a game reloads on a shot off the
// screen. So there, while Flycast's reload is held on the gun's port (the pump, by the first
// layout), the trigger is pulled with the gun put off the screen. `update` is told whether the
// reload is held and whether the gun's trigger is (then the trigger is already down: it is neither
// pulled nor let go here); `pull(down)` pulls or lets go the game's trigger. It returns whether the
// gun is to be put off the screen.
class ReloadShot
{
public:
	template<typename Pull>
	bool update(bool reloadHeld, bool triggerHeld, Pull pull)
	{
		if (reloadHeld && !active_)
		{
			active_ = true;
			pulled_ = !triggerHeld;
			if (pulled_)
				pull(true);
		}
		else if (!reloadHeld && active_)
		{
			active_ = false;
			if (pulled_ && !triggerHeld)
				pull(false);
			pulled_ = false;
		}
		return active_;
	}
	template<typename Pull>
	void release(Pull pull)
	{
		if (pulled_)
			pull(false);
		active_ = pulled_ = false;
	}

private:
	bool active_ = false;	// the reload held
	bool pulled_ = false;	// and the trigger pulled for it here
};

}
