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

TEST_F(InterruptTest, RteDelaySlotUsesTheRestoredBank)
{
	Sh4Executor *sh4 = Get_Sh4Interpreter();
	sh4->Init();
	addrspace::write16(0x8c010000, 0x002B);	// rte
	addrspace::write16(0x8c010002, 0xE055);	// mov #0x55,r0
	Sh4cntx.sr.setFull(0x60000000);			// MD, RB
	UpdateSR();
	Sh4cntx.r[0] = 1;						// bank 1
	Sh4cntx.r_bank[0] = 0;
	Sh4cntx.ssr = 0x40000000;				// MD
	Sh4cntx.spc = 0x8c020000;
	Sh4cntx.pc = 0x8c010000;
	sh4->Step();
	ASSERT_EQ(0x8c020000, Sh4cntx.pc);
	ASSERT_EQ(0x55u, Sh4cntx.r[0]);
	ASSERT_EQ(1u, Sh4cntx.r_bank[0]);
}

#if HOST_CPU == CPU_X64
TEST_F(InterruptTest, DenormalOperandsAreZero)
{
	volatile float denormal, scale = 1e30f;
	u32 bits = 0x00400000;
	memcpy((void *)&denormal, &bits, 4);
	Sh4cntx.fpscr.full = 0x00040001;
	Sh4Context::UpdateFPSCR(&Sh4cntx);
	float flushed = denormal * scale;
	Sh4cntx.fpscr.full = 0x00000001;
	Sh4Context::UpdateFPSCR(&Sh4cntx);
	float kept = denormal * scale;
	Sh4cntx.fpscr.full = 0x00040001;
	Sh4Context::UpdateFPSCR(&Sh4cntx);
	ASSERT_EQ(0.f, flushed);
	ASSERT_NE(0.f, kept);
}
#endif
