/*
	PSFlyCast - RetroAchievements' unlocks as the console's own trophy notifications (ps5_notify.h).

	Copyright 2026 Press5elect and the PSFlyCast contributors
	SPDX-License-Identifier: GPL-3.0-or-later
	Additional terms (GPL-3.0 section 7(b)): keep the attribution "Crux2 by Press5elect".

	From Crux2 (frontend/ps5_notify.cpp, "Crux2 by Press5elect", GPL-3.0-or-later), as PSSwanStation
	6016b73 (ps5/src/notify.cpp) carries it; Crux2's is from Porpoise 1679c95
	(src/porpoise_notify.cpp). The JSON, the sounds, the channel, the pacing and the relay through
	the payload loader follow PS5SX2 (ps5/coreorbis/orbis-shims/ProsperoNotify.cpp,
	GPL-3.0-or-later), whose notes record what was seen on a console: only notifications kept in
	the list show; "psfx_trophy_toast" and "psfx_platinum_trophy_toast" play the trophy sounds; one
	sent in a game's first seconds loses its picture; the icon may be an https address. The JSON's
	layout is the payload SDK's notify sample (samples/notify).

	Nothing here is imported that a title might be refused: sceKernelLoadStartModule and
	sceNotificationSend are found while the title runs (by name, then by NID, as
	ps5_priority.cpp finds scePthreadSetprio), and libSceNotification.sprx is loaded only when a
	notification is first wanted, on the sending thread.
*/
#include "ps5_notify.h"
#include "ps5_diag.h"
#include "ps5_frontend.h"

#include <algorithm>
#include <arpa/inet.h>
#include <array>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <deque>
#include <dlfcn.h>
#include <fcntl.h>
#include <mutex>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>

extern "C" {
// All in libkernel, which every title loads (the SDK's stubs list them; ps5_diag.cpp and
// ps5_priority.cpp import them already).
int sceKernelDlsym(int32_t handle, const char *symbol, void **address);
int sceKernelGetModuleList(int32_t *handles, size_t capacity, size_t *count);
int sceKernelGetModuleInfo(int32_t handle, void *info);
int sceKernelSendNotificationRequest(int, void *, size_t, int);
}

namespace ps5
{
config::Option<bool> TrophyNotifications("TrophyNotifications", true, "ps5");
}

