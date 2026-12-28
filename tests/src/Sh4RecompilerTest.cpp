// Runs small programs with the recompiler and compares the result with the interpreter's
#include "types.h"

#if FEAT_SHREC != DYNAREC_NONE
#include "gtest/gtest.h"
#include "emulator.h"
#include "cfg/option.h"
#include "hw/mem/addrspace.h"
#include "oslib/oslib.h"
#include "hw/sh4/sh4_if.h"
#include "hw/sh4/sh4_mmr.h"
#include "hw/sh4/sh4_sched.h"
#include "hw/sh4/modules/mmu.h"
#include <array>
#include <vector>

class Sh4RecompilerTest : public ::testing::Test
{
protected:
	static constexpr u32 START_PC = 0x8C010000;
	using Program = std::vector<u16>;

	struct State
	{
		std::array<u32, 16> r;
		u32 mach, macl;
		u32 t;

		bool operator==(const State& other) const {
			return r == other.r && mach == other.mach && macl == other.macl && t == other.t;
		}
	};

	void SetUp() override
	{
		os_InstallFaultHandler();	// for writes to pages that contain compiled code
		emu.init(DC_PLATFORM_DREAMCAST);
		ctx = &p_sh4rcb->cntx;
		interpreter = Get_Sh4Interpreter();
		interpreter->Init();
		config::DynarecEnabled.override(true);
		recompiler = emu.getSh4Executor();	// initialized by emu.init()
		schedId = sh4_sched_register(0, stopCpu, this);
	}

	void TearDown() override
	{
		sh4_sched_unregister(schedId);
		emu.term();
		os_UninstallFaultHandler();
	}

	static int stopCpu(int tag, int cycles, int jitter, void *arg)
	{
		((Sh4RecompilerTest *)arg)->recompiler->Stop();
		return 0;
	}

	static u16 mov(int n, int imm) { return 0xE000 | (n << 8) | (u8)imm; }
	static u16 op2(u16 op, int n, int m) { return op | (n << 8) | (m << 4); }

	void setRegs(const std::array<u32, 16>& r)
	{
		std::copy(r.begin(), r.end(), std::begin(ctx->r));
		ctx->mac.full = 0;
		ctx->sr.setFull(0x700000F0);
		ctx->fpscr.full = 0x00040001 | (sz ? 1 << 20 : 0);
		ctx->UpdateFPSCR(ctx);
		ctx->pc = START_PC;
	}

	State getState() const
	{
		State s;
		std::copy(std::begin(ctx->r), std::end(ctx->r), s.r.begin());
		s.mach = ctx->mac.h;
		s.macl = ctx->mac.l;
		s.t = ctx->sr.T;
		return s;
	}

	State interpret(const Program& program, const std::array<u32, 16>& regs)
	{
		writeProgram(program);
		setRegs(regs);
		for (size_t i = 0; i < program.size(); i++)
			interpreter->Step();
		return getState();
	}

	State recompile(const Program& program, const std::array<u32, 16>& regs)
	{
		writeProgram(program);
		setRegs(regs);
		recompiler->ResetCache();
		sh4_sched_request(schedId, 2000);
		recompiler->Start();
		recompiler->Run();
		return getState();
	}

	void compare(const Program& program, const std::array<u32, 16>& regs = {})
	{
		State expected = interpret(program, regs);
		State actual = recompile(program, regs);
		for (int i = 0; i < 16; i++)
			EXPECT_EQ(expected.r[i], actual.r[i]) << "r" << i;
		EXPECT_EQ(expected.macl, actual.macl);
		EXPECT_EQ(expected.t, actual.t);
	}

	// 32-step division: r1 = r3:r1 / r2
	Program division(bool isSigned, bool constants = false)
	{
		Program p;
		if (constants)
		{
			p.push_back(mov(1, 100));
			p.push_back(mov(2, 7));
			p.push_back(mov(3, 0));
		}
		p.push_back(isSigned ? op2(0x2007, 3, 2) : 0x0019);	// div0s r2,r3 / div0u
		for (int i = 0; i < 32; i++)
		{
			p.push_back(0x4124);			// rotcl r1
			p.push_back(op2(0x3004, 3, 2));	// div1 r2,r3
		}
		p.push_back(0x4124);				// rotcl r1
		if (isSigned)
			p.push_back(op2(0x300e, 1, 0));	// addc r0,r1
		return p;
	}

	Sh4Context *ctx = nullptr;
	Sh4Executor *interpreter = nullptr;
	Sh4Executor *recompiler = nullptr;
	int schedId = -1;
	bool sz = false;

private:
	void writeProgram(const Program& program)
	{
		u32 addr = START_PC;
		for (u16 op : program) {
			addrspace::write16(addr, op);
			addr += 2;
		}
		addrspace::write16(addr, 0xAFFE);		// bra .
		addrspace::write16(addr + 2, 0x0009);	// nop
	}
};

