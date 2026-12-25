#include "gtest/gtest.h"
#include "types.h"
#include "emulator.h"
#include "hw/mem/addrspace.h"
#include "hw/sh4/sh4_if.h"
#include "hw/sh4/sh4_mmr.h"

class StoreQueueTest : public ::testing::Test
{
protected:
	void SetUp() override
	{
		emu.init(DC_PLATFORM_DREAMCAST);
		for (int i = 0; i < 32; i++)
		{
			Sh4cntx.sq_buffer[0].data[i] = 0x11;
			Sh4cntx.sq_buffer[1].data[i] = 0x22;
		}
		for (u32 offset = 0; offset < 64; offset += 4)
		{
			addrspace::write32(0x8c001000 + offset, 0);
			addrspace::write32(0xa4001000 + offset, 0);
		}
	}
	void TearDown() override {
		emu.term();
	}

	void flush(u32 qacr0, u32 qacr1)
	{
		addrspace::write32(0xff000038, qacr0);
		addrspace::write32(0xff00003c, qacr1);
		Sh4cntx.doSqWrite(0xe0001000, &Sh4cntx);
		Sh4cntx.doSqWrite(0xe0001020, &Sh4cntx);
	}
};

TEST_F(StoreQueueTest, SameArea)
{
	flush(3 << 2, 3 << 2);
	ASSERT_EQ(0x11111111u, addrspace::read32(0x8c001000));
	ASSERT_EQ(0x22222222u, addrspace::read32(0x8c001020));
}

TEST_F(StoreQueueTest, OneAreaPerQueue)
{
	flush(3 << 2, 1 << 2);
	ASSERT_EQ(0x11111111u, addrspace::read32(0x8c001000));
	ASSERT_EQ(0u, addrspace::read32(0x8c001020));
	ASSERT_EQ(0x22222222u, addrspace::read32(0xa4001020));
}
