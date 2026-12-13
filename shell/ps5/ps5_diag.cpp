/*
	PSFlyCast - start-up record and crash report.

	Copyright 2026 Press5elect and the PSFlyCast contributors
	SPDX-License-Identifier: GPL-2.0-or-later

	The console only says that a title stopped, not where. This file writes
	what the next run needs to fix it, in the title's own folder:

	- every start-up step, as a line written straight to the file;
	- on a fatal signal, the faulting instruction as an offset in eboot.bin
	  (shell/ps5/symbolize.sh turns it into a function), the registers, the
	  return addresses on the stack and the last step reached - the approach
	  of PS5 RetroArch's src/crash_report.cpp;
	- on std::terminate, the exception that was not caught.

	The machine context is the console's: the payload SDK fork's ucontext_t
	places uc_mcontext where the console does (ps5platform/context.h).
*/
#include "ps5_diag.h"

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <exception>
#include <initializer_list>
#include <typeinfo>

#include <cxxabi.h>
#include <fcntl.h>
#include <atomic>
#include <mutex>
#include <pthread.h>
#include <pthread_np.h>
#include <sys/stat.h>
#include <ucontext.h>
#include <unistd.h>

#include <ps5platform/context.h>

extern "C"
{
int sceKernelSendNotificationRequest(int, void *, size_t, int);
int sceKernelAvailableFlexibleMemorySize(size_t *size);
int64_t sceKernelGetDirectMemorySize(void);
int32_t sceKernelAvailableDirectMemorySize(int64_t searchStart, int64_t searchEnd, size_t alignment, int64_t *start,
		size_t *size);
// shell/ps5/runtime/ps5-title.ld
extern char __ps5_text_start[];
extern char __ps5_text_end[];
}

