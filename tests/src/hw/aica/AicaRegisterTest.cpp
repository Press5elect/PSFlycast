#include "gtest/gtest.h"
#include "types.h"
#include "emulator.h"
#include "hw/aica/aica.h"
#include "hw/aica/aica_if.h"

using namespace aica;

class AicaRegisterTest : public ::testing::Test
{
protected:
	void SetUp() override {
		emu.init(DC_PLATFORM_DREAMCAST);
		writeAicaReg<u16>(SCIEB_addr, 0);
		writeAicaReg<u16>(MCIEB_addr, 0);
		SCIPD->full = 0;
		MCIPD->full = 0;
	}
	void TearDown() override {
		emu.term();
	}
};

TEST_F(AicaRegisterTest, ByteWriteToInterruptEnable)
{
	writeAicaReg<u16>(SCIEB_addr, 0x0240);
	writeAicaReg<u8>(SCIEB_addr, 0x08);
	ASSERT_EQ(0x208u, SCIEB->full & 0xffff);
	writeAicaReg<u8>(SCIEB_addr + 1, 0xff);
	ASSERT_EQ(0x708u, SCIEB->full & 0xffff);	// 11 bits
	writeAicaReg<u8>(MCIEB_addr + 1, 0x01);
	ASSERT_EQ(0x100u, MCIEB->full & 0xffff);
}

TEST_F(AicaRegisterTest, ByteWriteToInterruptReset)
{
	SCIPD->full = 0x7ff;
	writeAicaReg<u8>(SCIRE_addr, 0x40);
	ASSERT_EQ(0x7bfu, SCIPD->full);
	writeAicaReg<u8>(SCIRE_addr + 1, 0x04);		// sample done
	ASSERT_EQ(0x3bfu, SCIPD->full);
	MCIPD->full = 0x7ff;
	writeAicaReg<u8>(MCIRE_addr + 1, 0x01);		// timer C
	ASSERT_EQ(0x6ffu, MCIPD->full);
}

TEST_F(AicaRegisterTest, ByteWriteToTimer)
{
	writeAicaReg<u16>(TIMER_A, 0x0010);
	writeAicaReg<u8>(TIMER_A + 1, 3);	// one step every 8 samples
	ASSERT_EQ(8u, timers[0].m_step);
	writeAicaReg<u8>(TIMER_A, 0x55);
	ASSERT_EQ(0x355u, readAicaReg<u16>(TIMER_A));
	ASSERT_EQ(8u, timers[0].m_step);
}
