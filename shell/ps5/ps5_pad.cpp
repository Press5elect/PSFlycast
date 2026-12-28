/*
	PSFlyCast - the DualSense, read through libScePad.

	Copyright 2026 Press5elect and the PSFlyCast contributors
	SPDX-License-Identifier: GPL-2.0-or-later

	The calls and the sample layout are the ones two PS5 projects proved on the
	console: scePadOpen for the logged-in user, retried while the pad service
	starts (PS5 RetroArch), scePadReadState, the 120-byte state with the
	connection flag at 0x4c, and scePadSetVibrationMode(2) before rumble
	(PS5SX2, whose testers found a PS5 title's pad starts in haptics mode).
*/
#include "ps5_pad.h"
#include "ps5_release_gate.h"
#include "third_party/move_management/move_management_client.hpp"
#include "third_party/move_management/aim_screen_profile.hpp"

#include <time.h>
// The kernel's own clock_gettime (ps5-link.sh wraps it with ps5_clock.c's).
extern "C" int __real_clock_gettime(clockid_t clock, struct timespec *now);
#include "ps5_diag.h"
#include "ps5_frontend.h"
#include "ps5_sinden.h"
#include "input/mouse.h"
#include "emulator.h"
#include "input/gamepad_device.h"
#include "input/mapping.h"
#include "cfg/option.h"
#include "hw/maple/maple_cfg.h"
#include "hw/maple/maple_if.h"
#include "hw/naomi/naomi_cart.h"
#include "reios/reios.h"
#include "network/ggpo.h"
#include "oslib/oslib.h"
#include "ui/gui.h"
#include "ui/settings.h"
#include "log/Log.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <memory>
#include <string>
#include <tuple>

extern "C"
{
int scePadInit(void);
int scePadOpen(int32_t userId, int32_t type, int32_t index, const void *param);
int scePadGetHandle(int32_t userId, int32_t type, int32_t index);
int scePadReadState(int32_t handle, void *data);
int scePadClose(int32_t handle);
int scePadSetVibration(int32_t handle, const void *param);
int scePadSetVibrationMode(int32_t handle, int32_t mode);
int scePadSetLightBar(int32_t handle, const void *colour);
int scePadResetLightBar(int32_t handle);
int scePadSetMotionSensorState(int32_t handle, bool enabled);
int scePadGetControllerInformation(int32_t handle, void *information);
int sceUserServiceInitialize(const void *params);
int sceUserServiceGetInitialUser(int32_t *userId);
int sceUserServiceGetLoginUserIdList(int32_t *userIds);
int sceKernelUsleep(uint32_t microseconds);
}

// The vibration pack's frequency per player, in Hz (core/hw/maple/maple_devs.cpp).
extern float purupuruFrequencyHz[MAPLE_PORTS];

namespace ps5::pad
{

config::Option<int> StickAsDpad("StickAsDpad", StickDpadAuto, "ps5");
config::Option<int> LightGunAim("LightGunAim", AimStick, "ps5");
config::Option<int> MotionAimDirection("MotionAimDirection", 0, "ps5");
config::Option<int> MotionAimSpeed("MotionAimSpeed", 100, "ps5");
config::Option<int> MotionAimSmoothing("MotionAimSmoothing", 1, "ps5");
config::Option<bool> PSMove("PSMove", false, "ps5");
config::Option<int> TurboButtons("TurboButtons", 0, "ps5");
config::Option<int> TurboRate("TurboRate", 1, "ps5");
config::Option<int> PadProfile("PadProfile", 0, "ps5");
config::Option<int> PadMouseSpeed("PadMouseSpeed", 4, "ps5");
config::Option<int> PadMouseDeadZone("PadMouseDeadZone", 15, "ps5");
config::Option<int> PadMouseCurve("PadMouseCurve", 1, "ps5");
config::Option<int> PadSmoothing("PadSmoothing", 0, "ps5");
config::Option<int> PadAxisX("PadAxisX", AxisNormal, "ps5");
config::Option<int> PadAxisY("PadAxisY", AxisNormal, "ps5");
config::Option<int> PadMouseSource("PadMouseSource", MouseFromStick, "ps5");
config::Option<int> PadType("PadType", PadTypeStandard, "ps5");
config::Option<int> Peripherals("Peripherals", PeripheralsAsSettings, "ps5");
config::Option<int> PadRightTurns("PadRightTurns", 0, "ps5");
config::Option<int> PadRightTriggers("PadRightTriggers", 0, "ps5");

namespace
{

// What the first player's layout has on the sticks' directions (boundStickDirections), from its last poll.
std::atomic<u32> player1Sticks{0};

// The pad's state, as scePadReadState gives it: the layout PS5 RetroArch and
// PS5SX2 read the buttons, sticks and connection flag from, and ProsperoLight
// (BlackBearReloaded) the motion sensor and the touch pad.
struct alignas(8) PadData
{
	uint32_t buttons;
	uint8_t lx, ly, rx, ry;
	uint8_t l2, r2;
	uint8_t pad0[2];
	float orientation[4];			// 0x0c
	float acceleration[3];			// 0x1c, in g
	float angularVelocity[3];		// 0x28, in radians a second
	uint8_t touchCount;				// 0x34
	uint8_t pad1[7];
	struct
	{
		uint16_t x, y;
		uint8_t id;
		uint8_t pad[3];
	} touch[2];						// 0x3c
	int32_t connected;				// 0x4c
	uint64_t timestamp;				// 0x50, in microseconds
	uint8_t rest[256];				// the state is 120 bytes; room for a larger one
};
static_assert(offsetof(PadData, acceleration) == 0x1c, "acceleration at 0x1c");
static_assert(offsetof(PadData, angularVelocity) == 0x28, "angular velocity at 0x28");
static_assert(offsetof(PadData, touchCount) == 0x34, "touch count at 0x34");
static_assert(offsetof(PadData, touch) == 0x3c, "touches at 0x3c");
static_assert(offsetof(PadData, connected) == 0x4c, "connection flag at 0x4c");
static_assert(offsetof(PadData, timestamp) == 0x50, "timestamp at 0x50");

// The 1 euro filter (Casiez, Roussel and Vogel, 2012) on the place the pad
// points at, both directions together: the slower it moves, the lower the
// cutoff, so a pad held nearly still loses the hand's shake, and one turned
// quickly follows with little lag. The speed that sets the cutoff is itself
// smoothed, at 1 Hz, as the paper has it.
struct MotionFilter
{
	float x = 0, y = 0;		// the last filtered place, in radians
	float speed = 0;		// its smoothed speed, radians a second
	bool started = false;

	static float alpha(float cutoff, float dt)
	{
		const float tau = 1.f / (2.f * 3.14159265f * cutoff);
		return 1.f / (1.f + tau / dt);
	}
	// px and py are the place as the sensor gives it, and become the filtered one.
	void apply(float& px, float& py, float dt, float minCutoff, float beta)
	{
		if (!started)
		{
			x = px;
			y = py;
			speed = 0.f;
			started = true;
			return;
		}
		const float moved = std::hypot(px - x, py - y) / dt;
		speed += alpha(1.f, dt) * (moved - speed);
		const float a = alpha(minCutoff + beta * speed, dt);
		x += a * (px - x);
		y += a * (py - y);
		px = x;
		py = y;
	}
	// The place's origin moved by this much (what was handed on is taken off).
	void shift(float dx, float dy)
	{
		x -= dx;
		y -= dy;
	}
	void reset()
	{
		started = false;
		speed = 0.f;
	}
};

// Flycast input codes for this device: buttons are their libScePad bit index,
// axes are 0 LX, 1 LY, 2 RX, 3 RY, 4 L2, 5 R2.
enum Axis : u32 { AxisLX, AxisLY, AxisRX, AxisRY, AxisL2, AxisR2 };
constexpr u32 code(u32 bit) { return (u32)__builtin_ctz(bit); }

const struct { u32 bit; const char *name; } buttonNames[] = {
	{ Cross, "Cross" }, { Circle, "Circle" }, { Square, "Square" }, { Triangle, "Triangle" },
	{ L1, "L1" }, { R1, "R1" }, { L2, "L2" }, { R2, "R2" }, { L3, "L3" }, { R3, "R3" },
	{ Options, "OPTIONS" }, { TouchPad, "Touch pad" },
	{ Up, "D-Pad Up" }, { Down, "D-Pad Down" }, { Left, "D-Pad Left" }, { Right, "D-Pad Right" },
};
const char *axisNames[] = { "Left Stick X", "Left Stick Y", "Right Stick X", "Right Stick Y", "L2", "R2" };

// The DualSense's default layout. Console: Cross A, Circle B, Square X,
// Triangle Y, L2/R2 the analog triggers, L1/R1 Z and C (the six-button pad).
// Arcade: Cross Square Circle Triangle R1 L1 are buttons 1 to 6, L3 inserts a
// coin and R3 is the service button. The touch pad opens the quick menu.
template<bool Arcade>
class DualSenseMapping : public InputMapping
{
public:
	DualSenseMapping()
	{
		name = Arcade ? "DualSense (arcade)" : "DualSense";
		if constexpr (Arcade)
		{
			set_button(DC_BTN_A, code(Cross));
			set_button(DC_BTN_B, code(Square));
			set_button(DC_BTN_C, code(Circle));
			set_button(DC_BTN_X, code(Triangle));
			set_button(DC_BTN_Y, code(R1));
			set_button(DC_BTN_Z, code(L1));
			set_button(DC_BTN_D, code(L3));			// coin
			set_button(DC_DPAD2_UP, code(R3));		// service
		}
		else
		{
			set_button(DC_BTN_A, code(Cross));
			set_button(DC_BTN_B, code(Circle));
			set_button(DC_BTN_X, code(Square));
			set_button(DC_BTN_Y, code(Triangle));
			set_button(DC_BTN_Z, code(L1));
			set_button(DC_BTN_C, code(R1));
		}
		set_button(DC_BTN_START, code(Options));
		set_button(DC_DPAD_UP, code(Up));
		set_button(DC_DPAD_DOWN, code(Down));
		set_button(DC_DPAD_LEFT, code(Left));
		set_button(DC_DPAD_RIGHT, code(Right));
		set_button(EMU_BTN_MENU, code(TouchPad));

		set_axis(DC_AXIS_LEFT, AxisLX, false);
		set_axis(DC_AXIS_RIGHT, AxisLX, true);
		set_axis(DC_AXIS_UP, AxisLY, false);
		set_axis(DC_AXIS_DOWN, AxisLY, true);
		set_axis(DC_AXIS2_LEFT, AxisRX, false);
		set_axis(DC_AXIS2_RIGHT, AxisRX, true);
		set_axis(DC_AXIS2_UP, AxisRY, false);
		set_axis(DC_AXIS2_DOWN, AxisRY, true);
		set_axis(DC_AXIS_LT, AxisL2, true);
		set_axis(DC_AXIS_RT, AxisR2, true);
		addTrigger(AxisL2, false);
		addTrigger(AxisR2, false);
		dirty = false;
	}
};

// Whether a PlayStation Move aims this port's light gun, and the Move devices let go (the Move
// section, below).
bool moveAiming(int port);
void stopMove();

class DualSenseGamepad : public GamepadDevice
{
public:
	DualSenseGamepad(int index, int32_t userId, int32_t handle)
		: GamepadDevice(index, "PS5"), userId(userId), handle(handle)
	{
		_name = "DualSense";
		_unique_id = "ps5_pad_" + std::to_string(index);
		hasAnalogStick = true;
		rumbleEnabled = true;
		loadMapping();
		if (input_mapper && input_mapper->getTriggers().empty())
		{
			input_mapper->addTrigger(AxisL2, false);
			input_mapper->addTrigger(AxisR2, false);
		}
	}

