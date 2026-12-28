// Loops in which a program only waits: the time until the next event is skipped, with the same result
#include "types.h"

#if FEAT_SHREC == DYNAREC_JIT && HOST_CPU == CPU_X64
#include "gtest/gtest.h"
#include "emulator.h"
#include "cfg/option.h"
#include "hw/mem/addrspace.h"
#include "hw/sh4/dyna/blockmanager.h"
#include "hw/sh4/dyna/idle.h"
#include "hw/sh4/dyna/waitloop.h"
#include "hw/sh4/sh4_if.h"
#include "hw/sh4/sh4_interrupts.h"
#include "hw/sh4/sh4_mem.h"
#include "hw/sh4/sh4_mmr.h"
#include "hw/sh4/sh4_sched.h"
#include "oslib/oslib.h"
#include <vector>

class WaitLoopTest : public ::testing::Test
{
protected:
	static constexpr u32 START_PC = 0x8C010000;
	static constexpr u32 VBR = 0x8C020000;
	static constexpr u32 FLAG = 0x8C030000;
	static constexpr u32 COUNTER = 0x8C030100;
	static constexpr int DURATION = 2'000'000;

	void SetUp() override
	{
		os_InstallFaultHandler();
		emu.init(DC_PLATFORM_DREAMCAST);
		config::DynarecEnabled.override(true);
		ctx = &p_sh4rcb->cntx;
		recompiler = emu.getSh4Executor();
		eventId = sh4_sched_register(0, event, this);
		stopId = sh4_sched_register(0, stop, this);
	}

	void TearDown() override
	{
		sh4_sched_unregister(eventId);
		sh4_sched_unregister(stopId);
		emu.term();
		os_UninstallFaultHandler();
	}

	static int event(int tag, int cycles, int jitter, void *arg)
	{
		WaitLoopTest& test = *(WaitLoopTest *)arg;
		if (test.raiseInterrupt)
			SetInterruptPend(sh4_TMU0_TUNI0);
		else
			addrspace::write32(FLAG, 1);
		return 0;
	}

	static int stop(int tag, int cycles, int jitter, void *arg)
	{
		((WaitLoopTest *)arg)->recompiler->Stop();
		return 0;
	}

	void write(u32 addr, const std::vector<u16>& program)
	{
		for (u16 op : program) {
			addrspace::write16(addr, op);
			addr += 2;
		}
	}

