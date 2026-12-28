#pragma once
#include "types.h"
#include "blockmanager.h"
#include "cfg/option.h"
#include "hw/sh4/sh4_core.h"
#include "hw/sh4/sh4_if.h"
#include "hw/sh4/sh4_interrupts.h"
#include "hw/sh4/sh4_mem.h"
#include "hw/sh4/sh4_sched.h"

/*
 * The idle loop of Windows CE. With no thread to run, its kernel calls OEMIdle, which is there to stop the
 * processor until the next interrupt, and looks for a thread again. The Dreamcast's OEMIdle is empty, so the
 * kernel goes round this loop until an interrupt comes: more than half of the recompiled code's time in many
 * games.
 *
 *		mov.l	=enabled, r1
 *		mov.l	=OEMIdle, r8
 *		ldc		r1, sr
 *		mov.b	@r9, r0			; something to do?
 *		tst		r0, r0
 *		bf		reschedule
 *		jsr		@r8				<- the block
 *		nop
 *		bra		reschedule
 *		nop
 */
static inline bool isWinCEIdle(const RuntimeBlockInfo *block)
{
	if (!settings.content.windowsCE || (block->vaddr >> 29) != 4 || !IsOnRam(block->addr)
			|| (block->addr & RAM_MASK) < 12 || (block->addr & RAM_MASK) + 8 > RAM_SIZE)
		return false;
	const u16 *op = (const u16 *)&mem_b[block->addr & RAM_MASK];
	if ((op[-6] & 0xff00) != 0xd100 || (op[-5] & 0xff00) != 0xd800 || op[-4] != 0x410e || op[-3] != 0x6090
			|| op[-2] != 0x2008 || (op[-1] & 0xff00) != 0x8b00 || op[0] != 0x480b || op[1] != 0x0009
			|| (op[2] & 0xf000) != 0xa000 || op[3] != 0x0009)
		return false;
	// OEMIdle, which has to be empty
	const u32 literal = ((block->addr - 10) & ~3) + 4 + (op[-5] & 0xff) * 4;
	if ((literal & RAM_MASK) + 4 > RAM_SIZE)
		return false;
	const u32 idle = *(const u32 *)&mem_b[literal & RAM_MASK];
	if ((idle >> 29) != 4 || !IsOnRam(idle) || (idle & 1) != 0 || (idle & RAM_MASK) + 4 > RAM_SIZE)
		return false;
	const u16 *code = (const u16 *)&mem_b[idle & RAM_MASK];
	return code[0] == 0x000b && code[1] == 0x0009;
}

/*
 * Nothing changes before the next scheduled event: go to the time slice it is in, and end this one.
 */
static inline void DYNACALL skipToNextEvent()
{
	if (isInterruptWaiting())
		return;
	const int next = Sh4cntx.sh4_sched_next;
	if (next >= SH4_TIMESLICE)
		Sh4cntx.sh4_sched_next = next % SH4_TIMESLICE;
	if (Sh4cntx.cycle_counter > 0)
		Sh4cntx.cycle_counter = 0;
}