	const char *get_button_name(u32 code) override
	{
		for (const auto& b : buttonNames)
			if (pad::code(b.bit) == code)
				return b.name;
		if (code >= StickCodeBase && code < StickCodeBase + StickDirections)
			return stickDirectionName((int)(code - StickCodeBase));
		return nullptr;
	}
	const char *get_axis_name(u32 code) override {
		return code < std::size(axisNames) ? axisNames[code] : nullptr;
	}

	void resetMappingToDefault(bool arcade, bool gamepad) override
	{
		if (arcade)
			input_mapper = std::make_shared<DualSenseMapping<true>>();
		else
			input_mapper = std::make_shared<DualSenseMapping<false>>();
	}

	// The core's vibration pack: power 0 to 1 (its levels 1 to 7 are 1/7 to 1),
	// and the fraction of the way per millisecond a fade goes, positive down
	// to nothing over the duration, negative up to full.
	void rumble(float power, float inclination, u32 durationMs) override
	{
		rumbleStart = std::clamp(power, 0.f, 1.f);
		rumbleInclination = inclination;
		const int port = maple_port();
		rumbleHz = port >= 0 && port < MAPLE_PORTS ? purupuruFrequencyHz[port] : 0.f;
		rumbleStarted = now();
		rumbleUntil = rumbleStarted + durationMs;
	}

	void update_rumble() override
	{
		u8 large = 0, small = 0;
		const u64 t = now();
		if (t < rumbleUntil && rumbleStart > 0.f)
		{
			const float elapsed = (float)(t - rumbleStarted);
			float p = rumbleStart;
			if (rumbleInclination > 0.f)
				p *= std::max(1.f - rumbleInclination * elapsed, 0.f);
			else if (rumbleInclination < 0.f)
				p += (1.f - p) * std::min(-rumbleInclination * elapsed, 1.f);
			// The pack's level 1 is still felt on the real motor; a DualSense
			// barely moves under a fifth of its range, so levels 1 to 7 map to
			// 50 to 255, and anything under level 1 (the end of a fade) goes
			// down to nothing in a line.
			const float packLevel = p * 7.f;
			float v = packLevel <= 1.f ? packLevel * 50.f : 50.f + (packLevel - 1.f) * (205.f / 6.f);
			v = std::clamp(v * rumblePower / 100.f, 0.f, 255.f);
			// The pack has one motor, a heavy one: the large motor carries it. Only
			// from about 20 Hz, where the pack's buzz is quicker than the large
			// motor follows, the small one joins in, fully at 30 Hz.
			const float blend = std::clamp((rumbleHz - 20.f) / 10.f, 0.f, 1.f);
			large = (u8)std::lround(v);
			small = (u8)std::lround(v * blend);
		}
		if (t < buzzUntil)
		{
			large = std::max(large, buzzLarge);
			small = std::max(small, buzzSmall);
		}
		if (large != sentLarge || small != sentSmall)
		{
			// { large motor, small motor }
			const uint8_t param[2] = { large, small };
			scePadSetVibration(handle, param);
			sentLarge = large;
			sentSmall = small;
		}
	}

	// The menus' buzz (ps5::pad::menuBuzz), over the vibration pack's: the small motor's tick,
	// the large one joining for strong ones (PSWin's and OGBox's).
	void buzz(float strength, u32 durationMs)
	{
		strength = std::clamp(strength, 0.f, 1.f);
		buzzSmall = (u8)std::lround(strength * 255.f);
		buzzLarge = (u8)std::lround(strength > 0.6f ? (strength - 0.6f) * 2.5f * 255.f : 0.f);
		buzzUntil = now() + durationMs;
	}

	void stopRumble()
	{
		rumbleUntil = 0;
		update_rumble();
	}

	// Feeds Flycast what changed since the last poll. Where the left stick is
	// also the d-pad, the directions it is pushed in are d-pad buttons held:
	// they go through the layout like the d-pad's own, so a game with a digital
	// joystick (most arcade games) is played with either.
	void feed(const State& s, const PadData& rawIn)
	{
		lastState = s;
		lastRaw = rawIn;
		// What was held when the menu closed, of the whole pad: the buttons the mouse and the
		// keyboard have (ps5_usbinput.cpp asks player1InputGated) and the sticks' directions
		// are kept from the game as the controller's buttons are (gate, below).
		aside.pass(s.buttons);
		sticksGate.pass(stickBits(s));
		u32 buttons = s.buttons;
		// What the mouse and keyboard have of this pad is not the controller's as well.
		PadData raw = rawIn;
		if (maple_port() == 0)
		{
			const ps5::usb::Taken taken = ps5::usb::padTaken();
			buttons &= ~taken.buttons;
			if (taken.l2) { raw.l2 = 0; buttons &= ~L2; }
			if (taken.r2) { raw.r2 = 0; buttons &= ~R2; }
			if (taken.lx) raw.lx = 128;
			if (taken.ly) raw.ly = 128;
		}
		// Both stick clicks together start, and then split, a speedrun (the
		// timer is in the quick menu); only the first player's pad does. In a game that has no
		// splits they are held for a second to start one: pressed by accident in play, they put a
		// timer on the picture.
		if (maple_port() == 0 && ps5::speedrun::loaded())
		{
			const bool both = (s.buttons & (L3 | R3)) == (L3 | R3);
			if (both && (s.pressed & (L3 | R3)) != 0)
			{
				bothSticksAt = now();
				if (ps5::speedrun::inUse())
				{
					bothSticksAt = 0;
					ps5::speedrun::startOrSplit();
				}
			}
			else if (!both)
				bothSticksAt = 0;
			else if (bothSticksAt != 0 && now() - bothSticksAt >= 1000)
			{
				bothSticksAt = 0;
				ps5::speedrun::startOrSplit();
			}
		}
		if (stickIsDpad())
			buttons |= stickDirections(raw.lx, raw.ly);
		else
			stickHeld = 0;
		// What was held when the menu closed is not the game's until let go.
		buttons = gate.pass(buttons);
		if ((gate.held & L2) != 0) raw.l2 = 0;
		if ((gate.held & R2) != 0) raw.r2 = 0;
		// Turbo: a held button of the chosen ones is up for every other half
		// period. The clock is the console's, so every button beats together.
		const u32 turbo = (u32)TurboButtons & (Cross | Circle | Square | Triangle | L1 | R1);
		if (turbo != 0 && (buttons & turbo) != 0)
		{
			static const u64 halfMs[3] = { 71, 50, 33 };
			if ((now() / halfMs[std::clamp((int)TurboRate, 0, 2)]) % 2 == 1)
				buttons &= ~turbo;
		}
		// A press can close the menu from within gamepad_btn_input (the touch pad, OPTIONS:
		// gui_open_settings resumes the game), and the menu's watch then feeds this pad again,
		// gated (gateHeld): so what the game was given is kept bit by bit as it is sent, and once
		// the gate was armed in there, that feed has done this one's work.
		const u32 armsBefore = arms;
		u32 changed = buttons ^ lastButtons;
		while (changed != 0)
		{
			const u32 bit = changed & -changed;
			changed &= ~bit;
			lastButtons ^= bit;
			gamepad_btn_input(pad::code(bit), (buttons & bit) != 0);
			if (arms != armsBefore)
				return;
		}
		// The sticks' directions, as buttons for whatever is mapped to them.
		{
			ps5::usb::Taken taken;
			if (maple_port() == 0)
				taken = ps5::usb::padTaken();
			u32 sticks = 0;
			const float t = 0.5f;
			if (!taken.ly && s.ly < -t) sticks |= 1u << StickLeftUp;
			if (!taken.ly && s.ly > t) sticks |= 1u << StickLeftDown;
			if (!taken.lx && s.lx < -t) sticks |= 1u << StickLeftLeft;
			if (!taken.lx && s.lx > t) sticks |= 1u << StickLeftRight;
			if (s.py < -t) sticks |= 1u << StickRightUp;
			if (s.py > t) sticks |= 1u << StickRightDown;
			if (s.px < -t) sticks |= 1u << StickRightLeft;
			if (s.px > t) sticks |= 1u << StickRightRight;
			sticks &= ~sticksGate.held;
			u32 moved = sticks ^ lastSticks;
			while (moved != 0)
			{
				const u32 bit = moved & -moved;
				moved &= ~bit;
				lastSticks ^= bit;
				gamepad_btn_input(StickCodeBase + (u32)__builtin_ctz(bit), (sticks & bit) != 0);
				if (arms != armsBefore)
					return;
			}
		}

		int axes[6] = {
			stick(raw.lx), stick(raw.ly), stick(raw.rx), stick(raw.ry),
			trigger(raw.l2), trigger(raw.r2)
		};
		// A right stick axis with a control on either of its directions (the game's layout,
		// the Controls page) is that control's alone: it is not also the second stick, the
		// triggers, the turn or the mouse (ps5_usbinput.cpp), so a push does one thing.
		const u32 bound = boundStickDirections(input_mapper.get());
		if (maple_port() == 0)
			player1Sticks = bound;
		const bool xBound = (bound & RightStickX) != 0;
		const bool yBound = (bound & RightStickY) != 0;
		// The right stick, as the settings shape it (Settings > Controls): s.px and s.py.
		const float rightX = xBound ? 0.f : s.px, rightY = yBound ? 0.f : s.py;
		axes[2] = (int)std::lround(std::clamp(rightX, -1.f, 1.f) * 32767.f);
		axes[3] = (int)std::lround(std::clamp(rightY, -1.f, 1.f) * 32767.f);
		// The right stick, left and right, is the Dreamcast's L and R triggers, where the game
		// is asked to (a camera turned with the triggers): as far as the stick is pushed, so a
		// half push is a half press, and L2 and R2 still work (the further pressed counts). Not
		// while the right stick is the mouse, nor when its left or right has a control on it.
		const bool asTriggers = PadRightTriggers != 0 && ::settings.platform.isConsole() && !bind::current().mouse
				&& !xBound;
		if (asTriggers)
		{
			// A push held when the menu closed is the game's once let go, as L2 and R2 are.
			const float toLeft = (sticksGate.held & (1u << RightPushedLeft)) != 0 ? 0.f : -rightX;
			const float toRight = (sticksGate.held & (1u << RightPushedRight)) != 0 ? 0.f : rightX;
			const int left = (int)std::lround(std::clamp(toLeft, 0.f, 1.f) * 65535.f) - 32768;
			const int right = (int)std::lround(std::clamp(toRight, 0.f, 1.f) * 65535.f) - 32768;
			axes[4] = std::max(axes[4], left);
			axes[5] = std::max(axes[5], right);
			axes[2] = 0;	// and not a second stick as well
		}
		// The right stick turns as the left one does, where the game is asked to.
		else if (PadRightTurns != 0 && ::settings.platform.isConsole() && !xBound)
			axes[0] = std::clamp(axes[0] + (int)std::lround(rightX * 32767.f), -32768, 32767);
		for (u32 i = 0; i < 6; i++)
			if (axes[i] != lastAxes[i])
			{
				lastAxes[i] = axes[i];
				gamepad_axis_input(i, axes[i]);
				if (arms != armsBefore)
					return;
			}
	}

