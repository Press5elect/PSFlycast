/*
	PSFlyCast - the Sinden Lightgun's aim: the camera's newest picture
	(ps5_sinden.h, read over USB on the gun's own thread) through the title's
	tracker (ps5_sinden_track.h) into Flycast's light gun on the player's port
	(mo_x_abs, mo_y_abs), and the gun's buttons as a device of its own.

	SPDX-FileCopyrightText: 2026 Press5elect
	SPDX-License-Identifier: GPL-3.0-or-later

	From PSSwanStation's sinden_aim.cpp (PSSwanStation by Press5elect), fitted
	to Flycast. Called once a frame from ps5::pad::poll() on the main thread,
	only while "Sinden Lightgun" names a player (Settings, Controls; read at
	start). The tracker is told the border's thickness and the picture's shape
	as vulkan_context.cpp draws them (notePicture), so it does not have to
	guess them, and is made again when they change.

	Where the aim falls in the game's 640 x 480 is ps5_sinden_map.h's toGame:
	the 640 x 480 covers the picture's height and, across, the 4:3 middle of it
	(the sides of a widescreen picture are off the game's). A picture in which
	the screen is not found, or whose aim is off the picture, is an aim off the
	screen: the gun is put just past the nearest edge, and the trigger pulled
	then is Flycast's reload (DC_BTN_RELOAD), which the Dreamcast's gun and the
	NAOMI's each turn into their own. The Atomiswave's gun has no reload (a
	shot off the screen is one): there the trigger stays the trigger off the
	screen, and the reload (the pump) pulls it with the gun off the screen.

	The buttons are a device of its own on that port, "Sinden Lightgun", as
	the PlayStation Move's are (ps5_pad.cpp): its codes (ps5_sinden_map.h) are
	mapped in Controls like any controller's. The first layout follows Sinden's
	defaults and PSSwanStation's: the trigger fires (A; button 1 on an arcade
	board), the pump reloads, the third mouse button is B, the keys a and c are
	Start and b and d B (as Sinden's setup for other emulators has the front
	buttons send them), 1 Start and 5 a coin (arcade), the arrows the D-pad.

	Every ten seconds of play the boot log has a "sinden: aim:" line: how many
	pictures came, in how many the screen was found, the median quality, the
	border's level in the camera (above about 230 it is clipped: the camera's
	exposure is too high), and the tracker's time.
*/
#include "ps5_sinden.h"
#include "ps5_sinden_map.h"
#include "ps5_sinden_track.h"
#include "ps5_diag.h"
#include "ps5_frontend.h"

