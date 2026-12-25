#include "gtest/gtest.h"
#include "types.h"
#include "emulator.h"
#include "hw/gdrom/gdrom_if.h"
#include "hw/gdrom/gdromv3.h"
#include "hw/sh4/sh4_if.h"
#include "hw/sh4/sh4_sched.h"
#include <array>
#include <vector>

class GdromCommandTest : public ::testing::Test
{
protected:
	void SetUp() override {
		emu.init(DC_PLATFORM_DREAMCAST);
		gdrom_reg_Reset();
	}
	void TearDown() override {
		emu.term();
	}

	void send(std::array<u8, 12> cmd)
	{
		WriteMem_gdrom(GD_COMMAND_Write, ATA_SPI_PACKET, 1);
		for (size_t i = 0; i < cmd.size(); i += 2)
			WriteMem_gdrom(GD_DATA, cmd[i] | (cmd[i + 1] << 8), 2);
	}

	u32 replySize() {
		return ReadMem_gdrom(GD_BYCTLLO, 1) | (ReadMem_gdrom(GD_BYCTLHI, 1) << 8);
	}

	std::vector<u8> reply()
	{
		std::vector<u8> data;
		for (u32 size = replySize(); size > 0; size -= 2)
		{
			u32 v = ReadMem_gdrom(GD_DATA, 2);
			data.push_back(v);
			data.push_back(v >> 8);
		}
		return data;
	}

	// DRDY without BSY or DRQ
	bool isIdle() {
		return (ReadMem_gdrom(GD_STATUS_Read, 1) & 0xc8) == 0x40;
	}
	bool isError() {
		return ReadMem_gdrom(GD_STATUS_Read, 1) & 1;
	}
};

TEST_F(GdromCommandTest, SetModeTakesAllTheData)
{
	const GD_HardwareInfo_t before = GD_HardwareInfo;
	send({ SPI_SET_MODE, 0, 0, 0, 32 });
	ASSERT_EQ(32u, replySize());
	for (int i = 0; i < 32; i += 2)
	{
		ASSERT_FALSE(isIdle());
		WriteMem_gdrom(GD_DATA, 0x2222, 2);
	}
	ASSERT_TRUE(isIdle());
	ASSERT_EQ(0x22, GD_HardwareInfo.read_retry);
	// not writable
	ASSERT_EQ(0, memcmp(before.drive_info, GD_HardwareInfo.drive_info, 22));
}

TEST_F(GdromCommandTest, SetModeOffsetPastTheEnd)
{
	const GD_HardwareInfo_t before = GD_HardwareInfo;
	send({ SPI_SET_MODE, 0, 200, 0, 32 });
	for (int i = 0; i < 32; i += 2)
		WriteMem_gdrom(GD_DATA, 0x2222, 2);
	ASSERT_TRUE(isIdle());
	ASSERT_EQ(0, memcmp(&before, &GD_HardwareInfo, sizeof(before)));
}

TEST_F(GdromCommandTest, RepliesAreLimited)
{
	send({ SPI_REQ_MODE, 0, 0, 0, 255 });
	ASSERT_EQ(32u, reply().size());
	send({ SPI_REQ_MODE, 0, 18, 0, 8 });
	std::vector<u8> version = reply();
	ASSERT_EQ("Rev 6.43", std::string(version.begin(), version.end()));
	ASSERT_TRUE(isIdle());
	send({ SPI_REQ_MODE, 0, 100, 0, 8 });
	ASSERT_TRUE(isIdle());
	send({ SPI_REQ_ERROR, 0, 0, 0, 255 });
	ASSERT_EQ(10u, reply().size());
	ASSERT_TRUE(isIdle());
	send({ SPI_REQ_STAT, 0, 0, 0, 255 });
	ASSERT_EQ(10u, reply().size());
	ASSERT_TRUE(isIdle());
	send({ SPI_REQ_SES, 0, 0, 0, 255 });
	ASSERT_EQ(6u, reply().size());
	ASSERT_TRUE(isIdle());
}

TEST_F(GdromCommandTest, InvalidPlayAndSeekAreRefused)
{
	for (u8 cmd : { SPI_CD_PLAY, SPI_CD_SEEK })
	{
		send({ cmd, 5 });
		ASSERT_TRUE(isIdle());
		ASSERT_TRUE(isError());
		send({ SPI_REQ_ERROR, 0, 0, 0, 10 });
		std::vector<u8> error = reply();
		ASSERT_EQ(5, error[2]);		// Illegal request
		ASSERT_EQ(0x24, error[8]);	// Invalid field in command packet
		ASSERT_FALSE(isError());
	}
}

TEST_F(GdromCommandTest, PlayFromASeekPosition)
{
	auto run = [](int ms) {
		for (int i = 0; i < ms * 200000 / SH4_TIMESLICE; i++)
		{
			Sh4cntx.sh4_sched_next -= SH4_TIMESLICE;
			sh4_sched_tick(SH4_TIMESLICE);
		}
	};
	send({ SPI_CD_PLAY, 1, 0, 0x10, 0, 0, 0, 0, 0, 0x20, 0 });
	send({ SPI_CD_SEEK, 1, 0, 0x18, 0 });
	run(100);
	ASSERT_EQ(GD_PAUSE, SecNumber.Status);
	ASSERT_EQ(cdda_t::Paused, cdda.status);
	send({ SPI_CD_PLAY, 7 });
	// about to play (there's no disc in this test)
	ASSERT_EQ(GD_BUSY, SecNumber.Status);
	ASSERT_EQ(0x1800u, cdda.CurrAddr.FAD);
}