	// What the release gate holds back of every button and of the sticks' directions
	// (stickBits), for the mouse and the keyboard (player1InputGated).
	u32 buttonsHeldBack() const { return aside.held; }
	u32 sticksHeldBack() const { return sticksGate.held; }

	// The sticks' directions pushed past half way, bits as StickLeftUp to StickRightRight, and
	// the right stick pushed left or right at all (for it as the triggers).
	enum { RightPushedLeft = StickDirections, RightPushedRight };
	static u32 stickBits(const State& s)
	{
		u32 b = 0;
		const float t = 0.5f;
		if (s.ly < -t) b |= 1u << StickLeftUp;
		if (s.ly > t) b |= 1u << StickLeftDown;
		if (s.lx < -t) b |= 1u << StickLeftLeft;
		if (s.lx > t) b |= 1u << StickLeftRight;
		if (s.py < -t) b |= 1u << StickRightUp;
		if (s.py > t) b |= 1u << StickRightDown;
		if (s.px < -t) b |= 1u << StickRightLeft;
		if (s.px > t) b |= 1u << StickRightRight;
		if (s.px < 0.f) b |= 1u << RightPushedLeft;
		if (s.px > 0.f) b |= 1u << RightPushedRight;
		return b;
	}

	void releaseAll()
	{
		State none;
		PadData raw{};
		raw.lx = raw.ly = raw.rx = raw.ry = 128;
		feed(none, raw);
	}

	// The menu closed over the game: the buttons held now are let go in the
	// game at once (before it runs again), and kept from it until each is let
	// go on the pad. The last poll fed again, with no new press in it.
	void gateHeld()
	{
		arms++;
		gate.arm();
		aside.arm();
		sticksGate.arm();
		State s = lastState;
		s.pressed = 0;
		feed(s, lastRaw);
	}

	// The pad's turn since the previous poll, for the gun and the mouse
	// (State::turnX and turnY). Turning to the left is a positive turn about
	// the pad's upward axis, tilting its top toward the player one about its
	// rightward axis. Under 0.02 radians a second (about a degree a second) the sensor
	// is taken as still, so a pad put down or held still does not creep; from
	// there to 0.06 the turn fades in, so a slow turn starts smoothly. Then
	// the 1 euro filter, as Motion aiming smoothing asks.
	void motion(const PadData& raw, State& s)
	{
		float dt = 0.f;
		if (motionAt != 0 && raw.timestamp > motionAt)
			dt = std::min((float)((double)(raw.timestamp - motionAt) / 1e6), 0.05f);
		motionAt = raw.timestamp;
		s.turnX = s.turnY = 0.f;
		if (dt <= 0.f)
			return;
		const float sideways = (MotionAimDirection & 1) != 0 ? 1.f : -1.f;
		const float upward = (MotionAimDirection & 2) != 0 ? 1.f : -1.f;
		float vx = sideways * raw.angularVelocity[1];
		float vy = upward * raw.angularVelocity[0];
		if (!std::isfinite(vx) || !std::isfinite(vy))
			vx = vy = 0.f;
		constexpr float Still = 0.02f, Moving = 0.06f;
		const float rate = std::hypot(vx, vy);
		const float kept = rate <= Still ? 0.f : rate >= Moving ? 1.f : (rate - Still) / (Moving - Still);
		turnedX += vx * kept * dt;
		turnedY += vy * kept * dt;
		// The cutoff when still (Hz) and how much it rises for each radian a second.
		// Low still takes the shake out of a held pad; High is for a shaky hand.
		static const float minCutoff[4] = { 0.f, 2.f, 1.f, 0.5f };
		static const float beta[4] = { 0.f, 10.f, 6.f, 3.f };
		const int level = std::clamp((int)MotionAimSmoothing, 0, 3);
		float x = turnedX, y = turnedY;
		if (level > 0)
			filter.apply(x, y, dt, minCutoff[level], beta[level]);
		else
			filter.reset();
		s.turnX = x;
		s.turnY = y;
		// What is handed on is gone: both places start from it next time.
		turnedX -= x;
		turnedY -= y;
		filter.shift(x, y);
	}

	// Motion starts again from here: no turn left to hand on.
	void recentreMotion()
	{
		turnedX = turnedY = 0.f;
		filter.reset();
	}

	// A light-gun game's gun follows the touch pad or the pad's motion, when
	// that is chosen (the left stick moves it otherwise, which is Flycast's
	// own). The gun's place is in the game's 640 x 480, as the stick gives it.
	//  - Touch pad: the pad is the screen; the gun stays where the finger left.
	//  - Motion: turning the pad left and right and tilting it up and down
	//    moves the gun, a screen's width for about 40 degrees at 100% speed.
	//    It starts in the middle, and a finger on the touch pad puts it back
	//    there.
	// The gun can leave the picture a little, which is how many of these
	// games reload; past that it stops, so turning back brings it in at once.
	void aim(const PadData& raw, const State& s)
	{
		const int port = maple_port();
		const bool gunGame = ::settings.input.lightgunGame
				|| (::settings.platform.isConsole() && port >= 0 && port < 4 && config::MapleMainDevices[port] == MDT_LightGun);
		if (LightGunAim == AimStick || port < 0 || port >= 4 || !gunGame || moveAiming(port)
				|| ps5::sinden::aims(port))
		{
			aiming = false;
			return;
		}
		if (!aiming)
		{
			aiming = true;
			aimX = 320;
			aimY = 240;
		}
		if (LightGunAim == AimTouch)
		{
			if (raw.touchCount > 0)
			{
				aimX = raw.touch[0].x * 639.f / std::max(1, touchWidth - 1);
				aimY = raw.touch[0].y * 479.f / std::max(1, touchHeight - 1);
			}
		}
		else
		{
			if (raw.touchCount > 0)
			{
				aimX = 320;
				aimY = 240;
				recentreMotion();
			}
			else
			{
				// 917 pixels a radian at 100%: 640 for 40 degrees.
				const float perRadian = 917.f * std::clamp((int)MotionAimSpeed, 20, 300) / 100.f;
				aimX += s.turnX * perRadian;
				aimY += s.turnY * perRadian;
			}
		}
		aimX = std::clamp(aimX, -24.f, 663.f);
		aimY = std::clamp(aimY, -18.f, 497.f);
		mo_x_abs[port] = (s32)std::lround(aimX);
		mo_y_abs[port] = (s32)std::lround(aimY);
	}

	// The light bar in the player's colour, as the console's own games show
	// who is who: blue, red, green, pink. Or the console's own again.
	void lightBar(bool players)
	{
		const int wanted = players ? maple_port() + 1 : 0;
		if (wanted == lightBarShown)
			return;
		lightBarShown = wanted;
		int rc;
		if (wanted >= 1 && wanted <= 4)
		{
			static const uint8_t colours[4][4] = { { 0, 0, 255, 0 }, { 255, 0, 0, 0 }, { 0, 255, 0, 0 }, { 255, 0, 255, 0 } };
			rc = scePadSetLightBar(handle, colours[wanted - 1]);
		}
		else
			rc = scePadResetLightBar(handle);
		if (rc != 0)
			ps5::diag::mark("pads: player %d's light bar: %x", maple_port() + 1, rc);
	}

	// The pad answers again after it was off or out of reach, on the same handle: what was set
	// once (vibration mode, motion sensor) is set again, and what was last sent is sent again.
	void reconnected()
	{
		if (!everConnected)
		{
			everConnected = true;	// the first time, addPad has just set it all
			return;
		}
		const int mode = scePadSetVibrationMode(handle, 2);
		ps5::diag::mark("pads: player %d is back, vibration mode %x", maple_port() + 1, mode);
		sensors();
		lightBarShown = -1;
		sentLarge = sentSmall = 0xff;
	}

	// The motion sensor on, and the touch pad's size.
	void sensors()
	{
		const int motion = scePadSetMotionSensorState(handle, true);
		alignas(8) uint8_t information[256] = {};
		const int rc = scePadGetControllerInformation(handle, information);
		uint16_t width = 0, height = 0;
		memcpy(&width, information + 4, 2);
		memcpy(&height, information + 6, 2);
		if (rc >= 0 && width > 1 && height > 1)
		{
			touchWidth = width;
			touchHeight = height;
		}
		ps5::diag::mark("pads: player %d: motion sensor %x, touch pad %d x %d (%x)", maple_port() + 1, motion, touchWidth,
				touchHeight, rc);
	}

	int32_t userId;
	int32_t handle;

protected:
	std::shared_ptr<InputMapping> getDefaultMapping() override {
		return std::make_shared<DualSenseMapping<false>>();
	}

private:
	static u64 now() {
		using namespace std::chrono;
		return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
	}
	// Each half of the stick scaled on its own, so that both rims reach the
	// end of the range: 0 is -32768 and 255 is 32767, which Flycast turns
	// into the 00h and FFh the controller spec asks for at the extremes.
	static int stick(uint8_t v) {
		const int d = (int)v - 128;
		return d < 0 ? d * 256 : d * 32767 / 127;
	}
	// A trigger let go reads exactly released: the spec asks for a value that
	// does not fluctuate at rest, and a worn trigger can rest a count or two in.
	static int trigger(uint8_t v) {
		if (v <= 2)
			v = 0;
		return (int)v * 65535 / 255 - 32768;
	}

	// Whether the left stick is also the d-pad, for the game that is loaded.
	// Automatic: in an arcade game that reads no analog stick. A light gun
	// game aims with the stick, and a game with a wheel or a flight stick
	// reads it as one.
	static bool stickIsDpad()
	{
		switch (StickAsDpad)
		{
		case StickDpadOn:
			return true;
		case StickDpadOff:
			return false;
		default:
			break;
		}
		// A Dreamcast twin stick has levers, not an analog stick: the left stick is the left lever.
		if (::settings.platform.isConsole() && config::MapleMainDevices[0] == MDT_TwinStick)
			return true;
		if (!::settings.platform.isArcade() || ::settings.input.lightgunGame)
			return false;
		const InputDescriptors *inputs = NaomiGameInputs;
		if (inputs == nullptr)
			return true;
		for (const AxisDescriptor& axis : inputs->axes)
			if (axis.name != nullptr && axis.type == Full && axis.axis <= 1)
				return false;
		return true;
	}