namespace ps5::diag
{
namespace
{
int logFd = -1;
std::string path;
bool logsOn = true;						// configure(): off, nothing is written
volatile int syncEvery = 15;			// seconds between syncs; 0: only at the end
volatile long long fastUntil;			// CLOCK_MONOTONIC second until which it is every 2 s
// Marks made before the file is open, written when it opens.
char early[8192];
size_t earlyUsed;
// Kept in memory (configure's inMemory): the log's folder, and the lines, for keep() or a crash
// to write. The first MemHead bytes (the start, the settings, the first game) are kept whole;
// past MEM the rest is a ring of the latest lines, and what fell out of it is said where it was.
volatile bool memoryMode;				// lines go to mem, no file yet
std::string memoryDir;
constexpr size_t MEM = size_t(8) << 20, MemHead = size_t(512) << 10;
char mem[MEM];
size_t memHeadUsed;						// bytes of the head
size_t memTailStart, memTailLength;		// the ring after the head: the oldest byte, and how many
unsigned long long memDropped;			// bytes that fell out of the ring
pthread_mutex_t memLock = PTHREAD_MUTEX_INITIALIZER;

void memPut(const char *text, size_t length)
{
	pthread_mutex_lock(&memLock);
	const size_t head = std::min(length, MemHead - memHeadUsed);
	memcpy(mem + memHeadUsed, text, head);
	memHeadUsed += head;
	text += head;
	length -= head;
	const size_t tailRoom = MEM - MemHead;
	if (length > tailRoom)
	{
		memDropped += length - tailRoom;
		text += length - tailRoom;
		length = tailRoom;
	}
	for (size_t done = 0; done < length;)
	{
		if (memTailLength == tailRoom)
		{
			// Full: the oldest byte gives way.
			memTailStart = (memTailStart + 1) % tailRoom;
			memTailLength--;
			memDropped++;
		}
		const size_t at = (memTailStart + memTailLength) % tailRoom;
		const size_t k = std::min({ length - done, tailRoom - at, tailRoom - memTailLength });
		memcpy(mem + MemHead + at, text + done, k);
		memTailLength += k;
		done += k;
	}
	pthread_mutex_unlock(&memLock);
}

// What memory holds, into fd, oldest first. From keep() under memLock, or from a signal handler
// that got it.
void memWriteOut(int fd)
{
	auto put = [fd](const char *p, size_t n) {
		while (n > 0)
		{
			const ssize_t w = write(fd, p, n);
			if (w <= 0)
				return;
			p += w;
			n -= (size_t)w;
		}
	};
	put(mem, memHeadUsed);
	if (memDropped)
	{
		char note[96];
		const int k = snprintf(note, sizeof(note), "[log: %llu bytes of lines left out here: kept in memory, it was full]\n",
				memDropped);
		if (k > 0)
			put(note, (size_t)k);
	}
	const size_t tailRoom = MEM - MemHead;
	const size_t first = std::min(memTailLength, tailRoom - memTailStart);
	put(mem + MemHead + memTailStart, first);
	put(mem + MemHead, memTailLength - first);
}
// The last mark, for the crash report.
char lastMark[256] = "(none)";
timespec startTime;

// eboot.bin's load address: .text starts 16 bytes into the image.
uintptr_t imageBase()
{
	return reinterpret_cast<uintptr_t>(__ps5_text_start) - 0x10;
}

bool inText(uintptr_t address)
{
	return address >= reinterpret_cast<uintptr_t>(__ps5_text_start)
			&& address < reinterpret_cast<uintptr_t>(__ps5_text_end);
}

void writeFile(const char *text, size_t length)
{
	while (length > 0)
	{
		const ssize_t n = write(logFd, text, length);
		if (n <= 0)
			return;
		text += n;
		length -= n;
	}
}

// The lines go through memory to a writer thread of their own, as OGBox 0.0.3 does it (OGBox by
// Press5elect): a line written straight to the file waits for the file system, and the emulator's
// thread writes the speed lines; on a slow drive or while the console throttles writes, the game
// stood still for it. Fixed storage, so that the crash report can empty it from a signal handler.
constexpr size_t RING = size_t(1) << 20;
char ring[RING];
size_t ringHead, ringLength;			// the oldest byte, and how many
unsigned long long ringDropped;
pthread_mutex_t ringLock = PTHREAD_MUTEX_INITIALIZER;
pthread_cond_t ringWake = PTHREAD_COND_INITIALIZER;
pthread_cond_t ringEmpty = PTHREAD_COND_INITIALIZER;
volatile bool writerUp;
bool writerBusy;						// a chunk taken out, being written
volatile bool crashing;					// the crash report writes to the file itself
// Counted up as the crash report gets on (each write done): a thread that crashes meanwhile waits
// while it moves (a slow share or USB drive), and gives up only when it stands still.
std::atomic<unsigned> reportProgress{0};

void ringPut(const char *text, size_t length)
{
	pthread_mutex_lock(&ringLock);
	if (ringLength + length > RING)
		ringDropped += length;
	else
	{
		size_t at = (ringHead + ringLength) % RING;
		for (size_t done = 0; done < length;)
		{
			const size_t k = std::min(length - done, RING - at);
			memcpy(ring + at, text + done, k);
			done += k;
			at = (at + k) % RING;
		}
		ringLength += length;
	}
	pthread_cond_signal(&ringWake);
	pthread_mutex_unlock(&ringLock);
}

// The ring into the file; the caller holds the lock, released while it writes.
void ringWriteOut()
{
	static char chunk[64 * 1024];
	while (ringLength)
	{
		const size_t n = std::min({ ringLength, sizeof(chunk), RING - ringHead });
		memcpy(chunk, ring + ringHead, n);
		ringHead = (ringHead + n) % RING;
		ringLength -= n;
		writerBusy = true;
		pthread_mutex_unlock(&ringLock);
		writeFile(chunk, n);
		pthread_mutex_lock(&ringLock);
		writerBusy = false;
	}
	if (ringDropped)
	{
		char note[96];
		const int k = snprintf(note, sizeof(note), "[log: %llu bytes of lines dropped: the file system was slow]\n",
				ringDropped);
		ringDropped = 0;
		pthread_mutex_unlock(&ringLock);
		if (k > 0)
			writeFile(note, (size_t)k);
		pthread_mutex_lock(&ringLock);
	}
	pthread_cond_broadcast(&ringEmpty);
}

void *writerMain(void *)
{
	pthread_set_name_np(pthread_self(), "psflycast-log");
	nameThread("psflycast-log");
	timespec lastSync;
	clock_gettime(CLOCK_MONOTONIC, &lastSync);
	pthread_mutex_lock(&ringLock);
	for (;;)
	{
		if (ringLength == 0)
		{
			timespec until;
			clock_gettime(CLOCK_REALTIME, &until);
			until.tv_nsec += 100 * 1000000L;
			if (until.tv_nsec >= 1000000000L)
			{
				until.tv_sec++;
				until.tv_nsec -= 1000000000L;
			}
			pthread_cond_timedwait(&ringWake, &ringLock, &until);
		}
		ringWriteOut();
		// On the drive as often as Settings > System > Logs says, here, out of every other
		// thread's way: a console that stops outright loses what the cache held, and the log is
		// what says what happened. Every 2 s while a start or a game's first moments last;
		// each sync is a write the drive makes for a few lines, so the rest of the time it is
		// less often (or only at the end).
		timespec now;
		clock_gettime(CLOCK_MONOTONIC, &now);
		const int every = now.tv_sec < fastUntil ? 2 : syncEvery;
		if (every > 0 && now.tv_sec - lastSync.tv_sec >= every)
		{
			lastSync = now;
			pthread_mutex_unlock(&ringLock);
			fsync(logFd);
			pthread_mutex_lock(&ringLock);
		}
	}
	return nullptr;
}

void writeAll(const char *text, size_t length)
{
	if (!logsOn)
		return;
	if (logFd < 0 && memoryMode && !memoryDir.empty())
	{
		// A crash whose report could not take the memory's lock (keepForCrash): its lines are
		// dropped rather than waited for.
		if (crashing)
			return;
		memPut(text, length);
		return;
	}
	if (logFd < 0)
	{
		const size_t room = sizeof(early) - earlyUsed;
		const size_t n = length < room ? length : room;
		memcpy(early + earlyUsed, text, n);
		earlyUsed += n;
		return;
	}
	if (writerUp && !crashing)
		ringPut(text, length);
	else
		writeFile(text, length);
	if (crashing)
		reportProgress.fetch_add(1, std::memory_order_relaxed);
}

// The crash report's: what the ring holds into the file before the report's own lines, unless
// another thread holds the ring (a signal handler can't wait for it).
void drainForCrash()
{
	if (logFd < 0 || pthread_mutex_trylock(&ringLock) != 0)
		return;
	while (ringLength)
	{
		const size_t n = std::min(ringLength, RING - ringHead);
		writeFile(ring + ringHead, n);
		reportProgress.fetch_add(1, std::memory_order_relaxed);
		ringHead = (ringHead + n) % RING;
		ringLength -= n;
	}
	pthread_mutex_unlock(&ringLock);
}

// Thread names, for the crash report (nameThread). A slot is claimed with a compare-and-swap and
// read without a lock from the signal handler.
struct NamedThread
{
	std::atomic<pthread_t> thread{};
	char name[32];
};
NamedThread named[64];

const char *nameOf(pthread_t thread)
{
	for (const NamedThread& slot : named)
		if (slot.thread.load(std::memory_order_acquire) == thread)
			return slot.name[0] != 0 ? slot.name : nullptr;
	return nullptr;
}

// Threads' stacks, for the crash report (noteStack): its handler may not call pthread_attr_get_np,
// which may allocate. A slot is claimed by its own thread and read by its own thread's handler.
struct ThreadStack
{
	std::atomic<pthread_t> thread{};
	std::atomic<uintptr_t> low{0}, high{0};
};
ThreadStack stacks[256];

// The calling thread's stack, as noteStack kept it; false when not kept.
bool stackOf(pthread_t thread, uintptr_t& low, uintptr_t& high)
{
	for (const ThreadStack& slot : stacks)
		if (slot.thread.load(std::memory_order_acquire) == thread)
		{
			low = slot.low.load(std::memory_order_relaxed);
			high = slot.high.load(std::memory_order_relaxed);
			return high > low;
		}
	return false;
}

// Signal-safe enough: snprintf into a stack buffer and write().
void writef(const char *format, ...) __attribute__((format(printf, 1, 2)));
void writef(const char *format, ...)
{
	char line[512];
	va_list args;
	va_start(args, format);
	const int n = vsnprintf(line, sizeof(line), format, args);
	va_end(args);
	if (n > 0)
		writeAll(line, (size_t)n < sizeof(line) ? (size_t)n : sizeof(line) - 1);
}

// Whether notices show in the console's corner; they are lines of the boot
// log either way.
volatile bool notices = false;

void sendNotification(const char *text)
{
	if (!notices)
		return;
	struct
	{
		char useless[45];
		char message[3075];
	} request;
	memset(&request, 0, sizeof(request));
	strncpy(request.message, text, sizeof(request.message) - 1);
	sceKernelSendNotificationRequest(0, &request, sizeof(request), 0);
}

void rotate(const std::string& dir);
void report(int signal, siginfo_t *info, void *contextPointer);

// A crash with the log kept in memory: the file is made here, in the signal handler (open, rename
// and write are system calls), and what memory holds goes first. The lock is only tried: a thread
// that crashed while putting a line keeps it, and its lines are then lost, not the report.
void keepForCrash(const char *why)
{
	if (!memoryMode || logFd >= 0 || memoryDir.empty())
		return;
	if (pthread_mutex_trylock(&memLock) != 0)
		return;
	char file[512];
	snprintf(file, sizeof(file), "%s/flycast-boot.log", memoryDir.c_str());
	char one[512], two[512];
	snprintf(one, sizeof(one), "%s/flycast-boot.1.log", memoryDir.c_str());
	snprintf(two, sizeof(two), "%s/flycast-boot.2.log", memoryDir.c_str());
	rename(one, two);
	rename(file, one);
	const int fd = ::open(file, O_WRONLY | O_CREAT | O_TRUNC | O_APPEND, 0666);
	if (fd >= 0)
	{
		fchmod(fd, 0666);
		char note[160];
		const int k = snprintf(note, sizeof(note), "[log: kept in memory until now; written because %s]\n", why);
		if (k > 0)
			(void)!write(fd, note, (size_t)k);
		memWriteOut(fd);
		reportProgress.fetch_add(1, std::memory_order_relaxed);
		logFd = fd;
		memoryMode = false;
	}
	pthread_mutex_unlock(&memLock);
}

void report(int signal, siginfo_t *info, void *contextPointer)
{
	const ucontext_t *context = static_cast<const ucontext_t *>(contextPointer);
	// SIGTERM is the console ending the title (its close request, or closed from the PS menu):
	// one line, not a crash, and a log kept in memory stays there.
	if (signal == SIGTERM)
	{
		// Straight to the file, as the crash report writes (a lock this thread may hold is never
		// waited for); kept in memory, nothing.
		if (!memoryMode && logFd >= 0)
		{
			crashing = true;
			drainForCrash();
			writef("[%s] the console ended PSFlyCast (SIGTERM)\n", lastMark);
			fsync(logFd);
		}
		std::signal(signal, SIG_DFL);
		std::raise(signal);
		return;
	}
	// One report: the first thread to crash writes it. Another that crashes meanwhile waits
	// (the first ends the title); the same thread crashing again inside the report ends it now.
	// The wait has an end: a report that blocks (its log on a USB drive or a share gone) would
	// otherwise turn the crash into a hang. The waiting thread ends the title once the report has
	// not got on for 10 s (reportProgress), or after 60 s in all: a report that is still being
	// written to a slow share or drive is let finish.
	{
		static std::atomic<uintptr_t> owner{0};
		const uintptr_t self = (uintptr_t)pthread_self();
		uintptr_t none = 0;
		if (!owner.compare_exchange_strong(none, self))
		{
			if (none == self)
			{
				std::signal(signal, SIG_DFL);
				std::raise(signal);
				return;
			}
			unsigned seen = reportProgress.load(std::memory_order_relaxed);
			for (int waited = 0, still = 0; waited < 60 && still < 10; waited++)
			{
				sleep(1);
				const unsigned now = reportProgress.load(std::memory_order_relaxed);
				still = now == seen ? still + 1 : 0;
				seen = now;
			}
			std::signal(signal, SIG_DFL);
			std::raise(signal);
			return;
		}
	}
	keepForCrash(signal == SIGXCPU ? "the console's processor time limit ended PSFlyCast" : "of a crash");
	const mcontext_t& mc = context->uc_mcontext;
	const uintptr_t rip = mc.mc_rip;
	const uintptr_t rsp = mc.mc_rsp;
	const uintptr_t base = imageBase();
	size_t flexible = 0;
	sceKernelAvailableFlexibleMemorySize(&flexible);
	// The lines still in memory first, then the report straight to the file.
	crashing = true;
	drainForCrash();

	writef("\n=== CRASH: signal %d (%s) ===\n", signal,
			signal == SIGSEGV ? "SIGSEGV" : signal == SIGBUS ? "SIGBUS" : signal == SIGILL ? "SIGILL"
			: signal == SIGFPE ? "SIGFPE" : signal == SIGABRT ? "SIGABRT" : signal == SIGSYS ? "SIGSYS"
			: signal == SIGTRAP ? "SIGTRAP" : signal == SIGXCPU ? "SIGXCPU, the processor time limit" : "?");
	// The thread it happened on, by the name it was given (nameThread: psflycast-log, Flycast's
	// threads through os_SetThreadName, the graphics driver's).
	{
		const char *name = nameOf(pthread_self());
		writef("thread: %s\n", name != nullptr ? name : "(no name)");
	}
	writef("last step: %s\n", lastMark);
	writef("fault address: 0x%llx\n", (unsigned long long)(uintptr_t)info->si_addr);
	if (inText(rip))
		writef("rip: 0x%llx = eboot+0x%llx\n", (unsigned long long)rip, (unsigned long long)(rip - base));
	else
		writef("rip: 0x%llx (outside eboot.bin; eboot at 0x%llx)\n", (unsigned long long)rip,
				(unsigned long long)base);
	writef("rsp: 0x%llx  flexible memory free: %zu KiB\n", (unsigned long long)rsp, flexible >> 10);
	writef("rax=%llx rbx=%llx rcx=%llx rdx=%llx rsi=%llx rdi=%llx rbp=%llx\n",
			(unsigned long long)mc.mc_rax, (unsigned long long)mc.mc_rbx, (unsigned long long)mc.mc_rcx,
			(unsigned long long)mc.mc_rdx, (unsigned long long)mc.mc_rsi, (unsigned long long)mc.mc_rdi,
			(unsigned long long)mc.mc_rbp);
	writef("r8=%llx r9=%llx r10=%llx r11=%llx r12=%llx r13=%llx r14=%llx r15=%llx\n",
			(unsigned long long)mc.mc_r8, (unsigned long long)mc.mc_r9, (unsigned long long)mc.mc_r10,
			(unsigned long long)mc.mc_r11, (unsigned long long)mc.mc_r12, (unsigned long long)mc.mc_r13,
			(unsigned long long)mc.mc_r14, (unsigned long long)mc.mc_r15);

	// The return addresses: every stack word from rsp up that points into
	// eboot.bin's code (no frame pointers to follow).
	if (rsp >= 4096 && (rsp & 7) == 0)
	{
		// The stack's top as noteStack kept it (nothing here may allocate or lock); not kept, or
		// rsp not in it, only to the end of rsp's page, which is surely there.
		uintptr_t low = 0, top = 0;
		if (!stackOf(pthread_self(), low, top) || rsp < low || rsp >= top)
			top = (rsp | 4095) + 1;
		const uintptr_t end = top - rsp > 65536 ? rsp + 65536 : top;
		writeAll("stack (eboot offsets):", 22);
		int found = 0;
		for (uintptr_t at = rsp; at + 8 <= end && found < 64; at += 8)
		{
			const uintptr_t word = *reinterpret_cast<const uintptr_t *>(at);
			if (!inText(word))
				continue;
			writef(" %llx", (unsigned long long)(word - base));
			found++;
		}
		writeAll("\n", 1);
	}
	writeAll("=== end of crash report ===\n", 29);
	if (logFd >= 0)
		fsync(logFd);
	reportProgress.fetch_add(1, std::memory_order_relaxed);

	// What Flycast logged just before, if the thread that crashed is not
	// holding the stream.
	for (FILE *stream : { stdout, stderr })
		if (ftrylockfile(stream) == 0)
		{
			fflush(stream);
			funlockfile(stream);
		}
	if (logsOn)
		sendNotification("PSFlyCast stopped. Please send flycast-boot.log from its folder (Settings > System > Logs says where).");
	else
		sendNotification("PSFlyCast stopped. Logs are off (Settings > System > Logs).");
	std::signal(signal, SIG_DFL);
	std::raise(signal);
}

void onTerminate()
{
	const std::type_info *type = abi::__cxa_current_exception_type();
	if (type == nullptr)
	{
		mark("terminate: called with no exception");
	}
	else
	{
		int status = 0;
		char *name = abi::__cxa_demangle(type->name(), nullptr, nullptr, &status);
		const char *what = "";
		try {
			throw;
		} catch (const std::exception& e) {
			what = e.what();
		} catch (...) {
		}
		mark("terminate: uncaught exception %s: %s", status == 0 && name != nullptr ? name : type->name(), what);
		free(name);
	}
	std::abort();
}

void rotate(const std::string& dir)
{
	const std::string a = dir + "/flycast-boot.log";
	const std::string b = dir + "/flycast-boot.1.log";
	const std::string c = dir + "/flycast-boot.2.log";
	rename(b.c_str(), c.c_str());
	rename(a.c_str(), b.c_str());
}

} // namespace

void configure(bool enabled, int syncSeconds, bool inMemory)
{
	logsOn = enabled;
	syncEvery = syncSeconds < 0 ? 0 : syncSeconds;
	memoryMode = enabled && inMemory;
	if (!enabled)
		earlyUsed = 0;
}

bool inMemory()
{
	return memoryMode;
}

bool enabled()
{
	return logsOn;
}

void watch(int seconds)
{
	timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	const long long until = now.tv_sec + seconds;
	if (until > fastUntil)
		fastUntil = until;
}

bool open(const std::string& dir)
{
	if (!logsOn)
	{
		earlyUsed = 0;
		return false;
	}
	if (logFd >= 0)
		return true;
	if (memoryMode)
	{
		// No file: the lines so far into memory, and the folder for keep().
		memoryDir = dir;
		path.clear();
		memPut(early, earlyUsed);
		earlyUsed = 0;
		return true;
	}
	rotate(dir);
	const std::string file = dir + "/flycast-boot.log";
	const int fd = ::open(file.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_APPEND, 0666);
	if (fd < 0)
		return false;
	fchmod(fd, 0666);
	logFd = fd;
	path = file;
	writeAll(early, earlyUsed);
	earlyUsed = 0;
	fsync(logFd);
	watch(30);
	// From here the lines go through the writer thread.
	pthread_t writer;
	if (pthread_create(&writer, nullptr, &writerMain, nullptr) == 0)
	{
		pthread_detach(writer);
		writerUp = true;
	}
	return true;
}

void flush()
{
	if (!writerUp || logFd < 0)
		return;
	pthread_mutex_lock(&ringLock);
	for (int i = 0; i < 100 && (ringLength || writerBusy); i++)
	{
		pthread_cond_signal(&ringWake);
		timespec until;
		clock_gettime(CLOCK_REALTIME, &until);
		until.tv_nsec += 50 * 1000000L;
		if (until.tv_nsec >= 1000000000L)
		{
			until.tv_sec++;
			until.tv_nsec -= 1000000000L;
		}
		pthread_cond_timedwait(&ringEmpty, &ringLock, &until);
	}
	pthread_mutex_unlock(&ringLock);
	fsync(logFd);
}

const std::string& logPath()
{
	return path;
}

bool keep(const char *why)
{
	static std::mutex keeping;
	std::lock_guard<std::mutex> one(keeping);
	if (!memoryMode || logFd >= 0 || memoryDir.empty())
		return false;
	pthread_mutex_lock(&memLock);
	if (!memoryMode)
	{
		pthread_mutex_unlock(&memLock);
		return false;
	}
	rotate(memoryDir);
	const std::string file = memoryDir + "/flycast-boot.log";
	const int fd = ::open(file.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_APPEND, 0666);
	if (fd < 0)
	{
		pthread_mutex_unlock(&memLock);
		return false;
	}
	fchmod(fd, 0666);
	char note[256];
	const int k = snprintf(note, sizeof(note), "[log: kept in memory until now; written because %s]\n", why);
	if (k > 0)
		(void)!write(fd, note, (size_t)std::min(k, (int)sizeof(note) - 1));
	memWriteOut(fd);
	fsync(fd);
	path = file;
	logFd = fd;
	memoryMode = false;
	// From here as an ordinary log: through the writer thread, synced as configured.
	pthread_t writer;
	if (pthread_create(&writer, nullptr, &writerMain, nullptr) == 0)
	{
		pthread_detach(writer);
		writerUp = true;
	}
	pthread_mutex_unlock(&memLock);
	mark("logs: kept in memory until now, in %s from here on (%s)", path.c_str(), why);
	return true;
}

void mark(const char *format, ...)
{
	if (startTime.tv_sec == 0 && startTime.tv_nsec == 0)
		clock_gettime(CLOCK_MONOTONIC, &startTime);
	char text[sizeof(lastMark)];
	va_list args;
	va_start(args, format);
	vsnprintf(text, sizeof(text), format, args);
	va_end(args);
	memcpy(lastMark, text, sizeof(lastMark));
	timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	const double seconds = (now.tv_sec - startTime.tv_sec) + (now.tv_nsec - startTime.tv_nsec) / 1e9;
	writef("[%8.3f] %s\n", seconds, text);
	printf("[boot] %s\n", text);
}

void notify(const char *format, ...)
{
	char text[512];
	va_list args;
	va_start(args, format);
	vsnprintf(text, sizeof(text), format, args);
	va_end(args);
	mark("notice: %s", text);
	sendNotification(text);
}

void showNotifications(bool show)
{
	notices = show;
}

void memory(const char *when)
{
	size_t flexible = 0;
	sceKernelAvailableFlexibleMemorySize(&flexible);
	int64_t start = 0;
	size_t largest = 0;
	const int64_t pool = sceKernelGetDirectMemorySize();
	if (pool <= 0 || sceKernelAvailableDirectMemorySize(0, pool, 0x4000, &start, &largest) != 0)
		largest = 0;
	mark("memory %s: %zu MiB of direct memory in its largest free run (of %lld MiB), %zu MiB of flexible memory free",
			when, largest >> 20, (long long)(pool > 0 ? pool >> 20 : 0), flexible >> 20);
}

void nameThread(const char *name)
{
	if (name == nullptr)
		return;
	const pthread_t self = pthread_self();
	NamedThread *slot = nullptr;
	for (NamedThread& s : named)
		if (s.thread.load(std::memory_order_acquire) == self)
			slot = &s;
	for (NamedThread& s : named)
	{
		if (slot != nullptr)
			break;
		// Claimed first, then named: two threads never write one slot. Only this thread's own
		// handler reads it, and an empty name reads as none.
		pthread_t none{};
		if (s.thread.load(std::memory_order_relaxed) == none
				&& s.thread.compare_exchange_strong(none, self, std::memory_order_acq_rel))
			slot = &s;
	}
	if (slot != nullptr)
	{
		// A new name for a thread already named, too (Flycast's ThreadName puts "flycast" back).
		strncpy(slot->name, name, sizeof(slot->name) - 1);
		slot->name[sizeof(slot->name) - 1] = 0;
	}
}

void noteStack()
{
	pthread_attr_t attributes;
	void *stack = nullptr;
	size_t size = 0;
	if (pthread_attr_init(&attributes) != 0)
		return;
	if (pthread_attr_get_np(pthread_self(), &attributes) == 0)
		pthread_attr_getstack(&attributes, &stack, &size);
	pthread_attr_destroy(&attributes);
	if (stack == nullptr || size == 0)
		return;
	const pthread_t self = pthread_self();
	ThreadStack *slot = nullptr;
	// A thread gone without forgetStack can leave its handle, which a new thread may have.
	for (ThreadStack& s : stacks)
		if (s.thread.load(std::memory_order_acquire) == self)
		{
			slot = &s;
			break;
		}
	for (ThreadStack& s : stacks)
	{
		if (slot != nullptr)
			break;
		pthread_t none{};
		if (s.thread.load(std::memory_order_relaxed) == none
				&& s.thread.compare_exchange_strong(none, self, std::memory_order_acq_rel))
			slot = &s;
	}
	if (slot == nullptr)
		return;		// all taken: the report reads less of this thread's stack
	slot->high.store(0, std::memory_order_relaxed);
	slot->low.store(reinterpret_cast<uintptr_t>(stack), std::memory_order_relaxed);
	slot->high.store(reinterpret_cast<uintptr_t>(stack) + size, std::memory_order_release);
}

void forgetStack()
{
	const pthread_t self = pthread_self();
	// Its name's slot too: a later thread can be given the same handle, and would read as this one.
	for (NamedThread& s : named)
		if (s.thread.load(std::memory_order_acquire) == self)
		{
			s.name[0] = 0;
			s.thread.store(pthread_t{}, std::memory_order_release);
			break;
		}
	for (ThreadStack& s : stacks)
		if (s.thread.load(std::memory_order_acquire) == self)
		{
			s.high.store(0, std::memory_order_relaxed);
			s.thread.store(pthread_t{}, std::memory_order_release);
			return;
		}
}

void installCrashHandler()
{
	struct sigaction action;
	memset(&action, 0, sizeof(action));
	action.sa_sigaction = report;
	// Not reset after the first: a second thread's crash waits for the first's report (report).
	action.sa_flags = SA_SIGINFO;
	sigemptyset(&action.sa_mask);
	for (const int signal : { SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT, SIGSYS, SIGTRAP, SIGXCPU, SIGTERM })
		sigaction(signal, &action, nullptr);
	// The main thread's stack; the others' are kept as they start (ps5_threads.cpp).
	noteStack();
	std::set_terminate(onTerminate);
}

} // namespace ps5::diag

// Flycast's os_SetThreadName on the console (core/linux/common.cpp).
void ps5_diag_name_thread(const char *name)
{
	ps5::diag::nameThread(name);
}
