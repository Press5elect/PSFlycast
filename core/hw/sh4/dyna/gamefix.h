#pragma once
#include "types.h"
#include "cfg/option.h"
#include "hw/sh4/sh4_mem.h"
#include <cstring>

/*
 * Corrects the code of a game that has a fault of its own. Called with the physical address of each block
 * about to be compiled, before the page is write protected, so a page that Windows CE loads again is corrected
 * again. Nothing is changed unless all the instructions match.
 *
 * T41901N: the "skip the intro" button sends the name of the intro that is playing. The name isn't cleared when
 * the player leaves the level during its intro. The press that starts the next game is handled on the first
 * frame after loading, sends the old name, and the start-up script of the new level is removed before it has
 * run. That script tells the game it can draw, so the screen stays frozen. The game tests for a name twice: the
 * first test becomes "can the game draw yet?" (byte 17b4 of the object in r8), so an early press does nothing.
 */
static inline bool fixGameCode(u32 paddr)
{
	if (!settings.content.windowsCE || !IsOnRam(paddr) || settings.content.gameId != "T41901N")
		return false;
	static const u16 original[] = {
		0xe30d,		// mov #13, r3
		0x3b30,		// cmp/eq r3, r11
		0x8b07,		// bf end
		0xd028,		// mov.l =hasIntroName, r0
		0x400b,		// jsr @r0
		0x0009,		// nop
		0x8801,		// cmp/eq #1, r0
		0x8b02,		// bf end
		0xd025,		// mov.l =skipIntro, r0
		0x400b,		// jsr @r0
		0x0009,		// nop
	};
	static const u16 fixed[] = {
		0x008c,		// mov.b @(r0, r8), r0
		0x2008,		// tst r0, r0
		0x8903,		// bt end
		0x0009,		// nop
	};
	constexpr u32 CODE = 0xade;
	constexpr u32 LITERAL = 0xb88;
	const u32 canDraw = 0x17b4;

	u8 *page = GetMemPtr(paddr & ~0xfff, 0x1000);
	if (page == nullptr || memcmp(page + CODE, original, sizeof(original)) != 0)
		return false;
	memcpy(page + CODE + 8, fixed, sizeof(fixed));
	memcpy(page + LITERAL, &canDraw, sizeof(canDraw));
	return true;
}