	// The d-pad directions the left stick is pushed in. A direction is held
	// from half way out and let go under three eighths, so a stick resting
	// near the edge of one does not flicker; at the rim that leaves each
	// diagonal 30 degrees and each of up, down, left and right 60.
	u32 stickDirections(uint8_t x, uint8_t y)
	{
		constexpr int In = 64, Out = 48;
		const auto axis = [this](int v, u32 negative, u32 positive) {
			if (v <= -In)
				stickHeld = (stickHeld & ~positive) | negative;
			else if (v >= In)
				stickHeld = (stickHeld & ~negative) | positive;
			else
			{
				if (v > -Out)
					stickHeld &= ~negative;
				if (v < Out)
					stickHeld &= ~positive;
			}
		};
		axis((int)x - 128, Left, Right);
		axis((int)y - 128, Up, Down);
		return stickHeld;
	}

	bool aiming = false;	// a light gun follows the touch pad or the motion sensor
	float aimX = 320, aimY = 240;
	uint64_t motionAt = 0;		// the motion sensor's last reading, in microseconds
	float turnedX = 0, turnedY = 0;	// the turn not handed on yet, in radians
	MotionFilter filter;
	int touchWidth = 1920, touchHeight = 1080;
	int lightBarShown = -1;	// 0 the console's own, 1 to 4 a player's colour
	bool everConnected = false;
	u32 stickHeld = 0;		// the d-pad directions the left stick holds
	u32 lastButtons = 0;
	u32 lastSticks = 0;		// the sticks' directions held, as buttons
	ReleaseGate gate;		// what was held when the menu closed (ps5_release_gate.h)
	ReleaseGate aside;		// the same, of every button, for what the mouse and keyboard have
	ReleaseGate sticksGate;	// the same, of the sticks' directions (stickBits)
	u32 arms = 0;			// how often the gate was armed, for a feed the menu closed within
	State lastState;		// the last poll, for gateHeld
	PadData lastRaw{ .lx = 128, .ly = 128, .rx = 128, .ry = 128 };
	int lastAxes[6] = { 0, 0, 0, 0, -32768, -32768 };
	float rumbleStart = 0.f;	// the pack's power when the effect started, 0 to 1
	float rumbleHz = 0.f;		// its vibration frequency
	u8 sentLarge = 0;
	u8 sentSmall = 0;
	// The menus' buzz (menuBuzz), over the vibration pack's.
	u64 buzzUntil = 0;
	u64 bothSticksAt = 0;	// both stick clicks held since, to start a speedrun; 0: not waited for
	u8 buzzLarge = 0;
	u8 buzzSmall = 0;
	float rumbleInclination = 0.f;
	u64 rumbleUntil = 0;
	u64 rumbleStarted = 0;
};

constexpr int MaxPads = 4;
std::array<std::shared_ptr<DualSenseGamepad>, MaxPads> pads;
std::array<State, MaxPads> states;
State noPad;
bool initialized;

float deadZone(float v)
{
	constexpr float dz = 0.12f;
	if (std::fabs(v) < dz)
		return 0.f;
	return (v - std::copysign(dz, v)) / (1.f - dz);
}

int32_t openPad(int32_t userId, int attempts)
{
	int32_t handle = -1;
	// The pad service can publish the device after the title starts.
	for (int attempt = 0; attempt < attempts && handle < 0; attempt++)
	{
		handle = scePadOpen(userId, 0, 0, nullptr);
		if (handle < 0)
			handle = scePadGetHandle(userId, 0, 0);
		if (handle < 0 && attempt + 1 < attempts)
			sceKernelUsleep(100000);
	}
	return handle;
}

// Which ports a pad is on, bit by bit: the emulator's thread reads it when it
// makes the emulated controllers (plugPorts).
std::atomic<u32> portsPresent;

const char *const portLetters[MaxPads] = { "A", "B", "C", "D" };

// A signed-in user: their pad's handle, and the port it has once the
// controller is on. A console often has users signed in whose controllers
// are off; they take no port.
struct Seat
{
	int32_t userId = -1;
	int32_t handle = -1;
	int port = -1;
};
std::array<Seat, MaxPads> seats;
// Each port's user, or -1: what userOfPort reads from the sound threads while hotplug() changes seats.
std::array<std::atomic<int32_t>, MaxPads> portUser = { -1, -1, -1, -1 };

// The pad of a user is a port's from now on.
void addPad(Seat& seat, int port)
{
	const int mode = scePadSetVibrationMode(seat.handle, 2);	// rumble, not haptics
	ps5::diag::mark("pads: player %d (port %s): user %d, handle %d, vibration mode %x", port + 1, portLetters[port],
			seat.userId, seat.handle, mode);
	seat.port = port;
	portUser[port] = seat.userId;
	pads[port] = std::make_shared<DualSenseGamepad>(port, seat.userId, seat.handle);
	pads[port]->sensors();
	GamepadDevice::Register(pads[port]);
	portsPresent |= 1u << port;
}

// A user signed out: nothing of theirs stays held, and the port is free.
void removeSeat(Seat& seat)
{
	if (seat.port >= 0)
	{
		auto& pad = pads[seat.port];
		ps5::diag::mark("pads: player %d (port %s) left: user %d signed out", seat.port + 1, portLetters[seat.port],
				seat.userId);
		pad->releaseAll();
		pad->stopRumble();
		GamepadDevice::Unregister(pad);
		pad.reset();
		states[seat.port] = State();
		portsPresent &= ~(1u << seat.port);
		portUser[seat.port] = -1;
	}
	if (seat.handle >= 0)
		scePadClose(seat.handle);
	seat = Seat();
}

bool controllerIsOn(int32_t handle)
{
	PadData raw{};
	return scePadReadState(handle, &raw) >= 0 && raw.connected != 0;
}

// A pad joined on a port the running Dreamcast game has no controller in:
// the game's controllers are made again, as when they are changed in the
// settings, which the emulator has to stand still for. An arcade game reads
// every port as it is.
void plugIntoRunningGame(int port)
{
	if (!game_started || !::settings.platform.isConsole() || MapleDevices[port][5] != nullptr)
		return;
	if (ggpo::active())
	{
		ps5::diag::mark("pads: port %s stays as it is during netplay", portLetters[port]);
		return;
	}
	try {
		if (emu.running())
		{
			emu.stop();
			maple_ReconnectDevices();
			emu.start();
		}
		else
			maple_ReconnectDevices();
		ps5::diag::mark("pads: a controller was plugged into port %s of the running game", portLetters[port]);
	} catch (const std::exception& e) {
		ps5::diag::mark("pads: plugging into the running game failed: %s", e.what());
	}
}

} // namespace

void init()
{
	if (initialized)
		return;
	initialized = true;
	int rc = sceUserServiceInitialize(nullptr);
	INFO_LOG(INPUT, "PS5: sceUserServiceInitialize -> %x", rc);
	rc = scePadInit();
	INFO_LOG(INPUT, "PS5: scePadInit -> %x", rc);

	// Player 1 is the user who started the title: port A, whether or not the
	// controller answers yet, since the menus are theirs. The pad is waited
	// for. Everyone else is found by hotplug(), from the first frame on.
	int32_t initialUser = -1;
	sceUserServiceGetInitialUser(&initialUser);
	if (initialUser == -1)
	{
		int32_t users[4] = { -1, -1, -1, -1 };
		if (sceUserServiceGetLoginUserIdList(users) >= 0)
			initialUser = users[0];
	}
	if (initialUser == -1)
	{
		ps5::diag::mark("pads: no signed-in user was found");
		return;
	}
	const int32_t handle = openPad(initialUser, 10);
	if (handle < 0)
	{
		ps5::diag::mark("pads: no pad yet for user %d (%x)", initialUser, handle);
		return;
	}
	seats[0].userId = initialUser;
	seats[0].handle = handle;
	addPad(seats[0], 0);
}

void term()
{
	for (Seat& seat : seats)
	{
		if (seat.port >= 0)
		{
			pads[seat.port]->stopRumble();
			GamepadDevice::Unregister(pads[seat.port]);
			pads[seat.port].reset();
		}
		if (seat.handle >= 0)
			scePadClose(seat.handle);
		seat = Seat();
	}
	for (auto& user : portUser)
		user = -1;
	portsPresent = 0;
	stopMove();
	initialized = false;
}

void hotplug()
{
	// Not during netplay, whose own thread reads the pads: who plays is
	// settled when it starts.
	if (!initialized || ggpo::active())
		return;
	using clock = std::chrono::steady_clock;
	static clock::time_point next;
	const clock::time_point now = clock::now();
	if (now < next)
		return;
	next = now + std::chrono::seconds(1);

	int32_t users[4] = { -1, -1, -1, -1 };
	if (sceUserServiceGetLoginUserIdList(users) < 0)
		return;
	// Who signed out.
	for (Seat& seat : seats)
		if (seat.userId != -1 && std::find(std::begin(users), std::end(users), seat.userId) == std::end(users))
		{
			const int port = seat.port;
			removeSeat(seat);
			if (port >= 0)
				os_notify(("Player " + std::to_string(port + 1) + " left").c_str(), 3000, nullptr);
		}
	// Who signed in: a seat, and their pad's handle (asked for again each
	// second until the pad service gives it).
	for (const int32_t user : users)
	{
		if (user == -1)
			continue;
		Seat *seat = nullptr, *free = nullptr;
		for (Seat& candidate : seats)
		{
			if (candidate.userId == user)
				seat = &candidate;
			else if (candidate.userId == -1 && free == nullptr)
				free = &candidate;
		}
		if (seat == nullptr)
		{
			if (free == nullptr)
				continue;
			seat = free;
			seat->userId = user;
			ps5::diag::mark("pads: user %d is signed in", user);
		}
		if (seat->handle < 0)
			seat->handle = openPad(user, 1);
	}
	// Whose controller is on, and has no port yet: the lowest free one.
	for (Seat& seat : seats)
	{
		if (seat.handle < 0 || seat.port >= 0 || !controllerIsOn(seat.handle))
			continue;
		int port = -1;
		for (int candidate = MaxPads - 1; candidate >= 0; candidate--)
			if (!pads[candidate])
				port = candidate;
		if (port < 0)
			continue;
		addPad(seat, port);
		os_notify(("Player " + std::to_string(port + 1) + " joined").c_str(), 3000,
				(std::string("Controller port ") + portLetters[port]).c_str());
		if (port > 0)
			plugIntoRunningGame(port);
	}
}

// A game played with two levers (an arcade twin stick, or the Dreamcast's
// Twin Stick in port A) starts with a layout of its own made for it, the
// first time, when it has none yet. In both the left stick and the D-pad are
// the left lever and the right stick the right lever; L2 and L1 are the left
// lever's trigger and turbo button, R2 and R1 the right lever's.
// Arcade: those are the machine's buttons 1 and 2 (left) and 3 and 4 (right),
// the right stick's directions are buttons 5 to 8, and Triangle is button 9
// where the game has one.
// Dreamcast: the right stick is the second D-pad; the left lever's trigger
// and turbo are X and Y, the right lever's A and B (as Flycast's libretro
// Twin Stick has them), Triangle is D and OPTIONS is Start. The Twin Stick
// reports Z and C always released and has no analog triggers, so nothing
// else is of use to it.
// Afterwards the layout is the game's own, changed in the quick menu's
// Controls like any other. Done once the game is running, after Flycast has
// loaded the game's layout.
void twinStickLayout()
{
	static bool done;
	if (!game_started)
	{
		done = false;
		return;
	}
	if (done || gui_is_open())
		return;
	done = true;
	std::shared_ptr<GamepadDevice> pad;
	for (int i = 0; i < GamepadDevice::GetGamepadCount(); i++)
		if (auto p = GamepadDevice::GetGamepad(i); p && p->api_name() == "PS5" && p->maple_port() == 0)
			pad = p;
	if (!pad)
		return;
	const auto named = [](DreamcastKey key, const char *word) {
		const char *name = GetCurrentGameButtonName(key);
		return name != nullptr && strstr(name, word) != nullptr;
	};
	const bool arcadeTwin = ::settings.platform.isArcade() && named(DC_BTN_Y, "UP") && named(DC_BTN_Z, "DOWN")
			&& named(DC_DPAD2_LEFT, "LEFT") && named(DC_DPAD2_RIGHT, "RIGHT");
	const bool consoleTwin = ::settings.platform.isConsole() && config::MapleMainDevices[0] == MDT_TwinStick;
	if (!arcadeTwin && !consoleTwin)
		return;
	if (pad->isPerGameMapping())
	{
		// Up to v1.4.6 the arcade's button 9 was Flycast's "insert card" control: a layout
		// saved then has the player's button for it there.
		const std::shared_ptr<InputMapping> saved = pad->get_input_mapping();
		if (!arcadeTwin || saved == nullptr || GetCurrentGameButtonName(DC_BTN_9) == nullptr
				|| !saved->get_button_combos(0, DC_BTN_9).empty())
			return;
		const std::vector<InputMapping::ButtonCombo> combos = saved->get_button_combos(0, DC_BTN_INSERT_CARD);
		if (combos.empty())
			return;
		saved->clear_button(0, DC_BTN_INSERT_CARD);
		for (const InputMapping::ButtonCombo& combo : combos)
			saved->add_button(0, DC_BTN_9, combo);
		saved->set_dirty();
		pad->save_mapping();
		ps5::diag::mark("pads: this game's saved layout: its ninth button moved to the control Flycast has for it now");
		return;
	}
	pad->setPerGameMapping(true);
	const std::shared_ptr<InputMapping> mapping = pad->get_input_mapping();
	if (mapping == nullptr)
		return;
	auto bind = [&](DreamcastKey key, u32 code) { mapping->set_button(0, key, code); pad->clearAxisMapping(0, key); };
	if (arcadeTwin)
	{
		// The machine's buttons: 1 and 2 the left lever's trigger and turbo, 3 and 4 the
		// right's, 5 to 8 the right lever's up, down, left and right (core/hw/naomi).
		bind(DC_BTN_A, code(L2));
		bind(DC_BTN_B, code(L1));
		bind(DC_BTN_C, code(R2));
		bind(DC_BTN_X, code(R1));
		bind(DC_BTN_Y, StickCodeBase + StickRightUp);
		bind(DC_BTN_Z, StickCodeBase + StickRightDown);
		bind(DC_DPAD2_LEFT, StickCodeBase + StickRightLeft);
		bind(DC_DPAD2_RIGHT, StickCodeBase + StickRightRight);
		if (GetCurrentGameButtonName(DC_BTN_9) != nullptr)
			bind(DC_BTN_9, code(Triangle));
	}
	else
	{
		// The Dreamcast's Twin Stick: its right lever is the second D-pad.
		bind(DC_DPAD2_UP, StickCodeBase + StickRightUp);
		bind(DC_DPAD2_DOWN, StickCodeBase + StickRightDown);
		bind(DC_DPAD2_LEFT, StickCodeBase + StickRightLeft);
		bind(DC_DPAD2_RIGHT, StickCodeBase + StickRightRight);
		bind(DC_BTN_X, code(L2));		// left lever's trigger
		bind(DC_BTN_Y, code(L1));		// left lever's turbo
		bind(DC_BTN_A, code(R2));		// right lever's trigger
		bind(DC_BTN_B, code(R1));		// right lever's turbo
		bind(DC_BTN_D, code(Triangle));
	}
	mapping->set_dirty();
	pad->save_mapping();
	ps5::diag::mark("pads: a twin-stick layout of this game's own (%s): the right stick is the right lever",
			arcadeTwin ? "the arcade's levers" : "the Dreamcast's Twin Stick");
}

bool discPeripherals(u32& mask)
{
	mask = 0;
	if (!::settings.platform.isConsole() || ::settings.content.path.empty())
		return false;
	// Seven hex digits from offset 0x38 of IP.BIN: ctrl, dev, vga and wince in ip_meta.
	char field[8] = {};
	memcpy(field, (const char *)&currentDiscMeta() + offsetof(ip_meta_t, ctrl), 7);
	for (int i = 0; i < 7; i++)
	{
		const char c = field[i];
		int digit;
		if (c >= '0' && c <= '9')
			digit = c - '0';
		else if (c >= 'A' && c <= 'F')
			digit = c - 'A' + 10;
		else if (c >= 'a' && c <= 'f')
			digit = c - 'a' + 10;
		else
			return false;
		mask = (mask << 4) | (u32)digit;
	}
	return true;
}

namespace
{

// Peripherals "As the game says" (ps5_pad.h), before the USB keyboard and
// mouse are given their ports. present: the ports the players' pads have.
void plugFromDisc(u32 present)
{
	if (Peripherals != PeripheralsFromGame || !::settings.platform.isConsole())
		return;
	u32 mask;
	if (!discPeripherals(mask))
	{
		if (!::settings.content.path.empty())
			ps5::diag::mark("peripherals: as the game says, but its disc header has no peripherals field: as in the Settings");
		return;
	}
	std::string listed;
	static const std::pair<u32, const char *> names[] = {
		{ DiscVga, "VGA" }, { DiscVibration, "vibration pack" }, { DiscMicrophone, "microphone" },
		{ DiscMemoryCard, "memory card" }, { DiscGun, "light gun" }, { DiscKeyboard, "keyboard" }, { DiscMouse, "mouse" },
	};
	for (const auto& [bit, name] : names)
		if (mask & bit)
			listed += (listed.empty() ? "" : ", ") + std::string(name);
	std::string attached;
	auto said = [&](const std::string& what) { attached += (attached.empty() ? "" : "; ") + what; };

	// A light gun in port A, in place of a plain controller (a Twin Stick the
	// game's options chose stays).
	if ((mask & DiscGun) && config::MapleMainDevices[0] == MDT_SegaController)
	{
		config::MapleMainDevices[0].override(MDT_LightGun);
		said("a light gun in port A");
	}
	// A keyboard, then a mouse, in the first ports from B that no player has
	// (as the USB keyboard and mouse are given theirs). A port the settings
	// already give one keeps it.
	for (const auto& [bit, type, name] : { std::tuple<u32, MapleDeviceType, const char *>{ DiscKeyboard, MDT_Keyboard, "a keyboard" },
			std::tuple<u32, MapleDeviceType, const char *>{ DiscMouse, MDT_Mouse, "a mouse" } })
	{
		if ((mask & bit) == 0)
			continue;
		bool there = false;
		for (int port = 0; port < MaxPads; port++)
			there = there || config::MapleMainDevices[port] == type;
		if (there)
			continue;
		int free = -1;
		for (int port = 1; port < MaxPads && free < 0; port++)
			if ((present & (1u << port)) == 0 && config::MapleMainDevices[port] == MDT_None)
				free = port;
		if (free < 0)
		{
			said(std::string("no free port for ") + name);
			continue;
		}
		config::MapleMainDevices[free].override(type);
		said(std::string(name) + " in port " + portLetters[free]);
	}
	// The controller's second slot: the microphone for a game that takes
	// one, else the vibration pack for one that shakes, else a memory card.
	if (config::MapleMainDevices[0] == MDT_SegaController)
	{
		const MapleDeviceType slot2 = (mask & DiscMicrophone) ? MDT_Microphone
				: (mask & DiscVibration) ? MDT_PurupuruPack : MDT_SegaVMU;
		config::MapleExpansionDevices[0][1].override(slot2);
		said(std::string(slot2 == MDT_Microphone ? "a microphone" : slot2 == MDT_PurupuruPack ? "a vibration pack" : "a memory card")
				+ " in slot 2 of port A");
	}
	ps5::diag::mark("peripherals: as the game says; its disc lists %07X (%s): %s", (unsigned)mask,
			listed.empty() ? "none" : listed.c_str(), attached.empty() ? "nothing changed" : attached.c_str());
}

}

void plugPorts()
{
	u32 present = portsPresent;
	// Netplay's second player is port B's, on both consoles alike.
	if (config::GGPOEnable)
		present |= 1u << 1;
	for (int port = 1; port < MaxPads; port++)
	{
		if ((present & (1u << port)) == 0 || config::MapleMainDevices[port] != MDT_None)
			continue;
		// Not written to the settings: for as long as this game is loaded.
		config::MapleMainDevices[port].override(MDT_SegaController);
		if (config::MapleExpansionDevices[port][0] == MDT_None)
			config::MapleExpansionDevices[port][0].override(MDT_SegaVMU);
		if (config::MapleExpansionDevices[port][1] == MDT_None)
			config::MapleExpansionDevices[port][1].override(MDT_PurupuruPack);
		ps5::diag::mark("pads: port %s gets a controller, a memory card and a rumble pack for player %d",
				portLetters[port], port + 1);
	}
	// The controller with a second stick, where the game is asked to have it.
	if (PadType == PadTypeSecondStick && ::settings.platform.isConsole())
		for (int port = 0; port < MaxPads; port++)
			if ((present & (1u << port)) != 0 || port == 0)
				if (config::MapleMainDevices[port] == MDT_SegaController)
				{
					config::MapleMainDevices[port].override(MDT_SegaControllerXL);
					ps5::diag::mark("pads: port %s has the controller with a second stick", portLetters[port]);
				}
	// What the game's disc asks for, when the Settings say so.
	plugFromDisc(present | 1u);
	// A USB keyboard and mouse take the ports after the pads'.
	ps5::usb::plugPorts(present | 1u);
}

std::string portsText()
{
	std::string ports;
	int count = 0;
	for (int port = 0; port < MaxPads; port++)
		if (pads[port] && states[port].connected)
		{
			ports += (count == 0 ? "" : ", ") + std::string(portLetters[port]);
			count++;
		}
	if (count == 0)
		return "None";
	const size_t last = ports.rfind(", ");
	if (last != std::string::npos)
		ports.replace(last, 2, " and ");
	return std::to_string(count) + (count == 1 ? ": port " : ": ports ") + ports;
}

// The right stick for one pad: round the centre its dead zone, then the response curve, then
// smoothing over the frames, then each direction normal, inverted or off. Used by the second
// stick, by turning with it, and by the mouse.
void shapeRight(int pad, State& s)
{
	static float keptX[MaxPads], keptY[MaxPads];
	const float length = std::min(1.f, std::hypot(s.rx, s.ry));
	const float zone = std::clamp((int)PadMouseDeadZone, 0, 60) / 100.f;
	float pushed = length > zone ? (length - zone) / (1.f - zone) : 0.f;
	switch (PadMouseCurve)
	{
	case CurvePrecise:
		pushed *= pushed;
		break;
	case CurveAggressive:
		pushed = std::sqrt(pushed);
		break;
	case CurveS:
		pushed = pushed * pushed * (3.f - 2.f * pushed);
		break;
	default:
		break;
	}
	float x = length > 0.f ? s.rx / length * pushed : 0.f;
	float y = length > 0.f ? s.ry / length * pushed : 0.f;
	const float keep = std::clamp((int)PadSmoothing, 0, 90) / 100.f;
	x = keptX[pad] = keptX[pad] * keep + x * (1.f - keep);
	y = keptY[pad] = keptY[pad] * keep + y * (1.f - keep);
	if (std::fabs(x) < 0.002f) x = keptX[pad] = 0.f;
	if (std::fabs(y) < 0.002f) y = keptY[pad] = 0.f;
	s.px = PadAxisX == AxisOff ? 0.f : PadAxisX == AxisInverted ? -x : x;
	s.py = PadAxisY == AxisOff ? 0.f : PadAxisY == AxisInverted ? -y : y;
}

// ---- PlayStation Move and Navigation controllers, through Move Management
//
// Move Management (github.com/REXCRAFT88/Move-Management-PS5) is a payload of its own: it owns
// Bluetooth, the controllers' registration and their calibration, and sends each player's
// controllers to the console's loopback as UDP (its docs/PROTOCOL.md): player p's Move on port
// 9976 + p, a Navigation controller on 9980 + p. With Settings > Controls > PlayStation Move on,
// each player whose stream arrives gets a device of its own on that player's port, "PS Move P1"
// to "P4": the Move's buttons and T, and a Navigation controller's buttons and stick, each with
// codes of their own, so Controls remaps them like any controller. In a light-gun game the
// Move aims the gun by turning it, as the DualSense's Motion aiming does (the same filter and
// speed), or at the TV's own size when Move Management's screen calibration saved one
// (/data/move-studio/aim-player-N.ini: the angles to the screen's edges). Select puts the aim
// back in the middle. While a Move aims a port, the DualSense's motion aim there stands down.
// The stream's orientation is not a measured pose (identity, its docs say), so only the gyro is
// used. Move Management does not take rumble back yet: none is sent.

namespace
{
using move_management::Client;

// The kernel's clock, which the producer stamps its packets with: the title's own CLOCK_MONOTONIC
// (ps5_clock.c) can trail it by microseconds, and the client refuses a packet from the future.
uint64_t kernelMicros()
{
	timespec t{};
	__real_clock_gettime(CLOCK_MONOTONIC, &t);
	return (uint64_t)t.tv_sec * 1000000u + (uint64_t)t.tv_nsec / 1000u;
}

// The wire's button bits (Move Management's PROTOCOL.md).
enum : u32 {
	MvSelect = 0x1, MvL3 = 0x2, MvR3 = 0x4, MvStart = 0x8, MvUp = 0x10, MvRight = 0x20, MvDown = 0x40,
	MvLeft = 0x80, MvL2 = 0x100, MvR2 = 0x200, MvL1 = 0x400, MvR1 = 0x800, MvTriangle = 0x1000,
	MvCircle = 0x2000, MvCross = 0x4000, MvSquare = 0x8000, MvPS = 0x10000, MvMove = 0x20000,
};
// The device's codes: the Move's bits as they are (0 to 17), T as a button (18), the Navigation
// controller's bits from 32. Axes: the Navigation stick's X and Y, T, the Navigation's L2.
constexpr u32 MoveT = 18, NavBase = 32;
enum { MoveAxisNavX, MoveAxisNavY, MoveAxisT, MoveAxisNavL2 };

const struct { u32 bit; const char *name; } moveButtonNames[] = {
	{ MvCross, "Cross" }, { MvCircle, "Circle" }, { MvSquare, "Square" }, { MvTriangle, "Triangle" },
	{ MvMove, "Move" }, { MvStart, "START" }, { MvSelect, "SELECT" }, { MvPS, "PS" },
};
const struct { u32 bit; const char *name; } navButtonNames[] = {
	{ MvCross, "Nav Cross" }, { MvCircle, "Nav Circle" }, { MvL1, "Nav L1" }, { MvL2, "Nav L2" },
	{ MvL3, "Nav L3" }, { MvUp, "Nav Up" }, { MvDown, "Nav Down" }, { MvLeft, "Nav Left" }, { MvRight, "Nav Right" },
	{ MvPS, "Nav PS" },
};
const char *moveAxisNames[] = { "Nav Stick X", "Nav Stick Y", "T", "Nav L2" };

// The default layout. A light gun (and the console's controller): T fires (A), the Move button
// is B, Start is Start, Square and Triangle X and Y. The Navigation controller: its stick the
// analog stick, its D-pad the D-pad, L1 Z, L2 the left trigger. Arcade: T button 1, Move button
// 2, Square and Triangle buttons 3 and 4, a coin on the Navigation's L1. PS opens the quick menu.
// Cross, Circle and the Navigation's Cross and Circle are free for a layout of your own.
template<bool Arcade>
class MoveMapping : public InputMapping
{
public:
	MoveMapping()
	{
		name = Arcade ? "PS Move (arcade)" : "PS Move";
		auto bit = [](u32 b) { return (u32)__builtin_ctz(b); };
		set_button(DC_BTN_A, MoveT);
		set_button(DC_BTN_B, bit(MvMove));
		set_button(DC_BTN_START, bit(MvStart));
		set_button(EMU_BTN_MENU, bit(MvPS));
		set_button(DC_DPAD_UP, NavBase + bit(MvUp));
		set_button(DC_DPAD_DOWN, NavBase + bit(MvDown));
		set_button(DC_DPAD_LEFT, NavBase + bit(MvLeft));
		set_button(DC_DPAD_RIGHT, NavBase + bit(MvRight));
		if constexpr (Arcade)
		{
			set_button(DC_BTN_C, bit(MvSquare));
			set_button(DC_BTN_X, bit(MvTriangle));
			set_button(DC_BTN_D, NavBase + bit(MvL1));		// coin
		}
		else
		{
			set_button(DC_BTN_X, bit(MvSquare));
			set_button(DC_BTN_Y, bit(MvTriangle));
			set_button(DC_BTN_Z, NavBase + bit(MvL1));
		}
		set_axis(DC_AXIS_LEFT, MoveAxisNavX, false);
		set_axis(DC_AXIS_RIGHT, MoveAxisNavX, true);
		set_axis(DC_AXIS_UP, MoveAxisNavY, false);
		set_axis(DC_AXIS_DOWN, MoveAxisNavY, true);
		set_axis(DC_AXIS_LT, MoveAxisNavL2, true);
		addTrigger(MoveAxisT, false);
		addTrigger(MoveAxisNavL2, false);
		dirty = false;
	}
};

class MoveGamepad : public GamepadDevice
{
public:
	explicit MoveGamepad(int player) : GamepadDevice(player, "PS5 Move")
	{
		_name = "PS Move P" + std::to_string(player + 1);
		_unique_id = "ps5_move_" + std::to_string(player);
		hasAnalogStick = true;
		loadMapping();
	}