namespace ps5::notify
{
namespace
{
struct Toast
{
	bool probe = false;	// only look for the way to the console
	std::string message, sub, icon;
	Sound sound = Sound::Trophy;
};

struct Shared
{
	std::mutex lock;
	std::condition_variable wake;
	std::deque<Toast> queue;
	bool started = false;
	std::chrono::steady_clock::time_point holdUntil{};
};
Shared& shared()
{
	static Shared *const s = new Shared();	// never freed: its thread waits on it for good
	return *s;
}
constexpr size_t MostQueued = 24;
// Between two notifications, so that each is shown with its picture (PS5SX2's).
constexpr std::chrono::milliseconds Gap{6500};
// -1 not known, 1 a notification reached the console, 0 none can.
std::atomic<int> reach{-1};
// The way was looked for (on the sending thread): ownSender() and relay() answer at once.
std::atomic<bool> probed{false};

// The relay's room for the JSON: its marker, then zeros (g_payload in
// shell/ps5/notify-relay/notify_relay.c).
constexpr char RelayMarker[] = "PSFLYCAST-NOTIFY-RELAY-JSON-V1";
constexpr size_t RelayRoom = 16384;
constexpr int RelayPort = 9021;

std::string quote(const std::string& s)
{
	std::string out = "\"";
	for (const unsigned char c : s)
	{
		if (c == '"' || c == '\\')
		{
			out += '\\';
			out += (char)c;
		}
		else if (c == '\n')
			out += "\\n";
		else if (c < 0x20)
		{
			char escaped[8];
			snprintf(escaped, sizeof(escaped), "\\u%04x", c);
			out += escaped;
		}
		else
			out += (char)c;
	}
	return out + "\"";
}

void *findIn(int32_t module, const char *function, const char *nid)
{
	if (module < 0)
		return nullptr;
	void *address = nullptr;
	if (sceKernelDlsym(module, function, &address) == 0 && address != nullptr)
		return address;
	address = nullptr;
	if (nid != nullptr && sceKernelDlsym(module, nid, &address) == 0 && address != nullptr)
		return address;
	return dlsym(reinterpret_cast<void *>(static_cast<intptr_t>(module)), function);
}

// The kernel's library in the module list (libkernel in one process, libkernel_sys or
// libkernel_web in another), as ps5_priority.cpp finds it: -1 when it is not in the list.
int32_t kernelModule()
{
	constexpr size_t InfoSize = 0x160, NameOffset = 8, NameMax = 256;
	std::array<int32_t, 256> handles;
	size_t count = 0;
	if (sceKernelGetModuleList(handles.data(), handles.size(), &count) != 0)
		return -1;
	count = count < handles.size() ? count : handles.size();
	for (const char *wanted : { "libkernel", "libkernel_sys", "libkernel_web" })
		for (size_t i = 0; i < count; i++)
		{
			alignas(8) uint8_t info[InfoSize] = {};
			const uint64_t size = sizeof(info);
			memcpy(info, &size, sizeof(size));
			if (sceKernelGetModuleInfo(handles[i], info) != 0)
				continue;
			char name[NameMax + 1] = {};
			memcpy(name, info + NameOffset, NameMax);
			const size_t n = strlen(wanted);
			if (strncmp(name, wanted, n) == 0 && (name[n] == '\0' || name[n] == '.'))
				return handles[i];
		}
	return -1;
}

// libkernel's own function: in the module list, else through its fixed handles.
void *kernelFunction(const char *function, const char *nid)
{
	if (void *address = findIn(kernelModule(), function, nid))
		return address;
	for (const int32_t handle : { int32_t{1}, int32_t{0x2001} })
		if (void *address = findIn(handle, function, nid))
			return address;
	return nullptr;
}

// libSceNotification's sceNotificationSend in the title's own process, when the system lets it.
// Only from the sending thread (it loads a module).
using SendFunction = int (*)(int user, bool logged, const char *payload);
SendFunction ownSender()
{
	static std::once_flag once;
	static SendFunction send = nullptr;
	std::call_once(once, [] {
		using LoadFunction = int (*)(const char *, size_t, const void *, uint32_t, void *, int *);
		const auto load = reinterpret_cast<LoadFunction>(kernelFunction("sceKernelLoadStartModule", "wzvqT4UqKX8"));
		if (load == nullptr)
		{
			diag::mark("notify: sceKernelLoadStartModule was not found; notifications go through the payload loader");
			return;
		}
		for (const char *dir : { "/system/common/lib/", "/system/priv/lib/", "/system_ex/common_ex/lib/",
				"/system_ex/priv_ex/lib/" })
		{
			const std::string path = std::string(dir) + "libSceNotification.sprx";
			struct stat st;
			if (stat(path.c_str(), &st) != 0)
				continue;
			int result = 0;
			const int module = load(path.c_str(), 0, nullptr, 0, nullptr, &result);
			diag::mark("notify: %s loaded: %#x", path.c_str(), (unsigned)module);
			if (module < 0)
				continue;
			send = reinterpret_cast<SendFunction>(findIn(module, "sceNotificationSend", "jSWBvOPfSOk"));
			break;
		}
		if (send == nullptr)
			diag::mark("notify: libSceNotification is not given to the title; notifications go through the payload loader");
	});
	return send;
}

// The relay payload as built (notify-relay.elf in the title folder), read once, on the sending thread.
// Never freed: the detached sending thread may read it while the title's statics are destroyed.
const std::string& relay()
{
	static const std::string *const data = new std::string([] {
		std::string bytes;
		for (const std::string& path : { rootDir + "notify-relay.elf", std::string("/app0/notify-relay.elf") })
		{
			if (FILE *const f = fopen(path.c_str(), "rb"))
			{
				char block[16384];
				size_t got;
				while ((got = fread(block, 1, sizeof(block), f)) > 0)
					bytes.append(block, got);
				fclose(f);
			}
			if (!bytes.empty())
				break;
		}
		if (bytes.empty())
			diag::mark("notify: notify-relay.elf is not in the title folder: no notifications through the payload loader");
		return bytes;
	}());
	return *data;
}

// The relay with this JSON to the payload loader; true once it ran, unless it said that
// sceNotificationSend refused it ("notify-relay: failed 0x<code>" on the connection, which the
// loader gives the payload as its stdout). A relay that says nothing (one built before it said,
// or a loader that does not hand it the connection) is counted as sent, as it always was.
bool sendRelay(const std::string& json)
{
	const std::string image = relayImage(relay(), json);
	if (image.empty())
		return false;
	const int fd = socket(AF_INET, SOCK_STREAM, 0);
	if (fd < 0)
		return false;
	sockaddr_in address{};
	address.sin_family = AF_INET;
	address.sin_port = htons((uint16_t)RelayPort);
	address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	const int flags = fcntl(fd, F_GETFL, 0);
	bool ok = flags >= 0 && fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0;
	if (ok && connect(fd, (sockaddr *)&address, sizeof(address)) != 0 && errno != EINPROGRESS)
		ok = false;	// nothing listening: no payload loader on this console
	if (ok)
	{
		pollfd p{ fd, POLLOUT, 0 };
		int error = 0;
		socklen_t length = sizeof(error);
		ok = poll(&p, 1, 500) == 1 && getsockopt(fd, SOL_SOCKET, SO_ERROR, &error, &length) == 0 && error == 0;
	}
	if (ok)
	{
		fcntl(fd, F_SETFL, flags);
		for (size_t sent = 0; ok && sent < image.size();)
		{
			const ssize_t n = send(fd, image.data() + sent, image.size() - sent, MSG_NOSIGNAL);
			ok = n > 0;
			if (ok)
				sent += (size_t)n;
		}
	}
	if (ok)
	{
		shutdown(fd, SHUT_WR);
		// The loader closes the connection when the payload has ended, which keeps the
		// notifications in order (5 s at most). What the relay says comes first.
		std::string said;
		const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
		for (;;)
		{
			const int left = (int)std::chrono::duration_cast<std::chrono::milliseconds>(
					deadline - std::chrono::steady_clock::now()).count();
			pollfd q{ fd, POLLIN, 0 };
			char buffer[256];
			ssize_t n = 0;
			if (left <= 0 || poll(&q, 1, left) != 1 || (n = recv(fd, buffer, sizeof(buffer), 0)) <= 0)
				break;
			if (said.size() < 1024)
				said.append(buffer, (size_t)n);
		}
		const size_t failed = said.find("notify-relay: failed ");
		if (failed != std::string::npos)
		{
			const std::string code = said.substr(failed + 21, said.find('\n', failed) - failed - 21);
			diag::mark("notify: the relay ran; sceNotificationSend answered it %s", code.substr(0, 16).c_str());
			ok = false;
		}
		else if (said.find("notify-relay: ok") == std::string::npos)
		{
			static bool told = false;
			if (!told)
				diag::mark("notify: the relay said nothing of how it went (%zu bytes back): counted as sent", said.size());
			told = true;
		}
	}
	close(fd);
	return ok;
}

// The console's plain notification (text only), when a rich one was queued but did not get through.
void plain(const std::string& text)
{
	struct
	{
		char useless[45];
		char message[3075];
	} request;
	memset(&request, 0, sizeof(request));
	// Cut, if it must be, before a character, not inside one (UTF-8's continuation bytes are 10xxxxxx).
	size_t length = std::min(text.size(), sizeof(request.message) - 1);
	if (length < text.size())
		while (length > 0 && ((unsigned char)text[length] & 0xc0) == 0x80)
			length--;
	memcpy(request.message, text.data(), length);
	sceKernelSendNotificationRequest(0, &request, sizeof(request), 0);
}

// Looks for the ways to the console once; with neither, Flycast's own notices from then on.
void probe()
{
	if (probed.load())
		return;
	const bool own = ownSender() != nullptr;
	const bool relayed = !relay().empty();
	probed = true;
	if (!own && !relayed)
	{
		int expected = -1;
		if (reach.compare_exchange_strong(expected, 0))
			diag::mark("notify: no libSceNotification and no notify-relay.elf: Flycast's own notices");
	}
}

void sendNow(const Toast& t)
{
	timespec ts{};
	clock_gettime(CLOCK_REALTIME, &ts);
	struct tm when{};
	gmtime_r(&ts.tv_sec, &when);
	char created[48];
	snprintf(created, sizeof(created), "%04d-%02d-%02dT%02d:%02d:%02d.%03dZ", when.tm_year + 1900, when.tm_mon + 1,
			when.tm_mday, when.tm_hour, when.tm_min, when.tm_sec, (int)(ts.tv_nsec / 1000000));
	static unsigned count = 0;
	char id[16];
	snprintf(id, sizeof(id), "%u", 100000000u + ((unsigned)ts.tv_sec % 800000u) * 1000u + (count++ % 1000u));
	const std::string json = payload(t.message, t.sub, t.icon, t.sound, created, id);

	// A way is given up only after GiveUpAfter failures in a row (a busy moment is not the end).
	constexpr int GiveUpAfter = 3;
	static int ownFailures = 0, relayFailures = 0;
	if (ownFailures < GiveUpAfter)
		if (const SendFunction own = ownSender())
		{
			const int result = own(0xFE, true, json.c_str());
			if (result == 0)
			{
				ownFailures = 0;
				if (reach.exchange(1) != 1)
					diag::mark("notify: unlocks as the console's notifications, through libSceNotification");
				return;
			}
			if (++ownFailures < GiveUpAfter)
				diag::mark("notify: sceNotificationSend answered %#x; this one through the payload loader", (unsigned)result);
			else
				diag::mark("notify: sceNotificationSend answered %#x, %d times in a row; the payload loader from now on",
						(unsigned)result, GiveUpAfter);
		}
	if (sendRelay(json))
	{
		relayFailures = 0;
		if (reach.exchange(1) != 1)
			diag::mark("notify: unlocks as the console's notifications, through the payload loader (notify-relay.elf)");
		return;
	}
	// Neither got through: this one as plain text; Flycast's own notices once that happened
	// GiveUpAfter times in a row.
	if (++relayFailures < GiveUpAfter)
		diag::mark("notify: this one did not reach the console (%d in a row): as a plain notification", relayFailures);
	else if (reach.exchange(0) != 0)
		diag::mark("notify: no notification reached the console %d times in a row (no libSceNotification, no payload "
				"loader on port %d): Flycast's own notices from now on", GiveUpAfter, RelayPort);
	plain(t.message + (t.sub.empty() ? "" : "\n" + t.sub));
}

void worker()
{
	diag::nameThread("notify");
	Shared& s = shared();
	std::chrono::steady_clock::time_point last{};
	for (;;)
	{
		Toast t;
		std::chrono::steady_clock::time_point holdUntil{};
		{
			std::unique_lock<std::mutex> lock(s.lock);
			s.wake.wait(lock, [&s] { return !s.queue.empty(); });
			t = std::move(s.queue.front());
			s.queue.pop_front();
			holdUntil = s.holdUntil;
		}
		probe();
		if (t.probe)
			continue;
		auto when = holdUntil;
		if (last.time_since_epoch().count() != 0 && last + Gap > when)
			when = last + Gap;
		if (when > std::chrono::steady_clock::now())
			std::this_thread::sleep_until(when);
		sendNow(t);
		last = std::chrono::steady_clock::now();
	}
}

// Under s.lock. False when the thread could not be started (then Flycast's own notices).
bool startWorker(Shared& s)
{
	if (s.started)
		return true;
	try
	{
		std::thread(worker).detach();
		s.started = true;
	}
	catch (...)
	{
		diag::mark("notify: the sending thread could not be started: Flycast's own notices");
		reach = 0;
	}
	return s.started;
}

// False when it is not taken (the thread did not start, or the queue is full): the caller then
// shows Flycast's own notice, so that no unlock goes unsaid.
bool queue(Toast t)
{
	Shared& s = shared();
	std::lock_guard<std::mutex> lock(s.lock);
	if (!startWorker(s) || s.queue.size() >= MostQueued)
		return false;
	s.queue.push_back(std::move(t));
	s.wake.notify_one();
	return true;
}

// Whether a notification may be queued: the setting, and no sign yet that none can reach the
// console. Before the way was looked for, it is queued; if it then does not get through, it goes
// out as the console's plain notification, and Flycast's own notices are used from then on.
bool wanted()
{
	return TrophyNotifications && reach.load() != 0;
}

bool rich(const std::string& message, const std::string& sub, const std::string& icon, Sound sound)
{
	if (!wanted())
		return false;
	Toast t;
	t.message = message;
	t.sub = sub;
	t.icon = icon.rfind("https://", 0) == 0 || icon.rfind("/data/", 0) == 0 ? icon : std::string();
	t.sound = sound;
	return queue(std::move(t));
}
}

std::string payload(const std::string& message, const std::string& sub, const std::string& icon, Sound sound,
		const char *created, const char *id)
{
	const char *const effect = sound == Sound::Platinum ? "psfx_platinum_trophy_toast" : "psfx_trophy_toast";
	// The Trophies channel: it follows the player's trophy notification settings, as a real trophy does.
	std::string j = "{\"rawData\":{\"viewTemplateType\":\"InteractiveToastTemplateB\",\"channelType\":\"Trophies\","
			"\"useCaseId\":\"IDC\",\"soundEffect\":" + quote(effect) + ",";
	j += "\"toastOverwriteType\":\"No\",\"isImmediate\":true,\"priority\":100,\"viewData\":{";
	if (!icon.empty())
		j += "\"icon\":{\"type\":\"Url\",\"parameters\":{\"url\":" + quote(icon) + "}},";
	j += "\"message\":{\"body\":" + quote(message) + "}";
	if (!sub.empty())
		j += ",\"subMessage\":{\"body\":" + quote(sub) + "}";
	j += "}},\"createdDateTime\":" + quote(created) + ",\"localNotificationId\":" + quote(id) + "}";
	return j;
}

std::string relayImage(const std::string& relayBytes, const std::string& json)
{
	// The marker followed by the whole room, empty.
	const size_t marker = sizeof(RelayMarker) - 1;
	if (json.size() >= RelayRoom || relayBytes.size() < RelayRoom)
		return {};
	for (size_t at = relayBytes.find(RelayMarker); at != std::string::npos; at = relayBytes.find(RelayMarker, at + 1))
	{
		if (at + RelayRoom > relayBytes.size())
			break;
		size_t j = at + marker;
		while (j < at + RelayRoom && relayBytes[j] == '\0')
			++j;
		if (j != at + RelayRoom)
			continue;
		std::string image = relayBytes;
		memcpy(&image[at], json.data(), json.size());
		memset(&image[at + json.size()], 0, RelayRoom - json.size());
		return image;
	}
	return {};
}

bool achievementUnlocked(const std::string& title, const std::string& sub, const std::string& badgeUrl)
{
	return rich(title, sub, badgeUrl, Sound::Trophy);
}

bool gameCompleted(const std::string& title, const std::string& sub, const std::string& iconUrl, bool mastered)
{
	return rich(title, sub, iconUrl, mastered ? Sound::Platinum : Sound::Trophy);
}

void gameLoaded()
{
	if (!TrophyNotifications)
		return;
	Shared& s = shared();
	std::lock_guard<std::mutex> lock(s.lock);
	if (!startWorker(s))
		return;
	s.holdUntil = std::chrono::steady_clock::now() + std::chrono::seconds(8);
	if (!probed.load() && s.queue.empty())
	{
		Toast t;
		t.probe = true;
		s.queue.push_back(std::move(t));
		s.wake.notify_one();
	}
}

int state()
{
	return reach.load();
}
}
