/*
	Copyright 2023 flyinghead

	This file is part of Flycast.

    Flycast is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 2 of the License, or
    (at your option) any later version.

    Flycast is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with Flycast.  If not, see <https://www.gnu.org/licenses/>.
 */
#include "gtest/gtest.h"
#include "types.h"
#include "emulator.h"
#include "hw/sh4/dyna/blockmanager.h"
#include "hw/sh4/dyna/gamefix.h"
#include "hw/sh4/modules/mmu.h"
#include "hw/sh4/sh4_core.h"
#include "hw/sh4/sh4_mem.h"
#include "oslib/oslib.h"

class WinCEMmuTest : public ::testing::Test {
protected:
	void SetUp() override
	{
        emu.init(DC_PLATFORM_DREAMCAST);
        settings.content.windowsCE = true;
		CCN_MMUCR.AT = 1;
		mmu::mmuOn = true;
		mmu::reset();
	}

	void TearDown() override {
		emu.term();
	}
};

TEST_F(WinCEMmuTest, TestUntranslated)
{
	u32 pa;
	// P1
	MmuError err = mmu::translateData<MMU_TT_DREAD>(0x80000000, pa);
	ASSERT_EQ(MmuError::NONE, err);
	ASSERT_EQ(0x80000000u, pa);
	err = mmu::translateInstruction(0x80000002, pa);
	ASSERT_EQ(MmuError::NONE, err);
	ASSERT_EQ(0x80000002u, pa);

	// P2
	err = mmu::translateData<MMU_TT_DWRITE>(0xA0001234, pa);
	ASSERT_EQ(MmuError::NONE, err);
	ASSERT_EQ(0xA0001234u, pa);

	// P4
	err = mmu::translateData<MMU_TT_DREAD>(0xFF0000CC, pa);
	ASSERT_EQ(MmuError::NONE, err);
	ASSERT_EQ(0xFF0000CCu, pa);

	// 7C000000 to 7FFFFFFF in P0/U0 not translated
	err = mmu::translateData<MMU_TT_DREAD>(0x7D000088, pa);
	ASSERT_EQ(MmuError::NONE, err);
	ASSERT_EQ(0x7D000088u, pa);

	// SQ write
	UTLB[0].Address.VPN = 0xE2000000 >> 10;
	UTLB[0].Data.SZ0 = 1;
	UTLB[0].Data.V = 1;
	UTLB[0].Data.PR = 3;
	UTLB[0].Data.D = 1;
	mmu::UTLBSync(0);
	err = mmu::translateData<MMU_TT_DWRITE>(0xE2000004, pa);
	ASSERT_EQ(MmuError::NONE, err);
	ASSERT_EQ(0xE2000004, pa);
}

TEST_F(WinCEMmuTest, TestTranslated)
{
	u32 pa;
	// U0
	UTLB[0].Address.VPN = 0x02000000 >> 10;
	UTLB[0].Data.SZ0 = 1;
	UTLB[0].Data.V = 1;
	UTLB[0].Data.PR = 3;
	UTLB[0].Data.D = 1;
	UTLB[0].Data.PPN = 0x0C000000 >> 10;
	mmu::UTLBSync(0);
	MmuError err = mmu::translateData<MMU_TT_DREAD>(0x02000044, pa);
	ASSERT_EQ(MmuError::NONE, err);
	ASSERT_EQ(0x0C000044u, pa);

	err = mmu::translateData<MMU_TT_DWRITE>(0x02000045, pa);
	ASSERT_EQ(MmuError::NONE, err);
	ASSERT_EQ(0x0C000045u, pa);

	err = mmu::translateInstruction(0x02000046, pa);
	ASSERT_EQ(MmuError::NONE, err);
	ASSERT_EQ(0x0C000046u, pa);

	// ASID match
	UTLB[0].Address.ASID = 13;
	CCN_PTEH.ASID = 13;
	mmu::UTLBSync(0);
	err = mmu::translateData<MMU_TT_DWRITE>(0x02000222, pa);
	ASSERT_EQ(MmuError::NONE, err);
	ASSERT_EQ(0x0C000222u, pa);
	err = mmu::translateInstruction(0x02000232, pa);
	ASSERT_EQ(MmuError::NONE, err);
	ASSERT_EQ(0x0C000232u, pa);

	// Shared entry
	UTLB[0].Data.SH = 1;
	CCN_PTEH.ASID = 14;
	mmu::UTLBSync(0);
	err = mmu::translateData<MMU_TT_DWRITE>(0x02000222, pa);
	ASSERT_EQ(MmuError::NONE, err);
	ASSERT_EQ(0x0C000222u, pa);

	// 1C000000-1FFFFFF mapped to P4
	UTLB[0].Data.PPN = 0x1C000000 >> 10;
	mmu::UTLBSync(0);
	err = mmu::translateData<MMU_TT_DWRITE>(0x02000222, pa);
	ASSERT_EQ(MmuError::NONE, err);
	ASSERT_EQ(0xFC000222u, pa);
}

