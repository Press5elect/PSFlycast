/*
	PSFlyCast - the press that closes the menu does not reach the game.

	Copyright 2026 Press5elect and the PSFlyCast contributors
	SPDX-License-Identifier: GPL-2.0-or-later

	After OGBox's ReleaseGate (OGBox by Press5elect, console-confirmed there)
	and PSSwanStation's gatedPad. The pads feed Flycast while the menu is open,
	so a button held when it closes (the Cross on Resume, the touch pad or
	OPTIONS that closed it) would be held in the game. When the menu closes over
	a game, each button held is kept from the game until it is let go; pressed
	again, it reaches the game as usual. No dependencies, so the PC test
	(shell/ps5/tests/menu-release) compiles it as it is.
*/
#pragma once
#include <cstdint>

namespace ps5::pad
{

struct ReleaseGate
{
	uint32_t held = 0;	// the buttons kept from the game, until each is let go

	// The menu closed: everything held now is kept back.
	void arm() { held = ~0u; }
	// What the game is given of the buttons held now.
	uint32_t pass(uint32_t buttons)
	{
		held &= buttons;
		return buttons & ~held;
	}
};

// Sees the menu close over a game, from one look to the next.
struct MenuWatch
{
	bool wasOpen = false;

	// True once, at the first look after the menu closed with a game running.
	bool closed(bool open, bool game)
	{
		const bool c = wasOpen && !open && game;
		wasOpen = open;
		return c;
	}
};

} // namespace ps5::pad