	// r1 = FLAG, r2 = COUNTER. The event happens after DURATION
	void run(const std::vector<u16>& program, int stopAfter = DURATION + 100'000)
	{
		write(START_PC, program);
		addrspace::write32(FLAG, 0);
		for (u32& r : ctx->r)
			r = 0;
		ctx->r[1] = FLAG;
		ctx->r[2] = COUNTER;
		ctx->r[3] = sr;
		ctx->r[4] = 0x400000F0;	// all interrupts masked
		ctx->sr.setFull(0x400000F0);
		UpdateSR();
		ctx->fpscr.full = 0x00040001;
		ctx->UpdateFPSCR(ctx);
		ctx->vbr = VBR;
		ctx->pc = START_PC;
		recompiler->ResetCache();
		skipped = waitloop::getSkippedCycles();
		sh4_sched_request(eventId, DURATION);
		sh4_sched_request(stopId, stopAfter);
		const u64 start = sh4_sched_now64();
		recompiler->Start();
		recompiler->Run();
		skipped = waitloop::getSkippedCycles() - skipped;
		elapsed = sh4_sched_now64() - start;
	}

	Sh4Context *ctx = nullptr;
	Sh4Executor *recompiler = nullptr;
	int eventId = -1;
	int stopId = -1;
	bool raiseInterrupt = false;
	u32 sr = 0x40000000;
	u64 skipped = 0;
	u64 elapsed = 0;
};

TEST_F(WaitLoopTest, memory)
{
	// loop: mov.l @r1,r0; tst r0,r0; bt loop; mov #7,r5; bra .; nop
	run({ 0x6012, 0x2008, 0x89FC, 0xE507, 0xAFFE, 0x0009 });
	EXPECT_EQ(7u, ctx->r[5]);
	EXPECT_GT(skipped, (u64)DURATION * 9 / 10);
	EXPECT_NEAR((double)elapsed, DURATION + 100'000, 10'000);
}

TEST_F(WaitLoopTest, notBeforeTheEvent)
{
	run({ 0x6012, 0x2008, 0x89FC, 0xE507, 0xAFFE, 0x0009 }, DURATION - 10'000);
	EXPECT_EQ(0u, ctx->r[5]);
	EXPECT_GT(skipped, (u64)DURATION * 9 / 10);
}

TEST_F(WaitLoopTest, counter)
{
	// loop: mov.l @r2,r6; add #1,r6; mov.l r6,@r2; tst r6,r6; mov #0,r6; mov.l @r1,r0; tst r0,r0; bt loop; mov #7,r5; bra .; nop
	addrspace::write32(COUNTER, 1);
	run({ 0x6622, 0x7601, 0x2262, 0x2668, 0xE600, 0x6012, 0x2008, 0x89F7, 0xE507, 0xAFFE, 0x0009 });
	EXPECT_EQ(7u, ctx->r[5]);
	EXPECT_GT(skipped, (u64)DURATION * 9 / 10);
	const RuntimeBlockInfoPtr block = bm_GetBlock(START_PC);
	ASSERT_NE(nullptr, block);
	EXPECT_NEAR(addrspace::read32(COUNTER), DURATION / block->guest_cycles, DURATION / block->guest_cycles / 100);
}

TEST_F(WaitLoopTest, counterWithLimit)
{
	// loop: mov.l @r2,r6; add #1,r6; mov.l r6,@r2; mov.w =20000,r7; cmp/ge r7,r6; mov #0,r6; bf loop; mov #7,r5; bra .; nop
	addrspace::write32(COUNTER, 1);
	run({ 0x6622, 0x7601, 0x2262, 0x9705, 0x3673, 0xE600, 0x8BF8, 0xE507, 0xAFFE, 0x0009, 20000 });
	EXPECT_EQ(7u, ctx->r[5]);
	EXPECT_EQ(20000u, addrspace::read32(COUNTER));
}

TEST_F(WaitLoopTest, timer)
{
	// Reads the timer: each round can be different
	// loop: mov.l @r2,r0; mov #0,r0; mov.l @r1,r0; tst r0,r0; bt loop; mov #7,r5; bra .; nop
	const std::vector<u16> program { 0xD204, 0x6022, 0xE000, 0x6012, 0x2008, 0x89FA, 0xE507, 0xAFFE, 0x0009, 0x0009, 0x000C, 0xFFD8 };
	run(program);
	EXPECT_EQ(7u, ctx->r[5]);
	// The last loop, bra ., is skipped
	EXPECT_LT(skipped, 150'000u);
}

TEST_F(WaitLoopTest, maskedInterrupt)
{
	// The interrupt comes while it's masked, and each round allows it for an instant
	// loop: ldc r3,sr; ldc r4,sr; tst r5,r5; bt loop; bra .; nop
	raiseInterrupt = true;
	addrspace::write16(0xFFD00004, 0xF000);	// IPRA: priority of TMU0
	SetInterruptMask(sh4_TMU0_TUNI0);
	// mov #7,r13; rte with interrupts masked
	write(VBR + 0x600, { 0xED07, 0xAFFE, 0x0009 });
	run({ 0x430E, 0x440E, 0x2558, 0x89FB, 0xAFFE, 0x0009 });
	EXPECT_EQ(7u, ctx->r[13]);
	EXPECT_GT(skipped, (u64)DURATION * 9 / 10);
	ResetInterruptPend(sh4_TMU0_TUNI0);
	ResetInterruptMask(sh4_TMU0_TUNI0);
}

TEST_F(WaitLoopTest, winceIdle)
{
	settings.content.windowsCE = true;
	const std::vector<u16> kernel { 0xD105, 0xD806, 0x410E, 0x6090, 0x2008, 0x8B03, 0x480B, 0x0009, 0xAFF6, 0x0009 };
	write(START_PC, kernel);
	RuntimeBlockInfo block;
	block.vaddr = START_PC + 12;
	block.addr = block.vaddr & 0x1fffffff;
	// mov.l =OEMIdle,r8 at START_PC + 2
	const u32 literal = ((START_PC + 2) & ~3) + 4 + 6 * 4;
	addrspace::write32(literal, VBR);
	write(VBR, { 0x000B, 0x0009 });
	EXPECT_TRUE(isWinCEIdle(&block));
	// OEMIdle that does something
	write(VBR, { 0xE001, 0x000B });
	EXPECT_FALSE(isWinCEIdle(&block));
	write(VBR, { 0x000B, 0x0009 });
	block.vaddr += 2;
	block.addr += 2;
	EXPECT_FALSE(isWinCEIdle(&block));
	block.vaddr -= 2;
	block.addr -= 2;
	settings.content.windowsCE = false;
	EXPECT_FALSE(isWinCEIdle(&block));
}
#endif
