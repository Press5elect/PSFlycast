#include "waitloop.h"

#if FEAT_SHREC == DYNAREC_JIT && HOST_CPU == CPU_X64
#include "blockmanager.h"
#include "ngen.h"
#include "hw/sh4/sh4_core.h"
#include "hw/sh4/sh4_interrupts.h"
#include "hw/sh4/sh4_mem.h"
#include "hw/sh4/sh4_mmr.h"
#include "hw/sh4/sh4_sched.h"
#include "hw/sh4/modules/mmu.h"
#include "network/ggpo.h"
#include <array>
#include <memory>
#include <vector>

namespace waitloop
{

// Longest round. An interrupt can be late by one round
constexpr int MaxCycles = SH4_TIMESLICE * 10;
constexpr int MaxOpcodes = 4096;
// More changed words than this isn't a wait
constexpr size_t MaxCounters = 4;
// Windows CE system call answered by the block manager
constexpr u32 GetTickCountCall = 0xfffffde7;

constexpr u32 PTEH = 0xff000000;
constexpr u32 TEA = 0xff00000c;
constexpr u32 TRA = 0xff000020;
constexpr u32 EXPEVT = 0xff000024;
constexpr u32 INTEVT = 0xff000028;

// All that a round can change, besides the memory
struct CpuState
{
	std::array<u32, 45> regs;

	void get()
	{
		const Sh4Context& ctx = Sh4cntx;
		u32 *p = regs.data();
		for (u32 r : ctx.r)
			*p++ = r;
		for (u32 r : ctx.r_bank)
			*p++ = r;
		for (u32 r : { ctx.mac.l, ctx.mac.h, ctx.gbr, ctx.ssr, ctx.spc, ctx.sgr, ctx.dbr, ctx.vbr, ctx.pr, ctx.fpul, ctx.pc,
				ctx.sr.getFull(), ctx.fpscr.full, ctx.old_sr.status, ctx.old_fpscr.full,
				(u32)CCN_EXPEVT, (u32)CCN_INTEVT, (u32)CCN_TRA, (u32)CCN_TEA, (u32)CCN_PTEH.reg_data })
			*p++ = r;
		*p = (u32)mmu::enabled();
	}
	bool operator==(const CpuState& other) const {
		return regs == other.regs;
	}
};

struct Word
{
	u32 addr;	// physical
	u32 *host;
	u32 value;
};

struct Counter
{
	Word word;
	u32 step;
};

struct Page
{
	u32 vaddr;
	u32 paddr;
	u32 asid;
};

struct Loop
{
	CpuState state;
	std::vector<Word> words;		// same value before and after a round
	std::vector<Counter> counters;	// one more each round, and the round doesn't depend on the value
	std::vector<Page> pages;
	int cycles;
	int opcodes;
	bool usesTicks;
	u32 ticks;
};

struct Candidate
{
	u32 pc = 1;
	u32 hits = 0;
	u64 hash = 0;
	u32 lastSeen = 0;
	std::unique_ptr<Loop> loop;
};
static std::array<Candidate, 256> candidates;

// Addresses where recording has failed: tried again later and later
struct Failure
{
	u32 pc = 1;
	u32 retryAt = 0;
	u32 delay = 0;
};
static std::array<Failure, 1024> failures;
static u32 slices;
static u32 lastSkip;
// Instructions that may still be recorded: recording one takes as long as running ten. Skipping gives them back,
// so that no time is lost in games in which there is little to skip
constexpr s64 MaxBudget = 100'000;
static s64 budget;
static u64 skippedCycles;

// What the round being recorded uses
static struct Recorder
{
	Loop *loop;
	bool failed;
	bool counterRead;
	struct Slot { u32 round; u32 index; };	// of words, if the round is the current one
	std::array<Slot, 8192> table;
	u32 round;
	// Last page used of each access type
	std::array<Page, 3> lastPage;

	void start(Loop *loop)
	{
		this->loop = loop;
		failed = false;
		counterRead = false;
		lastPage.fill({ 1, 0, 0 });
		if (++round == 0) {
			table.fill({});
			round = 1;
		}
	}