TEST_F(Sh4RecompilerTest, mul16ByOne)
{
	for (u32 v : { 0x00020003u, 0x12348765u, 0xffffffffu, 1u, 0x10000u })
	{
		compare({ mov(2, 1), op2(0x200E, 1, 2), 0x031A }, { 0, v });	// mulu.w r2,r1; sts macl,r3
		compare({ mov(2, 1), op2(0x200F, 1, 2), 0x031A }, { 0, v });	// muls.w r2,r1; sts macl,r3
		compare({ mov(2, 1), op2(0x0007, 1, 2), 0x031A }, { 0, v });	// mul.l r2,r1; sts macl,r3
	}
}

TEST_F(Sh4RecompilerTest, shiftByConstant)
{
	for (int shift = -128; shift < 128; shift++)
		for (u32 v : { 0x80000001u, 0x7fffffffu })
		{
			compare({ mov(2, shift), op2(0x400D, 1, 2) }, { 0, v });	// shld r2,r1
			compare({ mov(2, shift), op2(0x400C, 1, 2) }, { 0, v });	// shad r2,r1
		}
}

TEST_F(Sh4RecompilerTest, division)
{
	const u32 values[] = { 0, 1, 7, 100, 0x7fffffff, 0x80000000, 0x80000001, 0xffffffff, 0xffffff9c };
	for (u32 a : values)
		for (u32 b : values)
		{
			compare(division(false), { 0, a, b, 0 });
			// the dividend is in one's complement
			const u32 sign = (s32)a >> 31;
			compare(division(true), { 0, a + sign, b, sign });
		}
}

TEST_F(Sh4RecompilerTest, divisionByZeroResult)
{
	EXPECT_EQ(0xffffffffu, recompile(division(false), { 0, 100, 0, 0 }).r[1]);
	EXPECT_EQ((u32)-1, recompile(division(true), { 0, 100, 0, 0 }).r[1]);
	EXPECT_EQ(1u, recompile(division(true), { 0, (u32)-101, 0, (u32)-1 }).r[1]);
}

TEST_F(Sh4RecompilerTest, divisionOfConstants)
{
	compare(division(false, true));
	compare(division(true, true));
}

TEST_F(Sh4RecompilerTest, store64ToConstantAddress)
{
	sz = true;
	// r1 = 0xa5000040 (32-bit video ram); fmov.d dr0,@r1
	const Program program { mov(1, 0xa5), 0x4128, 0x4118, 0x7140, 0xF10A };
	u32 results[2][2];
	for (int i = 0; i < 2; i++)
	{
		addrspace::write32(0xa5000040, 0);
		addrspace::write32(0xa5000044, 0);
		*(u32 *)&ctx->fr[0] = 0x11223344;
		*(u32 *)&ctx->fr[1] = 0x55667788;
		if (i == 0)
			interpret(program, {});
		else
			recompile(program, {});
		results[i][0] = addrspace::read32(0xa5000040);
		results[i][1] = addrspace::read32(0xa5000044);
	}
	EXPECT_EQ(0x11223344u, results[0][0]);
	EXPECT_EQ(0x55667788u, results[0][1]);
	EXPECT_EQ(0x11223344u, results[1][0]);
	EXPECT_EQ(0x55667788u, results[1][1]);
}

// The same code called with another FPSCR.PR or SZ
TEST_F(Sh4RecompilerTest, fpuModes)
{
	const u32 PR = 1 << 19, SZ = 1 << 20;
	// fmov fr0,fr2 / fmov dr0,dr2; fadd fr4,fr6 / fadd dr4,dr6
	const Program program { 0xF20C, 0xF640 };
	const u32 regs[8] = { 0x11111111, 0x22222222, 0, 0, 0x3ff00000, 0x40000000, 0x40000000, 0x40400000 };
	recompile(program, {});
	int run = 0;
	for (u32 mode : { SZ, 0u, PR, 0u, PR | SZ, PR, SZ, 0u, PR, 0u, SZ, 0u, SZ })
	{
		u32 results[2][8];
		for (int i = 0; i < 2; i++)
		{
			setRegs({});
			ctx->fpscr.full = 0x00040001 | mode;
			ctx->UpdateFPSCR(ctx);
			memcpy(&ctx->fr[0], regs, sizeof(regs));
			if (i == 0)
			{
				interpreter->Step();
				interpreter->Step();
			}
			else
			{
				sh4_sched_request(schedId, 2000);
				recompiler->Start();
				recompiler->Run();
			}
			memcpy(results[i], &ctx->fr[0], sizeof(regs));
		}
		for (int i = 0; i < 8; i++)
			EXPECT_EQ(results[0][i], results[1][i]) << "run " << run << " mode " << std::hex << mode << " fr" << i;
		run++;
	}
}