#include "types.h"
#include "cfg/option.h"
#include "emulator.h"
#include "input/gamepad_device.h"
#include "input/mapping.h"
#include "input/mouse.h"
#include "hw/maple/maple_cfg.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace ps5::sinden
{
namespace
{

// ---- The device

std::string keyName(uint32_t usage)
{
	char text[32];
	if (usage >= 0x04 && usage <= 0x1d)
		snprintf(text, sizeof(text), "Key %c", (char)('A' + usage - 0x04));
	else if (usage >= 0x1e && usage <= 0x27)
		snprintf(text, sizeof(text), "Key %c", usage == 0x27 ? '0' : (char)('1' + usage - 0x1e));
	else
	{
		static const struct { uint32_t usage; const char *name; } named[] = {
			{ 0x28, "Key Enter" }, { 0x29, "Key Escape" }, { 0x2a, "Key Backspace" }, { 0x2b, "Key Tab" },
			{ 0x2c, "Key Space" }, { 0x4f, "Key Right" }, { 0x50, "Key Left" }, { 0x51, "Key Down" },
			{ 0x52, "Key Up" }, { 0xe0, "Left Ctrl" }, { 0xe1, "Left Shift" }, { 0xe2, "Left Alt" },
			{ 0xe3, "Left GUI" }, { 0xe4, "Right Ctrl" }, { 0xe5, "Right Shift" }, { 0xe6, "Right Alt" },
			{ 0xe7, "Right GUI" },
		};
		for (const auto& n : named)
			if (n.usage == usage)
				return n.name;
		snprintf(text, sizeof(text), "Key 0x%02x", (unsigned)usage);
	}
	return text;
}

std::string codeName(uint32_t code)
{
	if (code == map::OffTrigger)
		return "Trigger off screen";
	if (code == map::MouseButton)
		return "Trigger";
	if (code == map::MouseButton + 1)
		return "Pump";
	if (code < map::JoystickButton)
		return "Mouse " + std::to_string(code - map::MouseButton + 1);
	if (code == map::JoystickButton)
		return "Trigger (joystick)";
	if (code == map::JoystickButton + 1)
		return "Pump (joystick)";
	if (code < map::Key)
		return "Joystick " + std::to_string(code - map::JoystickButton + 1);
	if (code < map::OffTrigger)
		return keyName(code - map::Key);
	return {};
}

template<bool Arcade>
class SindenMapping : public InputMapping
{
public:
	SindenMapping()
	{
		name = Arcade ? "Sinden Lightgun (arcade)" : "Sinden Lightgun";
		const auto key = [](uint32_t usage) { return (u32)map::Key + usage; };
		set_button(DC_BTN_A, map::MouseButton);
		add_button(0, DC_BTN_A, map::JoystickButton);
		set_button(DC_BTN_RELOAD, map::OffTrigger);
		add_button(0, DC_BTN_RELOAD, map::MouseButton + 1);
		add_button(0, DC_BTN_RELOAD, map::JoystickButton + 1);
		set_button(DC_BTN_B, map::MouseButton + 2);
		add_button(0, DC_BTN_B, map::JoystickButton + 2);
		add_button(0, DC_BTN_B, key(0x05));		// b
		add_button(0, DC_BTN_B, key(0x07));		// d
		set_button(DC_BTN_START, key(0x04));	// a
		add_button(0, DC_BTN_START, key(0x06));	// c
		add_button(0, DC_BTN_START, key(0x1e));	// 1
		if constexpr (Arcade)
			set_button(DC_BTN_D, key(0x22));	// 5: a coin
		set_button(DC_DPAD_UP, key(0x52));
		set_button(DC_DPAD_DOWN, key(0x51));
		set_button(DC_DPAD_LEFT, key(0x50));
		set_button(DC_DPAD_RIGHT, key(0x4f));
		dirty = false;
	}
};

class SindenGamepad : public GamepadDevice
{
public:
	explicit SindenGamepad(int port) : GamepadDevice(port, "PS5 Sinden")
	{
		_name = "Sinden Lightgun";
		_unique_id = "ps5_sinden";
		for (uint32_t c = 0; c < map::Codes; c++)
			names[c] = codeName(c);
		loadMapping();
	}
	const char *get_button_name(u32 code) override {
		return code < map::Codes && !names[code].empty() ? names[code].c_str() : nullptr;
	}
	void resetMappingToDefault(bool arcade, bool gamepad) override
	{
		if (arcade)
			input_mapper = std::make_shared<SindenMapping<true>>();
		else
			input_mapper = std::make_shared<SindenMapping<false>>();
	}
	void update(const Buttons& b, bool off, bool offIsReload = true)
	{
		held.update(b, off, [this](uint32_t code, bool down) { gamepad_btn_input(code, down); }, offIsReload);
	}
	// The Atomiswave: Flycast's reload held on the port is the trigger pulled off the screen
	// (map::ReloadShot). True while the gun is to be put off the screen.
	bool reloadShot()
	{
		const int port = maple_port();
		if (port < 0 || port >= 4)
			return false;
		const bool triggerHeld = held.held(map::MouseButton) || held.held(map::JoystickButton);
		return reload.update((kcode[port] & DC_BTN_RELOAD) == 0, triggerHeld, [port](bool down) { pullA(port, down); });
	}
	void releaseAll()
	{
		held.release([this](uint32_t code, bool down) { gamepad_btn_input(code, down); });
		releaseReload();
	}
	void releaseReload()
	{
		const int port = maple_port();
		reload.release([port](bool down) { pullA(port, down); });
	}

protected:
	std::shared_ptr<InputMapping> getDefaultMapping() override {
		return std::make_shared<SindenMapping<false>>();
	}

private:
	static void pullA(int port, bool down)
	{
		if (port < 0 || port >= 4)
			return;
		if (down)
			kcode[port] &= ~(u32)DC_BTN_A;
		else
			kcode[port] |= (u32)DC_BTN_A;
	}

	std::string names[map::Codes];
	map::Held held;
	map::ReloadShot reload;
};

std::shared_ptr<SindenGamepad> device;

// ---- The picture as drawn (the render thread) and the border's band (any thread)

std::mutex pictureLock;
float pictureShape[3] = { 4.f / 3.f, 0.f, 0.f };	// aspect, border / width, border / height
std::atomic<int> aimPort{ -1 };		// the port the gun aims in a light gun game, -1 none

bool gunGame(int port)
{
	return port >= 0 && port < 4 && (::settings.input.lightgunGame
			|| (::settings.platform.isConsole() && config::MapleMainDevices[port] == MDT_LightGun));
}

// The shape of the game's own picture before any stretching (transform_matrix.cpp's
// getOutputFramebufferAspectRatio without ScreenStretching): what the 640 x 480 is the 4:3 middle of.
float contentAspect()
{
	if (config::Widescreen && !config::EmulateFramebuffer)
		return config::SuperWidescreen && ::settings.display.height > 0
				? (float)::settings.display.width / (float)::settings.display.height : 16.f / 9.f;
	return 4.f / 3.f;
}

// ---- The tracker

std::unique_ptr<track::Tracker> tracker;
float madeFor[3] = { -1, -1, -1 };	// the picture's aspect and the border's fractions the tracker was made for

// For the boot log's line every ten seconds.
struct Tally
{
	double since = -1;
	int pictures = 0, found = 0, offScreen = 0;
	double trackSeconds = 0, worstSeconds = 0;
	std::vector<float> quality, level;
	bool firstSaid = false;
} tally;

void sayTally(double at)
{
	Tally& t = tally;
	if (t.since < 0)
		t.since = at;
	if (at - t.since < 10.0)
		return;
	auto median = [](std::vector<float>& v) {
		if (v.empty())
			return 0.f;
		std::nth_element(v.begin(), v.begin() + (long)(v.size() / 2), v.end());
		return v[v.size() / 2];
	};
	ps5::diag::mark("sinden: aim: %d pictures in %.0f s, the screen found in %d (%d off the picture); quality %.2f, the "
			"border's level %.0f of 255; the tracker %.2f ms a picture (worst %.2f)", t.pictures, at - t.since, t.found,
			t.offScreen, median(t.quality), median(t.level), t.pictures > 0 ? t.trackSeconds * 1000.0 / t.pictures : 0.0,
			t.worstSeconds * 1000.0);
	const bool first = t.firstSaid;
	t = Tally();
	t.since = at;
	t.firstSaid = first;
}

// What the status page shows.
AimView view;
// The pictures of the last two seconds, for its counts.
struct Seen
{
	double at;
	bool found;
};
std::vector<Seen> recent;

void keepView(const Frame& frame, const track::Result& r, float rawX, float rawY, double at)
{
	AimView& v = view;
	v.picture = frame.number;
	v.at = at;
	v.cameraWidth = frame.width;
	v.cameraHeight = frame.height;
	// The picture made small: the mean of each cell.
	const int tw = std::min(AimView::Thumb, frame.width), th = std::min(AimView::Thumb * 3 / 4, frame.height);
	v.thumbW = tw;
	v.thumbH = th;
	for (int ty = 0; ty < th; ty++)
	{
		const int y0 = ty * frame.height / th, y1 = std::max(y0 + 1, (ty + 1) * frame.height / th);
		for (int tx = 0; tx < tw; tx++)
		{
			const int x0 = tx * frame.width / tw, x1 = std::max(x0 + 1, (tx + 1) * frame.width / tw);
			// Every second pixel each way is enough for a cell's level.
			uint32_t sum = 0, n = 0;
			for (int y = y0; y < y1; y += 2)
				for (int x = x0; x < x1; x += 2, n++)
					sum += frame.luma[(size_t)y * (size_t)frame.stride + (size_t)x];
			v.thumb[ty * tw + tx] = (uint8_t)(n > 0 ? sum / n : 0);
		}
	}
	v.found = r.found;
	v.offScreen = !r.found || r.offScreen;
	v.x = r.x;
	v.y = r.y;
	v.rawX = rawX;
	v.rawY = rawY;
	v.quality = r.quality;
	v.borderLevel = r.borderLevel;
	for (int i = 0; i < 4; i++)
	{
		v.corners[i][0] = r.corners[i].x;
		v.corners[i][1] = r.corners[i].y;
	}
	v.gameX = v.gameY = -1;
	recent.push_back({ at, r.found });
	size_t old = 0;
	while (old < recent.size() && at - recent[old].at > 2.0)
		old++;
	recent.erase(recent.begin(), recent.begin() + (long)old);
	v.seen = (int)recent.size();
	v.foundIn = (int)std::count_if(recent.begin(), recent.end(), [](const Seen& s) { return s.found; });
}

// The newest picture, if there is one, through the tracker: true with `r` its result (the title's
// calibration added) when there was a picture.
bool process(track::Result& r)
{
	Frame frame;
	if (!latestFrame(frame) || frame.luma == nullptr)
		return false;
	float shape[3];
	{
		std::lock_guard<std::mutex> lock(pictureLock);
		std::copy(pictureShape, pictureShape + 3, shape);
	}
	if (!tracker || std::fabs(madeFor[0] - shape[0]) > 1e-3f || std::fabs(madeFor[1] - shape[1]) > 1e-4f
			|| std::fabs(madeFor[2] - shape[2]) > 1e-4f)
	{
		track::Options o;
		o.pictureAspect = shape[0];
		o.borderX = shape[1];
		o.borderY = shape[2];
		tracker = std::make_unique<track::Tracker>(o);
		std::copy(shape, shape + 3, madeFor);
		ps5::diag::mark("sinden: aim: the tracker made for a picture %.3f wide to its height, a border of %.4f x %.4f of it",
				shape[0], shape[1], shape[2]);
	}
	// The gun's own calibration (its serial port): hundredths of a per cent.
	track::Calibration c;
	const sinden::Calibration gun = calibration();
	if (gun.known && std::abs(gun.rawX - 10000) <= 9900 && std::abs(gun.rawY - 10000) <= 9900)
	{
		c.offsetX = gun.rawX - 10000;
		c.offsetY = gun.rawY - 10000;
	}
	const double began = now();
	r = tracker->update(track::Frame{ frame.luma, frame.width, frame.height, frame.stride }, c, frame.time);
	const double took = now() - began;
	// The title's own calibration, in the same units (ten-thousandths of the picture, -1 to 1
	// being its whole width: two ten-thousandths a unit).
	const float rawX = r.x, rawY = r.y;
	if (r.found)
	{
		r.x += (float)ps5::options().sindenOffsetX * 2e-4f;
		r.y += (float)ps5::options().sindenOffsetY * 2e-4f;
		r.offScreen = r.x < -1.f || r.x > 1.f || r.y < -1.f || r.y > 1.f;
	}
	keepView(frame, r, rawX, rawY, began);

	Tally& t = tally;
	t.pictures++;
	t.found += r.found ? 1 : 0;
	t.offScreen += r.found && r.offScreen ? 1 : 0;
	t.trackSeconds += took;
	t.worstSeconds = std::max(t.worstSeconds, took);
	if (r.found)
	{
		t.quality.push_back(r.quality);
		t.level.push_back(r.borderLevel);
		if (!t.firstSaid)
		{
			t.firstSaid = true;
			ps5::diag::mark("sinden: aim: the screen found first at picture %llu: aim %.3f, %.3f%s, quality %.2f, turned %.1f "
					"degrees, the border's level %.0f", (unsigned long long)frame.number, r.x, r.y,
					r.offScreen ? " (off the picture)" : "", r.quality, r.roll, r.borderLevel);
		}
	}
	sayTally(began);
	return true;
}

// The aim as last tracked.
map::Aim lastAim;
double lastAimAt = -1;
bool aiming = false;

bool gunPresent(State s)
{
	return s == State::Found || s == State::Streaming || s == State::Failed;
}
}

void aimFrame()
{
	const int player = ps5::options().sinden;
	if (player < 1 || player > 2)
		return;
	const State st = state();
	if (!gunPresent(st))
	{
		if (device)
		{
			device->releaseAll();
			GamepadDevice::Unregister(device);
			device.reset();
			ps5::diag::mark("sinden: aim: the gun's device let go (%s)", stateName(st));
		}
		aiming = false;
		aimPort = -1;
		return;
	}
	if (!device)
	{
		device = std::make_shared<SindenGamepad>(player - 1);
		GamepadDevice::Register(device);
		// Register puts the device on the port saved for it (input/maple_ps5_sinden), which
		// SaveMaplePorts wrote from an earlier choice: the setting names the player.
		device->set_maple_port(player - 1);
		ps5::diag::mark("sinden: aim: the gun is a device on port %c", 'A' + device->maple_port());
	}
	const int port = device->maple_port();
	// The buttons work from Found on; the aim (the port taken from the DualSense or the Move, the
	// border drawn) only while the camera streams: a gun whose camera failed, or that is still
	// being set up, would only hold the port's aim off the screen.
	const bool aimHere = st == State::Streaming && gunGame(port) && !config::Rotate90;
	aimPort = aimHere ? port : -1;

	if (aimHere)
	{
		track::Result r;
		if (process(r))
		{
			lastAim = map::toGame(r.found, r.offScreen, r.x, r.y, contentAspect());
			lastAimAt = now();
			view.gameX = lastAim.off ? -1 : lastAim.x;
			view.gameY = lastAim.off ? -1 : lastAim.y;
		}
		// No picture for half a second (the camera stalled): off the screen, so nothing is shot by chance.
		aiming = lastAimAt >= 0 && now() - lastAimAt < 0.5;
		map::Aim aim = aiming ? lastAim : map::Aim();
		if (::settings.platform.isAtomiswave())
		{
			// No reload on the Atomiswave's gun: the trigger off the screen stays the trigger, and
			// the reload (the pump) is the trigger pulled with the gun off the screen.
			device->update(buttons(), aim.off, false);
			if (device->reloadShot())
				aim = map::Aim();
			mo_x_abs[port] = aim.x;
			mo_y_abs[port] = aim.y;
		}
		else
		{
			mo_x_abs[port] = aim.x;
			mo_y_abs[port] = aim.y;
			device->update(buttons(), aim.off);
		}
	}
	else
	{
		aiming = false;
		device->releaseReload();
		device->update(buttons(), false);
	}
}

bool aims(int port)
{
	return aiming && port >= 0 && port == aimPort.load();
}

int borderBand(int screenHeight)
{
	const int player = ps5::options().sinden;
	if (player < 1 || player > 2 || aimPort.load() < 0 || screenHeight <= 0 || state() == State::Off)
		return 0;
	return map::bandPixels(screenHeight, ps5::options().sindenBorder);
}

void notePicture(int width, int height, int band)
{
	if (width <= 0 || height <= 0)
		return;
	std::lock_guard<std::mutex> lock(pictureLock);
	pictureShape[0] = (float)width / (float)height;
	pictureShape[1] = (float)band / (float)width;
	pictureShape[2] = (float)band / (float)height;
}

// The picture's place without the border and with it (DrawFrame), for the crosshair.
int boxBand = 0;
int plainBox[4] = {}, drawnBox[4] = {};

void notePictureBox(int band, const int plain[4], const int drawn[4])
{
	std::lock_guard<std::mutex> lock(pictureLock);
	boxBand = band > 0 && plain[2] > 0 && plain[3] > 0 ? band : 0;
	if (boxBand > 0)
	{
		std::copy(plain, plain + 4, plainBox);
		std::copy(drawn, drawn + 4, drawnBox);
	}
}

void toBorderedPicture(float& x, float& y)
{
	std::lock_guard<std::mutex> lock(pictureLock);
	if (boxBand <= 0)
		return;
	map::moveInto(map::Rect{ plainBox[0], plainBox[1], plainBox[2], plainBox[3] },
			map::Rect{ drawnBox[0], drawnBox[1], drawnBox[2], drawnBox[3] }, x, y);
}

const AimView& aimView()
{
	return view;
}

void watchFrame()
{
	const int player = ps5::options().sinden;
	if (player < 1 || player > 2 || state() == State::Off)
		return;
	track::Result r;
	process(r);
}

}
