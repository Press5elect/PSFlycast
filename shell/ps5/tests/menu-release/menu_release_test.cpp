// SPDX-FileCopyrightText: 2026 Press5elect
// SPDX-License-Identifier: GPL-2.0-or-later
// PSFlyCast - the release gate (ps5_release_gate.h) on a PC: the press that closes the menu over
// a game does not reach the game; a new press does. The pad is fed as ps5_pad.cpp's feed does:
// only the changes since the last poll go to the game (gamepad_btn_input), whether the menu is
// open or not, and the game keeps what it was given (Flycast's kcode).
#include "ps5_release_gate.h"

#include <cstdio>
#include <cstdint>
#include <vector>

namespace
{
enum : uint32_t { Cross = 0x4000, Circle = 0x2000, R2 = 0x200, TouchPad = 0x100000 };

struct Frame
{
	uint32_t buttons;	// held on the pad
	bool menuOpen;		// after this poll
};

// What the game holds after each frame the menu is closed, the menu's frames left out.
std::vector<uint32_t> run(const std::vector<Frame>& frames, bool gated)
{
	ps5::pad::ReleaseGate gate;
	ps5::pad::MenuWatch menu;
	uint32_t last = 0, game = 0;
	bool open = false;
	std::vector<uint32_t> seen;
	auto feed = [&](uint32_t buttons) {
		if (gated)
			buttons = gate.pass(buttons);
		const uint32_t changed = buttons ^ last;
		game = (game & ~changed) | (buttons & changed);
		last = buttons;
	};
	for (const Frame& f : frames)
	{
		// poll(): feed, then the menu acts on what was pressed (it may close).
		feed(f.buttons);
		open = f.menuOpen;
		// watchMenu(), before the game runs again.
		if (menu.closed(open, true) && gated)
		{
			gate.arm();
			feed(f.buttons);
		}
		if (!open)
			seen.push_back(game);
	}
	return seen;
}

int failures = 0;

// The menu closed from within the feed (ps5_pad.cpp): the touch pad's press reaches
// gamepad_btn_input, gui_open_settings resumes the game and starts it at once. With `fixed`, as
// the port does now: the menu's watch runs before that start and feeds the pad again, gated, and
// the outer feed keeps what the game was given bit by bit and stops once the gate was armed.
// Without it, as before: the watch ran only after the poll, and the feed set lastButtons after
// its loop. What the game holds when it starts and after each frame is recorded.
struct NestedClose
{
	explicit NestedClose(bool f) : fixed(f) {}
	bool fixed;
	ps5::pad::ReleaseGate gate;
	ps5::pad::MenuWatch menu;
	uint32_t last = 0, game = 0, arms = 0, state = 0;
	bool open = true;
	uint32_t atStart = ~0u;	// what the game held when it was started

	void watch()
	{
		if (menu.closed(open, true))
		{
			arms++;
			gate.arm();
			feed(state);
		}
	}
	void send(uint32_t bit, bool down)
	{
		game = down ? game | bit : game & ~bit;
		if (bit == TouchPad && down && open)
		{
			open = false;		// gui_resume_game
			if (fixed)
				watch();
			atStart = game;		// emu.start()
		}
	}
	void feed(uint32_t buttons)
	{
		state = buttons;
		buttons = gate.pass(buttons);
		const uint32_t armsBefore = arms;
		uint32_t changed = buttons ^ last;
		while (changed != 0)
		{
			const uint32_t bit = changed & -changed;
			changed &= ~bit;
			if (fixed)
				last ^= bit;
			send(bit, (buttons & bit) != 0);
			if (fixed && arms != armsBefore)
				return;
		}
		if (!fixed)
			last = buttons;
	}
	void poll(uint32_t buttons)
	{
		feed(buttons);
		watch();
	}
};

void expect(bool ok, const char *what)
{
	std::printf("menu-release: %s: %s\n", what, ok ? "passed" : "FAILED");
	if (!ok)
		failures++;
}

// How many separate presses of `bit` the game saw, and on how many frames it held it.
void count(const std::vector<uint32_t>& seen, uint32_t bit, int& presses, int& frames)
{
	presses = frames = 0;
	bool was = false;
	for (uint32_t g : seen)
	{
		const bool on = (g & bit) != 0;
		presses += on && !was;
		frames += on;
		was = on;
	}
}

void scenario(const char *name, const std::vector<Frame>& frames, uint32_t bit, int framesOfSecondPress)
{
	int presses, held;
	count(run(frames, false), bit, presses, held);
	std::printf("menu-release: %s, ungated: the game held it %d frames in %d presses\n", name, held, presses);
	char what[160];
	std::snprintf(what, sizeof(what), "%s: without the gate the closing press reaches the game", name);
	expect(held > framesOfSecondPress, what);
	count(run(frames, true), bit, presses, held);
	std::printf("menu-release: %s, gated: the game held it %d frames in %d presses\n", name, held, presses);
	std::snprintf(what, sizeof(what), "%s: with the gate only the new press reaches it", name);
	expect(presses == (framesOfSecondPress > 0 ? 1 : 0) && held == framesOfSecondPress, what);
}
} // namespace

