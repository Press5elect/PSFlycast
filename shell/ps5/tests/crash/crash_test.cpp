/*
	PSFlyCast - the crash report (ps5_diag.cpp's signal handler) on a PC. Each run of this program
	is one crash; run.sh runs it once for each case and reads the boot log it leaves. Modelled on
	PSSwanStation's tests/crash (Press5elect), where eight threads fault at the same moment.

	crash_test <case> <log folder>
	  eight        eight named threads fault at once: one report, by one of them, then the end
	  nested-segv  the report faults (SIGSEGV again) in the thread writing it: the end, not a hang
	  nested-ill   the report faults with another signal (SIGILL): the handler ends it at once
	  in-malloc    a thread faults inside malloc, holding malloc's lock: the report still comes
	  memory       the log kept in memory (Settings > System > Logs): the crash writes it out
	  terminate    an exception nobody catches: its type in the log, then the report of SIGABRT
	  stuck        the report blocks for ever (its last step, as a log on a drive gone would) and
	               another thread faults meanwhile: that one ends the title after its wait, not a hang
	  slow         the report's first 11 writes take 1.3 s each (a slow share or USB drive), and
	               another thread faults meanwhile: it waits while the report gets on, so the
	               report is whole (CRASH_TEST_NESTED=slow)

	Every allocation is watched (malloc and the rest are replaced here, the C library's are behind
	them): one made by a thread after it faulted ends the program with status 42, which run.sh
	reports. The console's names ps5_diag.cpp asks for are stubbed.

	Copyright 2026 Press5elect and the PSFlyCast contributors
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "ps5_diag.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <pthread.h>
#include <stdexcept>
#include <sys/syscall.h>
#include <unistd.h>

// ---- allocations, watched

namespace
{
// Set by a thread just before it faults: from then on it is in the crash handler.
__thread bool faulted;
// Taken by malloc for the in-malloc case: a handler that allocated would wait for it for ever.
std::atomic<bool> mallocLock{false};
std::atomic<bool> faultInMalloc{false};
// The slow case: how many writes of the faulted thread are still to be slow.
std::atomic<int> slowWrites{0};

using MallocFn = void *(*)(size_t);
using FreeFn = void (*)(void *);
using CallocFn = void *(*)(size_t, size_t);
using ReallocFn = void *(*)(void *, size_t);
using MemalignFn = void *(*)(size_t, size_t);
using PosixMemalignFn = int (*)(void **, size_t, size_t);
MallocFn realMalloc;
FreeFn realFree;
CallocFn realCalloc;
ReallocFn realRealloc;
MemalignFn realMemalign;
PosixMemalignFn realPosixMemalign;

// What dlsym asks for while the real functions are being found.
alignas(16) char early[65536];
size_t earlyUsed;

bool isEarly(void *p)
{
	return p >= early && p < early + sizeof(early);
}

void *earlyAlloc(size_t n)
{
	n = (n + 15) & ~size_t(15);
	if (earlyUsed + n > sizeof(early))
		_exit(43);
	void *p = early + earlyUsed;
	earlyUsed += n;
	return p;
}

void findReal()
{
	static bool finding;
	if (realMalloc != nullptr || finding)
		return;
	finding = true;
	realMalloc = (MallocFn)dlsym(RTLD_NEXT, "malloc");
	realFree = (FreeFn)dlsym(RTLD_NEXT, "free");
	realCalloc = (CallocFn)dlsym(RTLD_NEXT, "calloc");
	realRealloc = (ReallocFn)dlsym(RTLD_NEXT, "realloc");
	realMemalign = (MemalignFn)dlsym(RTLD_NEXT, "memalign");
	realPosixMemalign = (PosixMemalignFn)dlsym(RTLD_NEXT, "posix_memalign");
	finding = false;
}

// A fault at an address no page has (not null: UBSan would stop at a null store first), with this
// thread marked as faulted first.
[[gnu::noinline]] void segv(uintptr_t address)
{
	faulted = true;
	std::atomic_signal_fence(std::memory_order_seq_cst);
	*reinterpret_cast<volatile int *>(address) = 1;
}

void watched()
{
	if (faulted)
	{
		static const char said[] = "crash_test: an allocation in the crash handler\n";
		(void)!write(2, said, sizeof(said) - 1);
		_exit(42);
	}
}
} // namespace

extern "C"
{
// Every write (the crash report's too) passes here: in the slow case, a faulted thread's are slowed.
ssize_t write(int fd, const void *data, size_t n)
{
	if (faulted && slowWrites.load() > 0)
	{
		slowWrites--;
		usleep(1300000);
	}
	return syscall(SYS_write, fd, data, n);
}

void *malloc(size_t n)
{
	watched();
	findReal();
	if (realMalloc == nullptr)
		return earlyAlloc(n);
	if (faultInMalloc.load() && !faulted)
	{
		// The fault happens with malloc's lock held, as a heap gone bad would make it.
		mallocLock = true;
		segv(24);
	}
	// Another thread waits for the lock the faulting one holds, for ever.
	while (mallocLock.load() && !faulted)
		;
	return realMalloc(n);
}
void free(void *p)
{
	if (p == nullptr || isEarly(p))
		return;
	watched();
	findReal();
	realFree(p);
}
void *calloc(size_t count, size_t n)
{
	watched();
	findReal();
	if (realCalloc == nullptr)
	{
		void *p = earlyAlloc(count * n);
		memset(p, 0, count * n);
		return p;
	}
	return realCalloc(count, n);
}
void *realloc(void *p, size_t n)
{
	watched();
	findReal();
	if (isEarly(p))
	{
		void *q = malloc(n);
		memcpy(q, p, n);
		return q;
	}
	return realRealloc(p, n);
}
void *memalign(size_t alignment, size_t n)
{
	watched();
	findReal();
	return realMemalign(alignment, n);
}
void *aligned_alloc(size_t alignment, size_t n)
{
	return memalign(alignment, n);
}
int posix_memalign(void **out, size_t alignment, size_t n)
{
	watched();
	findReal();
	return realPosixMemalign(out, alignment, n);
}

// ---- the console's names ps5_diag.cpp asks for

// The nested cases (CRASH_TEST_NESTED segv or ill) fault again in the handler, on the thread whose
// report it is: before its first line (CRASH_TEST_WHERE=early: the flexible memory is asked for
// first) or once the report is written (late: the notification is sent last).
void faultAgain(const char *where)
{
	static const char *nested = getenv("CRASH_TEST_NESTED");
	static const char *when = getenv("CRASH_TEST_WHERE");
	if (!faulted || nested == nullptr || when == nullptr || strcmp(when, where) != 0)
		return;
	if (strcmp(nested, "segv") == 0)
		segv(32);
	if (strcmp(nested, "ill") == 0)
		__builtin_trap();	// ud2: SIGILL
	if (strcmp(nested, "hang") == 0)
		for (;;)
			pause();
}

int sceKernelSendNotificationRequest(int, void *, size_t, int)
{
	faultAgain("late");
	return 0;
}
int sceKernelAvailableFlexibleMemorySize(size_t *size)
{
	faultAgain("early");
	*size = 256u << 20;
	return 0;
}
int64_t sceKernelGetDirectMemorySize(void)
{
	return 0;
}
int32_t sceKernelAvailableDirectMemorySize(int64_t, int64_t, size_t, int64_t *, size_t *)
{
	return -1;
}
}

namespace
{
pthread_barrier_t together;

void *worker(void *argument)
{
	const int n = (int)(intptr_t)argument;
	char name[32];
	snprintf(name, sizeof(name), "worker-%d", n);
	ps5::diag::nameThread(name);
	ps5::diag::noteStack();
	pthread_barrier_wait(&together);
	segv(64 + 8 * (uintptr_t)n);
	return nullptr;
}

void fault(const char *name)
{
	ps5::diag::nameThread(name);
	segv(40);
}

void *inMalloc(void *)
{
	ps5::diag::nameThread("allocator");
	ps5::diag::noteStack();
	faultInMalloc = true;
	void *volatile p = malloc(64);	// volatile: the pair is not optimised away
	free(p);
	return nullptr;
}
} // namespace

int main(int argc, char **argv)
{
	if (argc != 3)
	{
		fprintf(stderr, "crash_test eight|nested-segv|nested-ill|in-malloc|memory|terminate <log folder>\n");
		return 2;
	}
	const std::string what = argv[1], dir = argv[2];
	ps5::diag::configure(true, 0, what == "memory");
	ps5::diag::mark("before the log is open");
	if (!ps5::diag::open(dir))
		return 3;
	ps5::diag::installCrashHandler();
	ps5::diag::showNotifications(true);	// the report's last step sends one
	faultAgain("");						// its settings read before any fault
	ps5::diag::nameThread("main");
	ps5::diag::mark("the crash test: %s", what.c_str());
	ps5::diag::flush();
	if (what == "eight")
	{
		pthread_barrier_init(&together, nullptr, 8);
		pthread_t threads[8];
		for (int i = 0; i < 8; i++)
			pthread_create(&threads[i], nullptr, worker, (void *)(intptr_t)i);
		for (pthread_t t : threads)
			pthread_join(t, nullptr);
	}
	else if (what == "nested-segv" || what == "nested-ill" || what == "memory")
		fault("faulting-thread");
	else if (what == "in-malloc")
	{
		pthread_t t;
		pthread_create(&t, nullptr, inMalloc, nullptr);
		pthread_join(t, nullptr);
	}
	else if (what == "stuck")
	{
		// One thread's report blocks at its end (CRASH_TEST_NESTED=hang); this one faults a second
		// later, and waits for it.
		pthread_t t;
		pthread_create(&t, nullptr, [](void *) -> void * { fault("first"); return nullptr; }, nullptr);
		sleep(1);
		fault("second");
	}
	else if (what == "slow")
	{
		// The first thread's report writes slowly for 14 s; this one faults a second later and
		// waits for it all the same: the report gets on.
		slowWrites = 11;
		pthread_t t;
		pthread_create(&t, nullptr, [](void *) -> void * { fault("first"); return nullptr; }, nullptr);
		sleep(1);
		fault("second");
	}
	else if (what == "terminate")
		throw std::runtime_error("nobody catches this");
	fprintf(stderr, "crash_test: still running after the crash\n");
	return 4;
}
