#include "gtest/gtest.h"
#include "types.h"
#include "emulator.h"
#include "hw/holly/holly_intc.h"
#include "hw/holly/sb.h"
#include "hw/pvr/pvr_regs.h"
#include "hw/pvr/pvr_mem.h"
#include "hw/pvr/spg.h"
#include "hw/sh4/sh4_if.h"
#include "hw/sh4/sh4_sched.h"

u32 pvr_ReadReg(u32 addr);
void pvr_WriteReg(u32 paddr, u32 data);

class SpgTest : public ::testing::Test
{
protected:
	void SetUp() override
	{
		emu.init(DC_PLATFORM_DREAMCAST);
		// VGA
		pvr_WriteReg(FB_R_CTRL_addr, 1 << 23);
		pvr_WriteReg(SPG_CONTROL_addr, 0x100);
		pvr_WriteReg(SPG_HBLANK_INT_addr, 0x03ff03ff);
		pvr_WriteReg(SPG_VBLANK_INT_addr, (40 << 16) | 520);
		pvr_WriteReg(SPG_VBLANK_addr, (40 << 16) | 520);
		pvr_WriteReg(SPG_LOAD_addr, (524 << 16) | 857);
		lineCycles = 200000000ull * 858 / 27000000;
		Sh4cntx.cycle_counter = SH4_TIMESLICE;
	}
	void TearDown() override {
		emu.term();
	}

	void run(int cycles)
	{
		while (cycles > 0)
		{
			int slice = std::min(cycles, SH4_TIMESLICE);
			Sh4cntx.sh4_sched_next -= slice;
			sh4_sched_tick(slice);
			cycles -= slice;
		}
	}
	u32 scanline() {
		return pvr_ReadReg(SPG_STATUS_addr) & 0x3ff;
	}
	static bool vblankIn() {
		return SB_ISTNRM & (1 << (holly_SCANINT1 & 0xff));
	}

	int lineCycles;
};

TEST_F(SpgTest, ScanlineIsUpdatedBetweenInterrupts)
{
	run(lineCycles / 2);
	ASSERT_EQ(0u, scanline());
	for (u32 line = 1; line < 525; line++)
	{
		run(lineCycles);
		ASSERT_EQ(line, scanline());
	}
	run(lineCycles);
	ASSERT_EQ(0u, scanline());
	// part of a time slice
	Sh4cntx.cycle_counter -= lineCycles / 2 + 100;
	ASSERT_EQ(1u, scanline());
}

TEST_F(SpgTest, VblankLineCanBeMoved)
{
	run(lineCycles * 100 + lineCycles / 2);
	ASSERT_FALSE(vblankIn());
	pvr_WriteReg(SPG_VBLANK_INT_addr, (40 << 16) | 110);
	ASSERT_EQ(100u, scanline());
	run(lineCycles * 9);
	ASSERT_FALSE(vblankIn());
	run(lineCycles);
	ASSERT_TRUE(vblankIn());
	ASSERT_EQ(110u, scanline());
}

TEST_F(SpgTest, RegisterWritesDontDelayTheRaster)
{
	run(lineCycles / 2);
	for (int i = 0; i < 100; i++)
	{
		run(lineCycles);
		pvr_WriteReg(SPG_HBLANK_INT_addr, 0x03ff0300 | (i & 1));
		ASSERT_EQ(i + 1, scanline());
	}
}
