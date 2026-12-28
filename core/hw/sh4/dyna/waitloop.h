#pragma once
#include "types.h"

// Skips the rounds of loops in which a game only waits.
//
// Such a loop ends when an interrupt handler or a DMA changes something, and these only run at scheduled events.
// One round is run with the interpreter, which notes all the memory it uses. If the registers and this memory are
// then what they were before, each following round does the same thing until the next event,
// so the clock can go straight to the end of the round in which it comes.
namespace waitloop
{

#if FEAT_SHREC == DYNAREC_JIT && HOST_CPU == CPU_X64
// Called by the recompiler's main loop at the end of each time slice. Same as UpdateSystem_INTC, then skips.
void updateSystem();
// Forgets all loops
void reset();
// Emulated time skipped so far
u64 getSkippedCycles();
#else
static inline void reset() {}
#endif

}
