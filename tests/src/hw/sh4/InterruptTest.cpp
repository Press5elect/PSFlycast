#include "gtest/gtest.h"
#include "types.h"
#include "emulator.h"
#include "hw/mem/addrspace.h"
#include "hw/sh4/modules/modules.h"
#include "hw/sh4/sh4_core.h"
#include "hw/sh4/sh4_if.h"
#include "hw/sh4/sh4_interrupts.h"
#include "hw/sh4/sh4_mmr.h"

class InterruptTest : public ::testing::Test
{
protected:
	void SetUp() override
	{
		emu.init(DC_PLATFORM_DREAMCAST);
		Sh4cntx.sr.setFull(0x40000000);
		UpdateSR();
		for (InterruptID id : { sh4_TMU0_TUNI0, sh4_TMU1_TUNI1, sh4_TMU2_TUNI2 })
			InterruptMask(id, true);
	}
	void TearDown() override {
		emu.term();
	}

	Sh4ExceptionCode accept()
	{
		Sh4cntx.sr.setFull(0x40000000);
		UpdateSR();
		EXPECT_EQ(1, UpdateINTC());
		return (Sh4ExceptionCode)CCN_INTEVT;
	}
};

TEST_F(InterruptTest, SameLevelOrder)
{
	intc.write<u16>(INTC_IPRA_addr, 0x5550);
	InterruptPend(sh4_TMU2_TUNI2, true);
	InterruptPend(sh4_TMU0_TUNI0, true);
	InterruptPend(sh4_TMU1_TUNI1, true);
	ASSERT_EQ(Sh4Ex_TMU0, accept());
	InterruptPend(sh4_TMU0_TUNI0, false);
	ASSERT_EQ(Sh4Ex_TMU1, accept());
	InterruptPend(sh4_TMU1_TUNI1, false);
	ASSERT_EQ(Sh4Ex_TMU2, accept());
}

TEST_F(InterruptTest, LevelBeforeOrder)
{
	intc.write<u16>(INTC_IPRA_addr, 0x5670);
	InterruptPend(sh4_TMU0_TUNI0, true);
	InterruptPend(sh4_TMU2_TUNI2, true);
	ASSERT_EQ(Sh4Ex_TMU2, accept());
}
