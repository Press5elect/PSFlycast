#include "gtest/gtest.h"
#include "types.h"
#include "emulator.h"
#include "hw/mem/addrspace.h"
#include "hw/sh4/modules/modules.h"
#include "hw/sh4/sh4_if.h"
#include "hw/sh4/sh4_interrupts.h"
#include "hw/sh4/sh4_mmr.h"

class DmacTest : public ::testing::Test
{
protected:
	void SetUp() override
	{
		emu.init(DC_PLATFORM_DREAMCAST);
		intc.write<u16>(INTC_IPRC_addr, 0x0f00);	// DMAC level 15
		Sh4cntx.sr.setFull(0x40000000);				// IMASK 0, BL 0
		SRdecode();
	}
	void TearDown() override {
		emu.term();
	}

	// auto request, 32 bits, increment both, IE, DE
	static constexpr u32 CHCR = 0x5435;

	void transfer()
	{
		addrspace::write32(0x8c001000, 0x12345678);
		dmac.write<u32>(DMAC_SAR1_addr, 0x0c001000);
		dmac.write<u32>(DMAC_DAR1_addr, 0x0c002000);
		dmac.write<u32>(DMAC_DMATCR1_addr, 1);
		dmac.write<u32>(DMAC_DMAOR_addr, 1);
		dmac.write<u32>(DMAC_CHCR1_addr, CHCR);
	}
};

TEST_F(DmacTest, InterruptIsClearedWithTE)
{
	ASSERT_EQ(0u, Sh4cntx.interrupt_pend);
	transfer();
	ASSERT_EQ(0x12345678u, addrspace::read32(0x8c002000));
	ASSERT_NE(0u, dmac.read<u32>(DMAC_CHCR1_addr) & 2);
	ASSERT_NE(0u, Sh4cntx.interrupt_pend);
	// disable the channel and clear TE
	dmac.write<u32>(DMAC_CHCR1_addr, 0);
	ASSERT_EQ(0u, Sh4cntx.interrupt_pend);
}

TEST_F(DmacTest, InterruptIsMaskedWithIE)
{
	transfer();
	ASSERT_NE(0u, Sh4cntx.interrupt_pend);
	dmac.write<u32>(DMAC_CHCR1_addr, (CHCR & ~4) | 2);
	ASSERT_EQ(0u, Sh4cntx.interrupt_pend);
	// TE is still set: the interrupt comes back
	dmac.write<u32>(DMAC_CHCR1_addr, CHCR | 2);
	ASSERT_NE(0u, Sh4cntx.interrupt_pend);
}

TEST_F(DmacTest, TECannotBeSet)
{
	dmac.write<u32>(DMAC_CHCR1_addr, 6);
	ASSERT_EQ(0u, dmac.read<u32>(DMAC_CHCR1_addr) & 2);
	ASSERT_EQ(0u, Sh4cntx.interrupt_pend);
}
