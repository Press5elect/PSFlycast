#include "gtest/gtest.h"
#include "types.h"
#include "emulator.h"
#include "hw/aica/aica.h"
#include "hw/aica/aica_if.h"
#include "hw/aica/dsp.h"

using namespace aica;

class DspTest : public ::testing::Test
{
protected:
	// MPRO words
	static constexpr u32 TWT = 0x100;
	static constexpr u32 XSEL = 0x8000, YSEL_COEF = 1 << 13, IWT = 0x40;
	static constexpr u32 TABLE = 0x8000, MWT = 0x4000, MRD = 0x2000, ZERO = 2, BSEL = 1;
	static constexpr u32 NOFL = 0x8000;

	void SetUp() override
	{
		emu.init(DC_PLATFORM_DREAMCAST);
		DSPData->MADRS[0] = 0x1000;
		DSPData->MADRS[1] = 0x1001;
	}
	void TearDown() override {
		emu.term();
	}

	void op(int step, u32 w0, u32 w1, u32 w2, u32 w3)
	{
		const u32 words[] = { w0, w1, w2, w3 };
		for (int i = 0; i < 4; i++)
			writeAicaReg<u16>(0x3400 + step * 16 + i * 4, words[i]);
	}
	s16& ram(u32 word) {
		return *(s16 *)&aica_ram[word * 2];
	}
};

TEST_F(DspTest, LinearSamples)
{
	op(1, 0, 0, TABLE | MRD, NOFL);					// read MADRS[0]
	op(3, 0, IWT, 0, 0);							// into MEMS[0]
	op(4, 0, XSEL | YSEL_COEF, ZERO, 0);			// ACC = MEMS[0] * COEF
	op(5, 0, 0, TABLE | MWT | ZERO, NOFL | (1 << 9));	// write to MADRS[1]
	DSPData->COEF[4] = 0x4000;						// 0.5
	for (int sample : { 0, 2, 0x1234, 0x7ffe, -2, -0x1234, -0x8000 })
	{
		ram(0x1000) = sample;
		ram(0x1001) = 0x5555;
		dsp::step();
		ASSERT_EQ(sample * 256, dsp::state.MEMS[0]);
		ASSERT_EQ(sample / 2, ram(0x1001));
	}
}

TEST_F(DspTest, UnsaturatedResultsWrap)
{
	op(4, 0, XSEL | YSEL_COEF, ZERO, 0);			// ACC = MEMS[0] * COEF
	op(5, 0, XSEL | YSEL_COEF, BSEL, 0);			// ACC += MEMS[0] * COEF
	op(6, TWT, 0, (3 << 4) | ZERO, 0);				// TEMP[0] = ACC
	op(7, TWT | (1 << 1), 0, ZERO, 0);				// TEMP[1] = 0
	DSPData->COEF[4] = DSPData->COEF[5] = 0x4000;
	dsp::state.MEMS[0] = 0x7ffffe;
	const u32 index = dsp::state.MDEC_CT & 0x7f;
	dsp::step();
	ASSERT_EQ(0x7ffffe, dsp::state.TEMP[index]);
	dsp::state.MEMS[0] = 0x7ffffe;
	DSPData->COEF[5] = 0x7ff8;						// almost 1: 1.5 times the maximum
	const u32 index2 = dsp::state.MDEC_CT & 0x7f;
	dsp::step();
	const s32 sum = 0x3fffff + (s32)((0x7ffffell * 0xfff) >> 12);
	ASSERT_EQ(sum - 0x1000000, dsp::state.TEMP[index2]);
}