	const char *get_button_name(u32 code) override
	{
		if (code == MoveT)
			return "T";
		for (const auto& b : moveButtonNames)
			if ((u32)__builtin_ctz(b.bit) == code)
				return b.name;
		for (const auto& b : navButtonNames)
			if (NavBase + (u32)__builtin_ctz(b.bit) == code)
				return b.name;
		return nullptr;
	}
	const char *get_axis_name(u32 code) override {
		return code < std::size(moveAxisNames) ? moveAxisNames[code] : nullptr;
	}
	void resetMappingToDefault(bool arcade, bool gamepad) override
	{
		if (arcade)
			input_mapper = std::make_shared<MoveMapping<true>>();
		else
			input_mapper = std::make_shared<MoveMapping<false>>();
	}

	// What changed since the last packet, to Flycast. What was held when the menu closed is
	// kept from the game until let go (ps5_release_gate.h), as on the DualSense; a press that
	// closes the menu in here has the menu's watch feed this again, gated (gateHeld), so what
	// the game was given is kept as it is sent, and that feed then does this one's work.
	void buttons(u32 move, bool t, u32 nav)
	{
		rawMove = move;
		rawT = t;
		rawNav = nav;
		move = moveGate.pass(move);
		t = tGate.pass(t ? 1u : 0u) != 0;
		nav = navGate.pass(nav);
		const u32 armsBefore = arms;
		for (u32 i = 0; i < 18; i++)
			if (((move ^ lastMove) >> i) & 1)
			{
				lastMove ^= 1u << i;
				gamepad_btn_input(i, (move >> i) & 1);
				if (arms != armsBefore)
					return;
			}
		if (t != lastT)
		{
			lastT = t;
			gamepad_btn_input(MoveT, t);
			if (arms != armsBefore)
				return;
		}
		for (u32 i = 0; i < 18; i++)
			if (((nav ^ lastNav) >> i) & 1)
			{
				lastNav ^= 1u << i;
				gamepad_btn_input(NavBase + i, (nav >> i) & 1);
				if (arms != armsBefore)
					return;
			}
	}
	// The menu closed over the game (watchMenu): what is held now is let go in the game.
	void gateHeld()
	{
		arms++;
		moveGate.arm();
		tGate.arm();
		navGate.arm();
		buttons(rawMove, rawT, rawNav);
	}
	// T held since the menu closed: its axis is not the game's either.
	bool tHeldBack() const { return tGate.held != 0; }
	void axis(u32 code, int value)
	{
		if (code < lastAxes.size() && lastAxes[code] != value)
		{
			gamepad_axis_input(code, value);
			lastAxes[code] = value;
		}
	}
	void releaseAll()
	{
		buttons(0, false, 0);
		axis(MoveAxisNavX, 0);
		axis(MoveAxisNavY, 0);
		axis(MoveAxisT, -32768);
		axis(MoveAxisNavL2, -32768);
	}

protected:
	std::shared_ptr<InputMapping> getDefaultMapping() override {
		return std::make_shared<MoveMapping<false>>();
	}

private:
	u32 lastMove = 0, lastNav = 0;
	bool lastT = false;
	u32 rawMove = 0, rawNav = 0;	// the last packet's, for gateHeld
	bool rawT = false;
	ReleaseGate moveGate, tGate, navGate;
	u32 arms = 0;
	std::array<int, 4> lastAxes{ 0, 0, -32768, -32768 };
};

struct MoveSeat
{
	Client move, nav;
	bool opened = false;
	std::shared_ptr<MoveGamepad> device;
	uint64_t lastFresh = 0;		// kernelMicros() of the last fresh packet of either
	// Aiming.
	bool aiming = false;
	float aimX = 320, aimY = 240;
	uint64_t motionAt = 0;		// the last sample's time
	MotionFilter filter;
	float turnedX = 0, turnedY = 0;
	bool tHeld = false;
	bool selectHeld = false;
	float perRadianX = 0, perRadianY = 0;	// from the screen calibration, 0 without one
};
std::array<MoveSeat, 4> moveSeats;
bool moveOn = false;

// Move Management's saved screen for a player: the angles from the middle to the screen's edges.
void readScreen(MoveSeat& seat, int player)
{
	const std::string file = "/data/move-studio/aim-player-" + std::to_string(player + 1) + ".ini";
	const move_studio::ScreenProfile profile = move_studio::read_screen_profile(file.c_str());
	seat.perRadianX = profile.valid ? 320.f / profile.half_x : 0.f;
	seat.perRadianY = profile.valid ? 240.f / profile.half_y : 0.f;
	ps5::diag::mark("move: player %d's screen calibration %s", player + 1,
			profile.valid ? "read (the TV's own size)" : "not there: Motion aiming speed");
}

float f32At(const uint8_t *p)
{
	return move_management::detail::f32(p);
}

// The Move's turn since its last sample, aiming player's gun as the DualSense's Motion aiming
// does (the same still threshold, filter and settings).
void moveAim(MoveSeat& seat, int port, const uint8_t *pad)
{
	const bool gunGame = ::settings.input.lightgunGame
			|| (::settings.platform.isConsole() && config::MapleMainDevices[port] == MDT_LightGun);
	if (!gunGame)
	{
		seat.aiming = false;
		return;
	}
	const bool select = (move_management::detail::u32(pad) & MvSelect) != 0;
	if (!seat.aiming || (select && !seat.selectHeld))
	{
		seat.aiming = true;
		seat.aimX = 320;
		seat.aimY = 240;
		seat.turnedX = seat.turnedY = 0;
		seat.filter.reset();
	}
	seat.selectHeld = select;
	const uint64_t at = move_management::detail::u64(pad + 80);
	float dt = 0.f;
	if (seat.motionAt != 0 && at > seat.motionAt)
		dt = std::min((float)((double)(at - seat.motionAt) / 1e6), 0.05f);
	seat.motionAt = at;
	if (dt > 0.f)
	{
		const float sideways = (MotionAimDirection & 1) != 0 ? 1.f : -1.f;
		const float upward = (MotionAimDirection & 2) != 0 ? 1.f : -1.f;
		float vx = sideways * f32At(pad + 44);
		float vy = upward * f32At(pad + 40);
		if (!std::isfinite(vx) || !std::isfinite(vy))
			vx = vy = 0.f;
		constexpr float Still = 0.02f, Moving = 0.06f;
		const float rate = std::hypot(vx, vy);
		const float kept = rate <= Still ? 0.f : rate >= Moving ? 1.f : (rate - Still) / (Moving - Still);
		seat.turnedX += vx * kept * dt;
		seat.turnedY += vy * kept * dt;
		static const float minCutoff[4] = { 0.f, 2.f, 1.f, 0.5f };
		static const float beta[4] = { 0.f, 10.f, 6.f, 3.f };
		const int level = std::clamp((int)MotionAimSmoothing, 0, 3);
		float x = seat.turnedX, y = seat.turnedY;
		if (level > 0)
			seat.filter.apply(x, y, dt, minCutoff[level], beta[level]);
		else
			seat.filter.reset();
		seat.turnedX -= x;
		seat.turnedY -= y;
		seat.filter.shift(x, y);
		const float speed = 917.f * std::clamp((int)MotionAimSpeed, 20, 300) / 100.f;
		seat.aimX += x * (seat.perRadianX > 0 ? seat.perRadianX : speed);
		seat.aimY += y * (seat.perRadianY > 0 ? seat.perRadianY : speed);
	}
	seat.aimX = std::clamp(seat.aimX, -24.f, 663.f);
	seat.aimY = std::clamp(seat.aimY, -18.f, 497.f);
	mo_x_abs[port] = (s32)std::lround(seat.aimX);
	mo_y_abs[port] = (s32)std::lround(seat.aimY);
}

int stickAxis(uint8_t v)
{
	return std::clamp(((int)v - 128) * 256, -32768, 32767);
}

int triggerAxis(uint8_t v)
{
	return (int)std::lround(v / 255.f * 65535.f) - 32768;
}

void closeMove()
{
	for (MoveSeat& seat : moveSeats)
	{
		if (seat.device)
		{
			seat.device->releaseAll();
			GamepadDevice::Unregister(seat.device);
			seat.device.reset();
		}
		seat.move.close();
		seat.nav.close();
		seat.opened = false;
		seat.aiming = false;
	}
}

void pollMove()
{
	if (!PSMove)
	{
		if (moveOn)
		{
			closeMove();
			moveOn = false;
			ps5::diag::mark("move: off");
		}
		return;
	}
	const uint64_t now = kernelMicros();
	if (!moveOn)
	{
		moveOn = true;
		for (int p = 0; p < 4; p++)
		{
			MoveSeat& seat = moveSeats[p];
			const bool move = seat.move.open((uint16_t)(9976 + p));
			const bool nav = seat.nav.open((uint16_t)(9980 + p));
			seat.opened = move || nav;
			if (p == 0 || !move || !nav)
				ps5::diag::mark("move: player %d listens for Move Management on %s%s%s", p + 1,
						move ? "9976+" : "", nav ? "9980+" : "", seat.opened ? "" : "no port (another program has them?)");
		}
	}
	for (int p = 0; p < 4; p++)
	{
		MoveSeat& seat = moveSeats[p];
		if (!seat.opened)
			continue;
		seat.move.poll(now);
		seat.nav.poll(now);
		const bool move = seat.move.fresh(now), nav = seat.nav.fresh(now);
		if (move || nav)
		{
			seat.lastFresh = now;
			if (!seat.device)
			{
				seat.device = std::make_shared<MoveGamepad>(p);
				GamepadDevice::Register(seat.device);
				readScreen(seat, p);
				ps5::diag::mark("move: player %d's %s%s%s arrived", p + 1, move ? "Move" : "", move && nav ? " and " : "",
						nav ? "Navigation controller" : "");
			}
		}
		else if (seat.device && now - seat.lastFresh > 1000000)
		{
			// Gone for a second: nothing stays held, and the port is the DualSense's alone again.
			ps5::diag::mark("move: player %d's controllers went quiet", p + 1);
			seat.device->releaseAll();
			GamepadDevice::Unregister(seat.device);
			seat.device.reset();
			seat.aiming = false;
			seat.motionAt = 0;
			continue;
		}
		if (!seat.device)
			continue;
		const uint8_t *mp = seat.move.packet().pad, *np = seat.nav.packet().pad;
		const u32 moveButtons = move ? move_management::detail::u32(mp) : 0;
		const u32 navButtons = nav ? move_management::detail::u32(np) : 0;
		// T: its own button past half way (a little hysteresis), and its axis.
		const uint8_t t = move ? mp[8] : 0;
		seat.tHeld = seat.tHeld ? t > 96 : t > 160;
		seat.device->buttons(moveButtons, seat.tHeld, navButtons);
		seat.device->axis(MoveAxisT, seat.device->tHeldBack() ? -32768 : triggerAxis(t));
		seat.device->axis(MoveAxisNavX, nav ? stickAxis(np[4]) : 0);
		seat.device->axis(MoveAxisNavY, nav ? stickAxis(np[5]) : 0);
		seat.device->axis(MoveAxisNavL2, triggerAxis(nav ? np[8] : 0));
		if (move)
			moveAim(seat, p, mp);
		else
		{
			seat.aiming = false;
			seat.motionAt = 0;
		}
	}
}
void stopMove()
{
	closeMove();
	moveOn = false;
}

bool moveAiming(int port)
{
	return moveOn && port >= 0 && port < 4 && moveSeats[port].aiming;
}
} // namespace

void poll()
{
	ps5::usb::poll();
	for (int i = 0; i < MaxPads; i++)
	{
		auto& pad = pads[i];
		State& s = states[i];
		const u32 before = s.buttons;
		if (!pad)
		{
			s = State();
			continue;
		}
		PadData raw{};
		const int rc = scePadReadState(pad->handle, &raw);
		if (rc >= 0 && raw.connected != 0 && !s.connected)
			pad->reconnected();
		if (rc < 0 || raw.connected == 0 || (raw.buttons & Intercepted) != 0)
		{
			// Disconnected, or the system menu has the pad: nothing is held,
			// so no button sticks down.
			if (s.connected || s.buttons != 0)
				pad->releaseAll();
			s = State();
			s.connected = rc >= 0 && raw.connected != 0;
			s.released = before;
			continue;
		}
		s.connected = true;
		s.buttons = raw.buttons & ~Intercepted;
		s.pressed = s.buttons & ~before;
		s.released = before & ~s.buttons;
		s.lx = deadZone((raw.lx - 128) / 127.5f);
		s.ly = deadZone((raw.ly - 128) / 127.5f);
		s.rx = deadZone((raw.rx - 128) / 127.5f);
		s.ry = deadZone((raw.ry - 128) / 127.5f);
		shapeRight(i, s);
		s.l2 = raw.l2 / 255.f;
		s.r2 = raw.r2 / 255.f;
		pad->motion(raw, s);
		pad->feed(s, raw);
		pad->aim(raw, s);
		pad->lightBar(ps5::options().lightBar);
		pad->update_rumble();
	}
	// The first pad is also a mouse and a keyboard, when the game asks for it.
	ps5::usb::padInput(player1());
	twinStickLayout();
	// PlayStation Move controllers through Move Management (off unless turned on).
	pollMove();
	// The Sinden Lightgun's aim and buttons (ps5_sinden_aim.cpp): nothing while its setting is off.
	ps5::sinden::aimFrame();
	// The menu may have closed since the last poll. When the touch pad or OPTIONS closes it, that
	// is after this poll (EMU_BTN_MENU, mainui_rend_frame), and gui_open_settings calls this.
	watchMenu();
}

void watchMenu()
{
	static MenuWatch menu;
	if (!menu.closed(gui_is_open(), game_started))
		return;
	for (auto& pad : pads)
		if (pad)
			pad->gateHeld();
	for (MoveSeat& seat : moveSeats)
		if (seat.device)
			seat.device->gateHeld();
}

void menuBuzz(float strength, u32 durationMs)
{
	if (!ps5::options().menuVibration)
		return;
	for (int i = 0; i < MaxPads; i++)
		if (pads[i] && states[i].connected)
		{
			pads[i]->buzz(strength, durationMs);
			return;
		}
}

const State& player1()
{
	for (const auto& s : states)
		if (s.connected)
			return s;
	return noPad;
}

int connectedCount()
{
	int n = 0;
	for (const auto& s : states)
		n += s.connected;
	return n;
}


int userOfPort(int port)
{
	if (port >= 0 && port < MaxPads)
		if (const int32_t user = portUser[port]; user != -1)
			return user;
	for (const auto& user : portUser)
		if (const int32_t u = user; u != -1)
			return u;
	return -1;
}

}