	void addWord(u32 paddr)
	{
		paddr &= 0x1ffffffc;
		for (u32 i = (paddr >> 2) * 0x9E3779B1u >> 19; ; i = (i + 1) % table.size())
		{
			if (table[i].round != round)
			{
				if (loop->words.size() >= table.size() / 2) {
					failed = true;
					return;
				}
				u32 *host = (u32 *)&mem_b[paddr & RAM_MASK];
				loop->words.push_back({ paddr, host, *host });
				table[i] = { round, (u32)loop->words.size() - 1 };
				return;
			}
			if (loop->words[table[i].index].addr == paddr)
				return;
		}
	}

	// Returns false if this page was somewhere else before
	bool addPage(const Page& page)
	{
		for (const Page& p : loop->pages)
			if (p.vaddr == page.vaddr && p.asid == page.asid)
				return p.paddr == page.paddr;
		loop->pages.push_back(page);
		return true;
	}

	bool isCounter(u32 paddr) const
	{
		for (const Counter& counter : loop->counters)
			if (counter.word.addr == (paddr & 0x1ffffffc))
				return true;
		return false;
	}

	// Returns the address in RAM, or nullptr if the recording has failed
	template<u32 AccessType>
	void *access(u32 addr, u32 size)
	{
		if (failed)
			return nullptr;
		u32 paddr = addr;
		if (mmu::enabled() && mmu::isTranslated(addr, size))
		{
			if ((addr & (std::min(size, 4u) - 1)) != 0) {
				failed = true;
				return nullptr;
			}
			Page& last = lastPage[AccessType];
			if (last.vaddr == (addr & ~0x3ff) && last.asid == CCN_PTEH.ASID)
				paddr = last.paddr | (addr & 0x3ff);
			else
			{
				MmuError error;
				if constexpr (AccessType == MMU_TT_IREAD)
					error = mmu::translateInstruction(addr, paddr);
				else
					error = mmu::translateData<AccessType>(addr, paddr);
				if (error != MmuError::NONE || !addPage({ addr & ~0x3ff, paddr & ~0x3ff, CCN_PTEH.ASID })) {
					failed = true;
					return nullptr;
				}
				last = { addr & ~0x3ff, paddr & ~0x3ff, CCN_PTEH.ASID };
			}
		}
		else if (AccessType == MMU_TT_DREAD && (addr == PTEH || addr == TEA || addr == TRA || addr == EXPEVT || addr == INTEVT)) {
			// In CpuState
			return nullptr;
		}
		if (!IsOnRam(paddr)) {
			// The value of a hardware register can depend on the time
			failed = true;
			return nullptr;
		}
		if (AccessType == MMU_TT_DREAD && isCounter(paddr))
			counterRead = true;
		addWord(paddr);
		if (size == 8)
			addWord(paddr + 4);
		return &mem_b[paddr & RAM_MASK];
	}
} recorder;

// The interpreter's memory functions during a recording
static struct Handlers
{
	ReadMem8Func read8;
	ReadMem16Func read16;
	ReadMem16Func iread16;
	ReadMem32Func read32;
	ReadMem64Func read64;
	WriteMem8Func write8;
	WriteMem16Func write16;
	WriteMem32Func write32;
	WriteMem64Func write64;