// With the console's memory mapped: accesses that aren't to plain memory fault and are replaced
class Sh4RecompilerMemoryTest : public Sh4RecompilerTest
{
protected:
	void SetUp() override
	{
		if (!addrspace::reserve())
			die("addrspace::reserve failed");
		Sh4RecompilerTest::SetUp();
	}
};

TEST_F(Sh4RecompilerMemoryTest, accesses)
{
	if (!addrspace::virtmemEnabled())
		GTEST_SKIP();
	// main ram (cached, uncached, mirror), video ram (64 and 32 bits), sound ram, store queue, timer constant
	const u32 addresses[] { 0x8c100040, 0xac100040, 0x0d100040, 0xa4000040, 0xa5000040, 0xa0800040, 0xe0000008, 0xffd80008 };
	for (u32 address : addresses)
		for (u32 value : { 0x12345678u, 0x89abcdefu })
		{
			const std::array<u32, 16> regs { 0, 1, 2, 3, value, address, 6, 7, 8, 9, 10, 11, 12, 13, 14, 0x8c0fff00 };
			// mov.l r4,@r5; mov.l @r5,r1; add r1,r2; mov.l r4,@r5; mov.l @r5,r3
			compare({ 0x2542, 0x6152, 0x321C, 0x2542, 0x6352 }, regs);
			if (address == 0xffd80008)
				// 32-bit register
				continue;
			compare({ 0x2541, 0x6151, 0x321C, 0x6352 }, regs);	// mov.w
			if ((address & 0x1c000000) != 0x04000000)
				compare({ 0x2540, 0x6150, 0x321C, 0x6352 }, regs);	// mov.b (not to video ram)
		}
}

TEST_F(Sh4RecompilerMemoryTest, accesses64)
{
	if (!addrspace::virtmemEnabled())
		GTEST_SKIP();
	sz = true;
	const Program program { 0xF50A, 0xF258 };	// fmov.d dr0,@r5; fmov.d @r5,dr2
	for (u32 address : { 0x8c100040u, 0xa4000040u, 0xa5000040u, 0xa0800040u })
	{
		std::array<u32, 16> regs {};
		regs[5] = address;
		u32 results[2][4];
		for (int i = 0; i < 2; i++)
		{
			addrspace::write32(address, 0);
			addrspace::write32(address + 4, 0);
			*(u32 *)&ctx->fr[0] = 0x11223344;
			*(u32 *)&ctx->fr[1] = 0x55667788;
			if (i == 0)
				interpret(program, regs);
			else
				recompile(program, regs);
			results[i][0] = addrspace::read32(address);
			results[i][1] = addrspace::read32(address + 4);
			memcpy(&results[i][2], &ctx->fr[2], 8);
		}
		EXPECT_EQ(0x11223344u, results[1][0]) << std::hex << address;
		EXPECT_EQ(0x55667788u, results[1][1]) << std::hex << address;
		for (int i = 0; i < 4; i++)
			EXPECT_EQ(results[0][i], results[1][i]) << std::hex << address << " " << i;
	}
}

#ifdef USE_WINCE_HACK
// The emulator answers some system calls of Windows CE games itself, the clocks among them. A call to an address
// known when the block is compiled must get the same answer as any other: with some calls answered by the kernel,
// a game has two clocks.
TEST_F(Sh4RecompilerMemoryTest, winceSystemCall)
{
	if (!addrspace::virtmemEnabled())
		GTEST_SKIP();
	settings.content.windowsCE = true;
	CCN_MMUCR.AT = 1;
	mmu::mmuOn = true;
	mmu::reset();
	constexpr u32 VBR = 0x8C020000;
	addrspace::write16(VBR + 0x100, 0xAFFE);	// exception handler: bra .
	addrspace::write16(VBR + 0x102, 0x0009);	// nop
	ctx->vbr = VBR;

	// jsr @r1; nop; add #1,r2; bra .; nop
	const Program known { 0xD102, 0x410B, 0x0009, 0x7201, 0xAFFE, 0x0009, 0xFDE7, 0xFFFF };	// mov.l =GetTickCount,r1
	State s = recompile(known, {});
	EXPECT_EQ(0xFFFFFDE7u, s.r[1]);
	EXPECT_EQ(1u, s.r[2]);		// the call has returned

	const Program unknown { 0x0009, 0x410B, 0x0009, 0x7201 };
	s = recompile(unknown, { 0, 0xFFFFFDE7 });
	EXPECT_EQ(1u, s.r[2]);

	mmu::mmuOn = false;
	CCN_MMUCR.AT = 0;
	settings.content.windowsCE = false;
}
#endif

#endif
