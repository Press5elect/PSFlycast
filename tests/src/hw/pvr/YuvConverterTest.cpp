#include "gtest/gtest.h"
#include <vector>
#include "types.h"
#include "emulator.h"
#include "hw/pvr/pvr_mem.h"
#include "hw/pvr/pvr_regs.h"

u32 pvr_ReadReg(u32 addr);
void pvr_WriteReg(u32 paddr, u32 data);

class YuvConverterTest : public ::testing::Test
{
protected:
	void SetUp() override {
		emu.init(DC_PLATFORM_DREAMCAST);
	}
	void TearDown() override {
		emu.term();
	}

	static u8 Y(int x, int y) { return x + y * 7; }
	static u8 U(int x, int y) { return 100 + x * 3 + y * 5; }
	static u8 V(int x, int y) { return 200 + x * 5 - y * 3; }

	// chromaLines: 8 for 4:2:0, 16 for 4:2:2
	void check(int chromaLines)
	{
		// 32 x 16 texture
		for (int y = 0; y < 16; y++)
			for (int x = 0; x < 32; x++)
			{
				const u8 *texel = &vram[BASE + (y * 32 + x) * 2];
				const int cy = y * chromaLines / 16;
				ASSERT_EQ(x & 1 ? V(x / 2, cy) : U(x / 2, cy), texel[0]) << x << "," << y;
				ASSERT_EQ(Y(x, y), texel[1]) << x << "," << y;
			}
	}

	void send(const std::vector<u8>& data)
	{
		alignas(32) SQBuffer sq[2];
		for (size_t i = 0; i < data.size(); i += 32)
		{
			memcpy(&sq[(i >> 5) & 1], &data[i], 32);
			TAWriteSQ(0x10800000 + i, sq);
		}
	}

	template<typename F>
	static void block(std::vector<u8>& out, F f, int x0, int y0)
	{
		for (int y = 0; y < 8; y++)
			for (int x = 0; x < 8; x++)
				out.push_back(f(x0 + x, y0 + y));
	}

	static constexpr u32 BASE = 0x100000;
};

TEST_F(YuvConverterTest, Yuv420)
{
	pvr_WriteReg(TA_YUV_TEX_CTRL_addr, 1);
	pvr_WriteReg(TA_YUV_TEX_BASE_addr, BASE);
	std::vector<u8> data;
	for (int mb = 0; mb < 2; mb++)
	{
		block(data, U, mb * 8, 0);
		block(data, V, mb * 8, 0);
		for (int i = 0; i < 4; i++)
			block(data, Y, mb * 16 + (i & 1) * 8, (i >> 1) * 8);
	}
	send(data);
	ASSERT_EQ(2u, TA_YUV_TEX_CNT);
	check(8);
}

TEST_F(YuvConverterTest, Yuv422)
{
	pvr_WriteReg(TA_YUV_TEX_CTRL_addr, (1 << 24) | 1);
	pvr_WriteReg(TA_YUV_TEX_BASE_addr, BASE);
	std::vector<u8> data;
	for (int mb = 0; mb < 2; mb++)
		for (int half = 0; half < 2; half++)
		{
			block(data, U, mb * 8, half * 8);
			block(data, V, mb * 8, half * 8);
			block(data, Y, mb * 16, half * 8);
			block(data, Y, mb * 16 + 8, half * 8);
		}
	send(data);
	ASSERT_EQ(2u, TA_YUV_TEX_CNT);
	check(16);
}