	void install()
	{
		*this = { ReadMem8, ReadMem16, IReadMem16, ReadMem32, ReadMem64, WriteMem8, WriteMem16, WriteMem32, WriteMem64 };
		ReadMem8 = [](u32 addr) {
			const void *p = recorder.access<MMU_TT_DREAD>(addr, 1);
			return p != nullptr ? *(const u8 *)p : saved().read8(addr);
		};
		ReadMem16 = [](u32 addr) {
			const void *p = recorder.access<MMU_TT_DREAD>(addr, 2);
			return p != nullptr ? *(const u16 *)p : saved().read16(addr);
		};
		IReadMem16 = [](u32 addr) {
			const void *p = recorder.access<MMU_TT_IREAD>(addr, 2);
			return p != nullptr ? *(const u16 *)p : saved().iread16(addr);
		};
		ReadMem32 = [](u32 addr) {
			const void *p = recorder.access<MMU_TT_DREAD>(addr, 4);
			return p != nullptr ? *(const u32 *)p : saved().read32(addr);
		};
		ReadMem64 = [](u32 addr) {
			const void *p = recorder.access<MMU_TT_DREAD>(addr, 8);
			return p != nullptr ? *(const u64 *)p : saved().read64(addr);
		};
		WriteMem8 = [](u32 addr, u8 data) { recorder.access<MMU_TT_DWRITE>(addr, 1); saved().write8(addr, data); };
		WriteMem16 = [](u32 addr, u16 data) { recorder.access<MMU_TT_DWRITE>(addr, 2); saved().write16(addr, data); };
		WriteMem32 = [](u32 addr, u32 data) {
			// Windows CE system calls change the current process and back. PTEH is in CpuState
			if (addr != PTEH)
				recorder.access<MMU_TT_DWRITE>(addr, 4);
			saved().write32(addr, data);
		};
		WriteMem64 = [](u32 addr, u64 data) { recorder.access<MMU_TT_DWRITE>(addr, 8); saved().write64(addr, data); };
	}
	void restore() const
	{
		ReadMem8 = read8;
		ReadMem16 = read16;
		IReadMem16 = iread16;
		ReadMem32 = read32;
		ReadMem64 = read64;
		WriteMem8 = write8;
		WriteMem16 = write16;
		WriteMem32 = write32;
		WriteMem64 = write64;
	}
	static Handlers& saved();
} handlers;

Handlers& Handlers::saved() {
	return handlers;
}

static u32 currentTicks() {
	// Same as in bm_GetCodeByVAddr
	return (u32)(sh4_sched_now64() * 1000 / SH4_MAIN_CLOCK);
}

static bool isBranchWithDelay(u16 op)
{
	switch (op >> 12)
	{
	case 0:
		return (op & 0xff) == 0x03 || (op & 0xff) == 0x23 || op == 0x000b || op == 0x002b;
	case 4:
		return (op & 0xff) == 0x0b || (op & 0xff) == 0x2b;
	case 0xa:
	case 0xb:
		return true;
	default:
		return false;
	}
}

// Follows the registers that depend on the value of a counter.
// The only uses allowed are adding a positive number, storing it and testing it against 0.
class CounterRegs
{
public:
	// Returns false if the result of the instruction depends on the counter in any other way
	bool before(u16 op)
	{
		const u32 n = 1 << ((op >> 8) & 15);
		const u32 m = 1 << ((op >> 4) & 15);
		if (mask == 0)
			return true;
		switch (op >> 12)
		{
		case 1:	// mov.l Rm,@(disp,Rn)
			return (mask & n) == 0;
		case 2:
			if ((op & 15) == 2)			// mov.l Rm,@Rn
				return (mask & n) == 0;
			if ((op & 15) == 8 && n == m)	// tst Rn,Rn
				return true;
			break;
		case 5:	// mov.l @(disp,Rm),Rn
			if (mask & m)
				return false;
			mask &= ~n;
			return true;
		case 6:	// mov.l @Rm,Rn, mov Rm,Rn
			if ((op & 15) != 2 && (op & 15) != 3)
				break;
			if (mask & m)
				return false;
			mask &= ~n;
			return true;
		case 7:	// add #imm,Rn
			return (mask & n) == 0 || (s8)op > 0;
		case 8:	// conditional branches
			if (((op >> 8) & 15) >= 9)
				return true;
			break;
		case 9:		// mov.w @(disp,PC),Rn
		case 0xd:	// mov.l @(disp,PC),Rn
		case 0xe:	// mov #imm,Rn
			mask &= ~n;
			return true;
		case 0xa:	// bra
		case 0xb:	// bsr
			return true;
		case 0:
			if (op == 0x000b || op == 0x0009)	// rts, nop
				return true;
			break;
		}
		return (mask & (n | m | 1)) == 0;
	}

	// After an instruction that read the counter
	bool afterRead(u16 op)
	{
		if ((op & 0xf00f) != 0x6002 && (op >> 12) != 5)
			return false;
		mask |= 1 << ((op >> 8) & 15);
		return true;
	}