// ---- what the buttons do when the pad is a mouse and a keyboard

// ---- the profiles: what the pad is in the Dreamcast's ports beside its controller
namespace ps5::pad::bind
{

namespace
{

// The player's own profiles, in the settings for every game: "m,a0,a1,...,a19".
config::Option<std::string, false> ownText[Own] = {
	{ "PadProfile1", "", "ps5" }, { "PadProfile2", "", "ps5" }, { "PadProfile3", "", "ps5" }, { "PadProfile4", "", "ps5" },
};

// The entries, in the order the bindings page lists them.
struct InputInfo
{
	const char *name;
	uint32_t button;
};
const InputInfo inputs[Inputs] = {
	{ "Cross", Cross }, { "Circle", Circle }, { "Square", Square }, { "Triangle", Triangle },
	{ "L1", L1 }, { "R1", R1 }, { "L2", 0 }, { "R2", 0 }, { "L3", L3 }, { "R3", R3 },
	{ "OPTIONS", ps5::pad::Options }, { "Touch pad", TouchPad },
	{ "D-pad up", Up }, { "D-pad right", Right }, { "D-pad down", Down }, { "D-pad left", Left },
	{ "Left stick up", 0 }, { "Left stick down", 0 }, { "Left stick left", 0 }, { "Left stick right", 0 },
};
enum { InCross = 0, InCircle, InSquare, InTriangle, InL1, InR1, InL2, InR2, InL3, InR3, InOptions, InTouch,
	InUp, InRight, InDown, InLeft, InStickUp, InStickDown, InStickLeft, InStickRight };

const char *const names[Profiles] = {
	"Controller", "Controller and mouse", "Mouse and keyboard, WASD", "Mouse and keyboard, arrows",
	"Custom 1", "Custom 2", "Custom 3", "Custom 4",
};

int key(int usage)
{
	return Key + usage;
}

Profile builtIn(int index)
{
	Profile p;
	if (index <= 0)
		return p;
	p.mouse = true;
	if (index == 1)
		return p;
	// USB usage codes: A 04, D 07, E 08, S 16, W 1a, R 15, C 06, 1 to 4 1e to 21, Escape 29,
	// Space 2c, right, left, down, up arrows 4f to 52, Control e0, Shift e1, Alt e2.
	const bool wasd = index == 2;
	p.action[InR2] = MouseLeft;
	p.action[InL2] = MouseRight;
	p.action[InR3] = MouseMiddle;
	p.action[InR1] = WheelUp;				// the next weapon
	p.action[InL1] = WheelDown;				// the one before
	p.action[InStickUp] = key(wasd ? 0x1a : 0x52);
	p.action[InStickDown] = key(wasd ? 0x16 : 0x51);
	p.action[InStickLeft] = key(wasd ? 0x04 : 0x50);
	p.action[InStickRight] = key(wasd ? 0x07 : 0x4f);
	p.action[InCross] = key(0x2c);							// Space: jump
	p.action[InCircle] = key(wasd ? 0x06 : 0xe0);			// C (Control): crouch
	p.action[InSquare] = key(wasd ? 0x08 : 0xe2);			// E (Alt): use
	p.action[InTriangle] = key(0x15);						// R: reload
	p.action[InL3] = key(0xe1);								// Shift: walk
	p.action[InOptions] = key(0x29);						// Escape
	p.action[InUp] = key(0x1e);								// 1 to 4: the weapons
	p.action[InRight] = key(0x1f);
	p.action[InDown] = key(0x20);
	p.action[InLeft] = key(0x21);
	return p;
}

bool parse(const std::string& text, Profile& out)
{
	Profile p;
	size_t at = 0;
	for (int i = -1; i < Inputs; i++)
	{
		if (at >= text.size())
			return false;
		char *end = nullptr;
		const long v = strtol(text.c_str() + at, &end, 10);
		if (end == text.c_str() + at || v < 0 || v > Key + 255)
			return false;
		if (i < 0)
			p.mouse = v != 0;
		else
			p.action[i] = (int)v;
		at = end - text.c_str();
		if (at < text.size() && text[at] == ',')
			at++;
	}
	out = p;
	return true;
}

std::string unparse(const Profile& p)
{
	std::string text = p.mouse ? "1" : "0";
	for (int i = 0; i < Inputs; i++)
		text += "," + std::to_string(p.action[i]);
	return text;
}

std::vector<KeyName> makeKeys()
{
	std::vector<KeyName> k;
	static const char *const letters[] = { "A", "B", "C", "D", "E", "F", "G", "H", "I", "J", "K", "L", "M",
			"N", "O", "P", "Q", "R", "S", "T", "U", "V", "W", "X", "Y", "Z" };
	for (int i = 0; i < 26; i++)
		k.push_back({ letters[i], 0x04 + i });
	static const char *const digits[] = { "1", "2", "3", "4", "5", "6", "7", "8", "9", "0" };
	for (int i = 0; i < 10; i++)
		k.push_back({ digits[i], 0x1e + i });
	k.push_back({ "Space", 0x2c });
	k.push_back({ "Enter", 0x28 });
	k.push_back({ "Escape", 0x29 });
	k.push_back({ "Tab", 0x2b });
	k.push_back({ "Backspace", 0x2a });
	k.push_back({ "Up arrow", 0x52 });
	k.push_back({ "Down arrow", 0x51 });
	k.push_back({ "Left arrow", 0x50 });
	k.push_back({ "Right arrow", 0x4f });
	k.push_back({ "Left Control", 0xe0 });
	k.push_back({ "Left Shift", 0xe1 });
	k.push_back({ "Left Alt", 0xe2 });
	k.push_back({ "Right Control", 0xe4 });
	k.push_back({ "Right Shift", 0xe5 });
	k.push_back({ "Right Alt", 0xe6 });
	static const char *const fn[] = { "F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "F11", "F12" };
	for (int i = 0; i < 12; i++)
		k.push_back({ fn[i], 0x3a + i });
	k.push_back({ "Insert", 0x49 });
	k.push_back({ "Delete", 0x4c });
	k.push_back({ "Home", 0x4a });
	k.push_back({ "End", 0x4d });
	k.push_back({ "Page up", 0x4b });
	k.push_back({ "Page down", 0x4e });
	k.push_back({ "Caps Lock", 0x39 });
	k.push_back({ "Minus -", 0x2d });
	k.push_back({ "Equals =", 0x2e });
	k.push_back({ "Left bracket [", 0x2f });
	k.push_back({ "Right bracket ]", 0x30 });
	k.push_back({ "Backslash", 0x31 });
	k.push_back({ "Semicolon ;", 0x33 });
	k.push_back({ "Apostrophe '", 0x34 });
	k.push_back({ "Grave `", 0x35 });
	k.push_back({ "Comma ,", 0x36 });
	k.push_back({ "Period .", 0x37 });
	k.push_back({ "Slash /", 0x38 });
	return k;
}

} // namespace

const char *profileName(int index)
{
	return index >= 0 && index < Profiles ? names[index] : "";
}

bool profileIsOwn(int index)
{
	return index >= BuiltIn && index < Profiles;
}

Profile profile(int index)
{
	if (!profileIsOwn(index))
		return builtIn(std::clamp(index, 0, BuiltIn - 1));
	Profile p;
	if (parse(ownText[index - BuiltIn].get(), p))
		return p;
	return Profile{};
}

void setProfile(int index, const Profile& p)
{
	if (profileIsOwn(index))
		ownText[index - BuiltIn].set(unparse(p));
}

int chosen()
{
	return std::clamp((int)PadProfile, 0, Profiles - 1);
}

Profile current()
{
	return profile(chosen());
}

bool wantsMouse(const Profile& p)
{
	if (p.mouse)
		return true;
	for (int a : p.action)
		if (a >= MouseLeft && a <= WheelDown)
			return true;
	return false;
}

bool wantsKeyboard(const Profile& p)
{
	for (int a : p.action)
		if (a >= Key)
			return true;
	return false;
}

const char *inputName(int input)
{
	return input >= 0 && input < Inputs ? inputs[input].name : "";
}

uint32_t inputButton(int input)
{
	return input >= 0 && input < Inputs ? inputs[input].button : 0;
}

bool inputHeld(int input, const State& s)
{
	switch (input)
	{
	case InL2: return s.l2 > 0.5f;
	case InR2: return s.r2 > 0.5f;
	case InStickUp: return s.ly < -0.5f;
	case InStickDown: return s.ly > 0.5f;
	case InStickLeft: return s.lx < -0.5f;
	case InStickRight: return s.lx > 0.5f;
	default: return input >= 0 && input < Inputs && (s.buttons & inputs[input].button) != 0;
	}
}

bool inputHeldBack(int input)
{
	for (int i = 0; i < MaxPads; i++)
	{
		if (!states[i].connected)
			continue;
		if (!pads[i])
			return false;
		const u32 sticks = pads[i]->sticksHeldBack();
		switch (input)
		{
		case InL2: return (pads[i]->buttonsHeldBack() & L2) != 0;
		case InR2: return (pads[i]->buttonsHeldBack() & R2) != 0;
		case InStickUp: return (sticks & (1u << StickLeftUp)) != 0;
		case InStickDown: return (sticks & (1u << StickLeftDown)) != 0;
		case InStickLeft: return (sticks & (1u << StickLeftLeft)) != 0;
		case InStickRight: return (sticks & (1u << StickLeftRight)) != 0;
		default: return (pads[i]->buttonsHeldBack() & inputButton(input)) != 0;
		}
	}
	return false;
}

const std::vector<KeyName>& keys()
{
	static const std::vector<KeyName> k = makeKeys();
	return k;
}

std::string actionName(int action)
{
	switch (action)
	{
	case Controller: return "Controller";
	case Blocked: return "Nothing";
	case MouseLeft: return "Mouse left button";
	case MouseRight: return "Mouse right button";
	case MouseMiddle: return "Mouse middle button";
	case WheelUp: return "Mouse wheel up";
	case WheelDown: return "Mouse wheel down";
	}
	if (action >= Key)
		for (const KeyName& k : keys())
			if (k.code == action - Key)
				return std::string("Key ") + k.name;
	return "Controller";
}

}

namespace ps5::pad
{

const char *stickDirectionName(int direction)
{
	static const char *const names[StickDirections] = {
		"Left stick up", "Left stick down", "Left stick left", "Left stick right",
		"Right stick up", "Right stick down", "Right stick left", "Right stick right",
	};
	return direction >= 0 && direction < StickDirections ? names[direction] : "";
}

u32 boundStickDirections(const InputMapping *mapping)
{
	u32 bound = 0;
	if (mapping == nullptr)
		return bound;
	for (int d = 0; d < StickDirections; d++)
	{
		const InputMapping::InputSet input{ InputMapping::InputDef::from_button(StickCodeBase + (u32)d) };
		if (mapping->get_button_id(0, input) != EMU_BTN_NONE)
			bound |= 1u << d;
	}
	return bound;
}

u32 player1BoundSticks()
{
	return player1Sticks;
}

int stickDirectionHeld(const State& s, float threshold)
{
	const float v[StickDirections] = { -s.ly, s.ly, -s.lx, s.lx, -s.py, s.py, -s.px, s.px };
	int best = -1;
	float most = threshold;
	for (int i = 0; i < StickDirections; i++)
		if (v[i] > most)
		{
			most = v[i];
			best = i;
		}
	return best;
}

}