TEST_F(WinCEMmuTest, TestMiss)
{
	u32 pa;
	UTLB[0].Address.VPN = 0x02000000 >> 10;
	UTLB[0].Data.SZ0 = 1;
	UTLB[0].Data.V = 1;
	UTLB[0].Data.PR = 3;
	UTLB[0].Data.D = 1;
	UTLB[0].Data.PPN = 0x0C000000 >> 10;
	mmu::UTLBSync(0);
	// no match
	MmuError err = mmu::translateData<MMU_TT_DREAD>(0x02100044, pa);
	ASSERT_EQ(MmuError::TLB_MISS, err);

	// asid mismatch
	UTLB[0].Data.V = 1;
	UTLB[0].Address.ASID = 13;
	CCN_PTEH.ASID = 14;
	mmu::UTLBSync(0);
	err = mmu::translateData<MMU_TT_DREAD>(0x02000044, pa);
	ASSERT_EQ(MmuError::TLB_MISS, err);
}

TEST_F(WinCEMmuTest, TestErrors)
{
	// unaligned address
	EXPECT_THROW(IReadMem16(0xFF00008B), SH4ThrownException);
}

#ifdef FAST_MMU
// The table used by the compiled code must follow the TLB
TEST_F(WinCEMmuTest, PageTableFollowsTlb)
{
	os_InstallFaultHandler();	// the block table is allocated on demand
	UTLB[0].Address.VPN = 0x02000000 >> 10;
	UTLB[0].Data.SZ0 = 1;
	UTLB[0].Data.V = 1;
	UTLB[0].Data.PPN = 0x0C010000 >> 10;
	mmu::UTLBSync(0);
	ASSERT_EQ(0u, mmu::addressLUT[0x02000]);
	bm_GetCodeByVAddr(0x02000040);
	ASSERT_EQ(0x0C010000u, mmu::addressLUT[0x02000]);
	mmu::addressLUT[0x02001] = 0x0C030000;

	UTLB[1] = UTLB[0];
	UTLB[1].Data.PPN = 0x0C020000 >> 10;
	mmu::UTLBSync(1);
	ASSERT_EQ(0u, mmu::addressLUT[0x02000]);
	ASSERT_EQ(0x0C030000u, mmu::addressLUT[0x02001]);
	bm_GetCodeByVAddr(0x02000040);
	ASSERT_EQ(0x0C020000u, mmu::addressLUT[0x02000]);

	// 64 KB page
	UTLB[2] = UTLB[1];
	UTLB[2].Data.SZ0 = 0;
	UTLB[2].Data.SZ1 = 1;
	mmu::UTLBSync(2);
	ASSERT_EQ(0u, mmu::addressLUT[0x02000]);
	ASSERT_EQ(0u, mmu::addressLUT[0x02001]);

	// kernel memory isn't translated
	ASSERT_EQ(0x8C010000u, mmu::addressLUT[0x8C010]);
	os_UninstallFaultHandler();
}
#endif

TEST_F(WinCEMmuTest, GameCodeFix)
{
	static const u16 original[] = { 0xe30d, 0x3b30, 0x8b07, 0xd028, 0x400b, 0x0009, 0x8801, 0x8b02, 0xd025, 0x400b, 0x0009 };
	static const u16 fixed[] = { 0xe30d, 0x3b30, 0x8b07, 0xd028, 0x008c, 0x2008, 0x8903, 0x0009, 0xd025, 0x400b, 0x0009 };
	constexpr u32 PAGE = 0x0c345000;
	const std::string gameId = settings.content.gameId;
	auto load = [&]() {
		for (u32 i = 0; i < std::size(original); i++)
			WriteMem16_nommu(PAGE + 0xade + i * 2, original[i]);
		WriteMem32_nommu(PAGE + 0xb84, 0x01bdaac0);
		WriteMem32_nommu(PAGE + 0xb88, 0x01bdaaac);
		WriteMem32_nommu(PAGE + 0xb8c, 0x01c43bec);
	};
	// other games are left alone
	load();
	settings.content.gameId = "T0000N";
	ASSERT_FALSE(fixGameCode(PAGE + 0x100));
	settings.content.gameId = "T41901N";
	settings.content.windowsCE = false;
	ASSERT_FALSE(fixGameCode(PAGE + 0x100));
	settings.content.windowsCE = true;
	// other pages and other code too
	ASSERT_FALSE(fixGameCode(PAGE + 0x1000));
	ASSERT_FALSE(fixGameCode(0x00000100));
	WriteMem16_nommu(PAGE + 0xaf2, 0x000b);
	ASSERT_FALSE(fixGameCode(PAGE + 0x100));
	ASSERT_EQ(0x01bdaaacu, ReadMem32_nommu(PAGE + 0xb88));

	for (int i = 0; i < 2; i++)	// again when the page is loaded again
	{
		load();
		ASSERT_TRUE(fixGameCode(PAGE + 0xffe));
		for (u32 i = 0; i < std::size(fixed); i++)
			ASSERT_EQ(fixed[i], ReadMem16_nommu(PAGE + 0xade + i * 2));
		ASSERT_EQ(0x01bdaac0u, ReadMem32_nommu(PAGE + 0xb84));
		ASSERT_EQ(0x17b4u, ReadMem32_nommu(PAGE + 0xb88));
		ASSERT_EQ(0x01c43becu, ReadMem32_nommu(PAGE + 0xb8c));
		ASSERT_FALSE(fixGameCode(PAGE + 0xffe));
	}
	settings.content.gameId = gameId;
}