	bool any() const { return mask != 0; }

private:
	u32 mask = 0;
};

// End the time slices as the main loop does. Returns false if an interrupt starts
static bool finishSlices()
{
	while (Sh4cntx.cycle_counter <= 0)
	{
		Sh4cntx.cycle_counter += SH4_TIMESLICE;
		if (UpdateSystem_INTC())
			return false;
	}
	return true;
}

struct Block
{
	u32 vaddr = 1;
	u32 paddr;
	const void *code;
	u32 size;
	int cycles;
};
static std::array<Block, 1024> blocks;	// bm_GetBlock is slow

// Returns nullptr if this address isn't compiled, or if a round with this code can't be recorded
static const Block *getBlock(u32 vaddr, u32 paddr)
{
	const void *code = p_sh4rcb->fpcb[(paddr >> 1) & FPCB_MASK];
	Block& block = blocks[(paddr >> 1) % blocks.size()];
	if (block.vaddr == vaddr && block.paddr == paddr && block.code == code)
		return &block;
	const RuntimeBlockInfoPtr info = bm_GetBlock(paddr);
	if (info == nullptr || info->vaddr != vaddr || info->temp_block)
		return nullptr;
	for (u32 i = 0; i < info->sh4_code_size; i += 2)
	{
		const u16 op = *(u16 *)&mem_b[(paddr + i) & RAM_MASK];
		if ((op >> 12) == 0xf				// fpu
				|| (op >> 8) == 0xc3		// trapa
				|| (op & 0xf0ff) == 0x0083	// pref
				|| op == 0x001b				// sleep
				|| op == 0x0038)			// ldtlb
			return nullptr;
	}
	block = { vaddr, paddr, code, info->sh4_code_size, (int)info->guest_cycles };
	return &block;
}

// Run instructions until the cpu is again in its initial state, with the scheduled events at their usual time.
// Always leaves the cpu at the start of a block.
static bool recordRound(Loop& loop)
{
	Sh4Context& ctx = Sh4cntx;

	recorder.start(&loop);
	loop.state.get();
	loop.cycles = 0;
	loop.usesTicks = false;
	int cycleCounter = ctx.cycle_counter;
	const auto addCycles = [&](int cycles) {
		loop.cycles += cycles;
		cycleCounter -= cycles;
	};
	CounterRegs counterRegs;
	bool closed = false;
	loop.opcodes = 0;
	budget -= 100;	// besides the instructions

	handlers.install();
	Sh4Interpreter::Instance = Sh4Recompiler::Instance;	// runs the delay slots
	while (loop.cycles < MaxCycles && loop.opcodes < MaxOpcodes && !recorder.failed && !closed)
	{
		const u32 start = ctx.pc;
		if (start == GetTickCountCall && settings.content.windowsCE && mmu::enabled())
		{
#ifdef USE_WINCE_HACK
			const u32 ticks = currentTicks();
			if (loop.usesTicks && loop.ticks != ticks)
				recorder.failed = true;
			loop.usesTicks = true;
			loop.ticks = ticks;
			if (counterRegs.any())
				recorder.failed = true;
			ctx.r[0] = ticks;
			ctx.pc = ctx.pr;
			addCycles(100);
			// Continues with the next block
#else
			break;
#endif
		}
		else if (start & 1)
		{
			// Other system call. Leave alone those that the block manager answers
			if (!settings.content.windowsCE || !mmu::enabled() || counterRegs.any()
					|| start == 0xfffffd05 || start == 0xfffffded || start == 0xffff0001)
				break;
			Do_Exception(start, Sh4Ex_AddressErrorRead);
			// Continues with the block of the exception handler
		}
		const u32 vaddr = ctx.pc;
		u32 paddr = vaddr;
		if (mmu::enabled() && mmu::translateInstruction(vaddr, paddr) != MmuError::NONE)
			break;
		if (!IsOnRam(paddr))
			break;
		const Block *block = getBlock(vaddr, paddr);
		if (block == nullptr)
			break;
		const u32 size = block->size;
		addCycles(block->cycles);

		while (true)
		{
			const u32 pc = ctx.pc;
			const u32 rb = ctx.sr.RB;
			u16 op = *(u16 *)&mem_b[(paddr + pc - vaddr) & RAM_MASK];
			const u16 firstOp = op;
			const bool delayed = isBranchWithDelay(op);
			if (!loop.counters.empty())
			{
				if (!counterRegs.before(op))
					recorder.failed = true;
				if (delayed)
				{
					op = *(u16 *)&mem_b[(paddr + pc - vaddr + 2) & RAM_MASK];
					if (!counterRegs.before(op))
						recorder.failed = true;
				}
			}
			recorder.access<MMU_TT_IREAD>(pc, 2);
			ctx.pc = pc + 2;
			try {
				OpPtr[firstOp](&ctx, firstOp);
			} catch (const SH4ThrownException& ex) {
				Do_Exception(ex.epc, ex.expEvn);
				addCycles(5);
				recorder.failed = true;
				break;
			}
			loop.opcodes++;
			budget--;
			if (recorder.counterRead)
			{
				if (!counterRegs.afterRead(op))
					recorder.failed = true;
				recorder.counterRead = false;
			}
			if (rb != ctx.sr.RB && counterRegs.any())
				recorder.failed = true;
			if (delayed || ctx.pc != pc + 2 || ctx.pc - vaddr >= size)
				break;
		}
		ctx.cycle_counter = cycleCounter;
		const bool interrupted = !finishSlices();
		cycleCounter = ctx.cycle_counter;
		if (interrupted || !ctx.CpuRunning)
			break;
		if (ctx.pc == loop.state.regs[34])
		{
			CpuState now;
			now.get();
			closed = now == loop.state;
		}
	}
	Sh4Interpreter::Instance = nullptr;
	handlers.restore();
	ctx.cycle_counter = cycleCounter;

	return closed && !recorder.failed && !counterRegs.any() && loop.cycles > 0;
}

// Words that the round changed go to the counters
static bool findCounters(Loop& loop)
{
	auto it = loop.words.begin();
	for (const Word& word : loop.words)
	{
		const u32 value = *word.host;
		if (value == word.value) {
			*it++ = word;
			continue;
		}
		const u32 step = value - word.value;
		if (loop.counters.size() == MaxCounters || step > 16 || (s32)word.value <= 0)
			return false;
		loop.counters.push_back({ word, step });
	}
	loop.words.erase(it, loop.words.end());

	return true;
}

static bool record(Loop& loop)
{
	loop.words.clear();
	loop.counters.clear();
	loop.pages.clear();
	if (!recordRound(loop) || !findCounters(loop))
		return false;
	if (loop.counters.empty())
		return true;
	// Do another round to see what depends on the counters
	const std::vector<Counter> counters = loop.counters;
	const int cycles = loop.cycles;
	loop.words.clear();
	loop.pages.clear();
	if (!recordRound(loop) || loop.cycles != cycles)
		return false;
	loop.counters.clear();
	if (!findCounters(loop) || loop.counters.size() != counters.size())
		return false;
	for (const Counter& counter : counters)
	{
		bool found = false;
		for (const Counter& other : loop.counters)
			found = found || (other.word.addr == counter.word.addr && other.step == counter.step);
		if (!found)
			return false;
	}
	return true;
}

// Is the next round of this loop the same as the recorded one?
static bool isSameRound(const Loop& loop)
{
	CpuState state;
	state.get();
	if (!(state == loop.state))
		return false;
	for (const Word& word : loop.words)
		if (*word.host != word.value)
			return false;
	for (const Page& page : loop.pages)
	{
		u32 paddr;
		if (!mmu::WinCEMMU::cachedLookup(page.vaddr, page.asid, paddr) || paddr != page.paddr)
			return false;
	}
	return !loop.usesTicks || loop.ticks == currentTicks();
}

// Advance the clock by the rounds until the next event, which happens at the end of the last one.
// Returns true if the event didn't start an interrupt.
static bool skip(Loop& loop)
{
	Sh4Context& ctx = Sh4cntx;
	s64 available = std::max(ctx.sh4_sched_next, 0);
	if (loop.usesTicks)
	{
		const u64 change = ((u64)loop.ticks + 1) * SH4_MAIN_CLOCK / 1000;
		available = std::min<s64>(available, (s64)(change - sh4_sched_now64()));
	}
	const int rounds = (int)(available / loop.cycles) + 1;
	for (const Counter& counter : loop.counters)
		if ((u64)*counter.word.host + (u64)counter.step * (rounds + 1) > 0x7fffffff || (s32)*counter.word.host <= 0)
			return false;
	for (const Counter& counter : loop.counters)
		WriteMem32_nommu(counter.word.addr | 0x80000000, *counter.word.host + counter.step * rounds);
	budget = std::min(budget + (s64)loop.opcodes * rounds / 10 - 20, MaxBudget);
	const int cycles = rounds * loop.cycles;
	skippedCycles += cycles;
	const int slicesBefore = std::min(cycles, std::max(ctx.sh4_sched_next, 0)) / SH4_TIMESLICE;
	ctx.sh4_sched_next -= slicesBefore * SH4_TIMESLICE;
	ctx.cycle_counter -= cycles - slicesBefore * SH4_TIMESLICE;

	return finishSlices();
}

static u64 hashRegs()
{
	const Sh4Context& ctx = Sh4cntx;
	u64 hash = ctx.pr;
	const u64 *regs = (const u64 *)ctx.r;
	for (int i = 0; i < 8; i++)
		hash = (hash ^ regs[i]) * 0x9E3779B97F4A7C15ull + (hash >> 29);
	return hash;
}

// Returns true if rounds were skipped
static bool skipRounds(Candidate& candidate)
{
	bool skipped = false;
	// An event can reset the recompiler, hence the loops
	while (candidate.loop != nullptr && Sh4cntx.CpuRunning && !isInterruptWaiting() && isSameRound(*candidate.loop))
	{
		skipped = true;
		lastSkip = slices;
		if (!skip(*candidate.loop))
			break;
	}
	return skipped;
}

void updateSystem()
{
	if (UpdateSystem_INTC())
		return;
	slices++;
	if (slices % 8 == 0)
		budget = std::min(budget + 1, MaxBudget);
	else if (slices - lastSkip > 5'000)
		// Not waiting: look less often
		return;
	const u32 pc = Sh4cntx.pc;
	Candidate& candidate = candidates[((pc >> 1) ^ (pc >> 9)) % candidates.size()];
	if (candidate.pc != pc)
	{
		// Keep a known loop for some time
		if (candidate.loop != nullptr && slices - candidate.lastSeen < 10'000)
			return;
		candidate.pc = pc;
		candidate.hits = 0;
		candidate.lastSeen = slices;
		candidate.loop.reset();
		return;
	}
	Failure& failure = failures[(pc >> 1) % failures.size()];
	if (failure.pc == pc && (s32)(slices - failure.retryAt) < 0)
		return;
	const u64 hash = hashRegs();
	if (candidate.hash != hash)
	{
		candidate.hash = hash;
		candidate.hits = 0;
		candidate.lastSeen = slices;
		candidate.loop.reset();
		return;
	}
	if (slices - candidate.lastSeen > 256)
		candidate.hits = 0;
	candidate.lastSeen = slices;
	if (!Sh4cntx.CpuRunning || isInterruptWaiting())
		return;
	if (skipRounds(candidate))
		return;
	if (mmu::enabled() && !settings.content.windowsCE)
		return;
	if (++candidate.hits < 2 || budget <= 0 || ggpo::active())
		return;
	candidate.loop = std::make_unique<Loop>();
	const bool recorded = record(*candidate.loop);
	if (recorded)
	{
		if (failure.pc == pc)
			failure = {};
	}
	else
	{
		candidate.loop.reset();
		if (failure.pc != pc)
			failure = { pc, 0, 4 };
		failure.delay = std::min(failure.delay * 4, 262144u);
		failure.retryAt = slices + failure.delay;
	}
	if (finishSlices() && recorded)
		skipRounds(candidate);
}

u64 getSkippedCycles() {
	return skippedCycles;
}

void reset()
{
	for (Candidate& candidate : candidates)
		candidate = {};
	blocks.fill({});
	failures.fill({});
	budget = 0;
	lastSkip = slices - 10'000;
}

}
#endif