int main()
{
	// Cross chooses Resume: the menu closes on its press; held 20 frames, let go, pressed again for 5.
	{
		std::vector<Frame> f;
		for (int i = 0; i < 10; i++) f.push_back({ 0, true });
		f.push_back({ Cross, false });
		for (int i = 0; i < 19; i++) f.push_back({ Cross, false });
		for (int i = 0; i < 10; i++) f.push_back({ 0, false });
		for (int i = 0; i < 5; i++) f.push_back({ Cross, false });
		for (int i = 0; i < 5; i++) f.push_back({ 0, false });
		scenario("Cross on Resume", f, Cross, 5);
	}
	// R2 held (a car's throttle) through the menu, the touch pad closing it: R2 waits for a new press.
	{
		std::vector<Frame> f;
		for (int i = 0; i < 10; i++) f.push_back({ R2, true });
		f.push_back({ R2 | TouchPad, false });
		for (int i = 0; i < 10; i++) f.push_back({ R2, false });
		for (int i = 0; i < 3; i++) f.push_back({ 0, false });
		for (int i = 0; i < 7; i++) f.push_back({ R2, false });
		scenario("R2 through the menu", f, R2, 7);
		scenario("the touch pad that closed it", f, TouchPad, 0);
	}
	// A button pressed after the menu closed is the game's at once.
	{
		std::vector<Frame> f;
		for (int i = 0; i < 5; i++) f.push_back({ 0, true });
		f.push_back({ 0, false });
		for (int i = 0; i < 4; i++) f.push_back({ Circle, false });
		int presses, held;
		count(run(f, true), Circle, presses, held);
		expect(presses == 1 && held == 4, "a press after the menu closed reaches the game");
	}
	// R2 held through the menu, the touch pad closing it with a button above it pressed in the
	// same poll (0x400000): nothing held reaches the game when it starts, and R2 waits for a new press.
	for (bool fixed : { false, true })
	{
		NestedClose n(fixed);
		constexpr uint32_t Above = 0x400000;
		for (int i = 0; i < 5; i++)
		{
			n.menu.closed(true, true);	// the menu is open
			n.poll(R2);
		}
		n.poll(R2 | TouchPad | Above);
		const uint32_t started = n.atStart;
		const uint32_t afterFirst = n.game;
		n.poll(R2);
		n.poll(0);
		n.poll(R2);
		const bool ok = started == 0 && afterFirst == 0 && n.game == R2;
		std::printf("menu-release: closed within the feed, %s: the game held %#x when started, %#x after\n",
				fixed ? "now" : "before", (unsigned)started, (unsigned)afterFirst);
		if (fixed)
			expect(ok, "closed within the feed: nothing held reaches the game, a new press does");
		else
			expect(!ok, "closed within the feed: without the watch there, the held buttons reach the game");
	}
	// Cross given to the keyboard's Enter (the pad as a keyboard, ps5_usbinput.cpp) chooses
	// Resume: the key is not the controller's, so the controller's gate never sees it; the pad's
	// second gate over every button (aside, asked through bind::inputHeldBack) keeps Enter up
	// until Cross is let go, and a new press is a key press.
	{
		ps5::pad::ReleaseGate aside;
		ps5::pad::MenuWatch menu;
		int keyPresses = 0, keyFrames = 0;
		bool key = false, open = true;
		auto frame = [&](uint32_t pad, bool menuOpen) {
			aside.pass(pad);	// feed
			const bool now = !open && (pad & Cross) != 0 && (aside.held & Cross) == 0;	// padInput
			keyPresses += now && !key;
			keyFrames += now;
			key = now;
			open = menuOpen;
			if (menu.closed(open, true))	// watchMenu
			{
				aside.arm();
				aside.pass(pad);
			}
		};
		for (int i = 0; i < 5; i++) frame(0, true);
		for (int i = 0; i < 10; i++) frame(Cross, i == 0);
		for (int i = 0; i < 3; i++) frame(0, false);
		for (int i = 0; i < 4; i++) frame(Cross, false);
		expect(keyPresses == 1 && keyFrames == 4, "a button the keyboard has: the closing press is not a key press");
	}
	if (failures != 0)
	{
		std::printf("menu-release: %d FAILED\n", failures);
		return 1;
	}
	std::printf("menu-release: every check passed\n");
	return 0;
}
