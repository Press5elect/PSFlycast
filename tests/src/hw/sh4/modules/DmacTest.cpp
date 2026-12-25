#include "gtest/gtest.h"
#include "types.h"
#include "emulator.h"
#include "hw/holly/sb.h"
#include "hw/mem/addrspace.h"
#include "hw/sh4/modules/dmac.h"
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

TEST_F(DmacTest, Ch2AddressesAfterATextureTransfer)
{
	SB_LMMODE0 = 0;
	dmac.write<u32>(DMAC_DMAOR_addr, 0x8201);
	dmac.write<u32>(DMAC_SAR2_addr, 0x8c001000);
	SB_C2DSTAT = 0x11002000;
	for (int i = 0; i < 2; i++)
	{
		addrspace::write32(0x8c001000 + i * 64, 0x1234 + i);
		addrspace::write32(0xa4002000 + i * 64, 0);
	}
	// The second transfer goes on from the first one
	for (int i = 0; i < 2; i++)
	{
		SB_C2DLEN = 64;
		DMAC_Ch2St();
		ASSERT_EQ(0x11002040u + i * 64, SB_C2DSTAT);
		ASSERT_EQ(0x8c001040u + i * 64, dmac.read<u32>(DMAC_SAR2_addr));
		ASSERT_EQ(0x1234u + i, addrspace::read32(0xa4002000 + i * 64));
	}
}
