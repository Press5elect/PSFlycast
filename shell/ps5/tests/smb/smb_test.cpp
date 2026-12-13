/*
	PSFlyCast - games and memory cards on an SMB share (ps5_smb.cpp, libsmb2) on a PC, against a
	real Samba server that run.sh starts. Modelled on PSSwanStation's tests/smb (Press5elect).

	smb_test <root folder>                          only what needs no server (names, paths)
	smb_test <root folder> <share folder on disk>   and everything on smb://127.0.0.1/test

	ps5_smb.cpp is compiled into this file (#include), so that what its anonymous namespace
	holds (usableName, the shares and their connections) can be looked at. smb2_rename is
	replaced in it by one that can be made to fail, as a server that refuses a rename does.
	Prints "smb: N checks passed"; a failure makes the exit status non-zero.

	Copyright 2026 Press5elect and the PSFlyCast contributors
	SPDX-License-Identifier: GPL-2.0-or-later
*/
extern "C"
{
#include <smb2/smb2.h>
#include <smb2/libsmb2.h>
}
#include <cstring>
#include <string>

namespace
{
// A rename of a ".part" to this name is refused: asked of the server for a file that is not
// there, so the refusal is the server's own. Other renames (the card moved aside, put back) are made.
std::string refuseRenameTo;
int testRename(smb2_context *c, const char *from, const char *to)
{
	const size_t length = strlen(from);
	if (!refuseRenameTo.empty() && refuseRenameTo == to && length > 5 && strcmp(from + length - 5, ".part") == 0)
		return smb2_rename(c, "no such file.part", to);
	return smb2_rename(c, from, to);
}
} // namespace
#define smb2_rename testRename
#include "ps5_smb.cpp"
#undef smb2_rename

#include <cstdarg>
#include <cstdio>
#include <fstream>
#include <random>
#include <sstream>
#include <sys/random.h>
#include <sys/stat.h>

// What ps5_smb.cpp's anonymous namespace holds: usableName, normalize, locate, Share, RamFile...
using namespace ps5::smb;

// ---- what ps5_smb.cpp asks of the rest of the title
namespace ps5
{
std::string rootDir;
Options& options()
{
	static Options o;
	return o;
}
namespace disc
{
bool isPath(const std::string& path)
{
	return path.rfind("disc:", 0) == 0;
}
std::string fileName(const std::string&)
{
	return "disc";
}
bool exists(const std::string&)
{
	return false;
}
}
}

namespace
{
std::mutex marksMutex;
std::vector<std::string> marks;
}

namespace ps5::diag
{
void mark(const char *format, ...)
{
	char line[1024];
	va_list args;
	va_start(args, format);
	vsnprintf(line, sizeof(line), format, args);
	va_end(args);
	std::lock_guard<std::mutex> lock(marksMutex);
	marks.push_back(line);
	if (getenv("SMB_TEST_VERBOSE"))
		fprintf(stderr, "  [mark] %s\n", line);
}
}

void GenericLog(LogTypes::LOG_LEVELS, LogTypes::LOG_TYPE, const char *, int, const char *, ...)
{
}

namespace config
{
bool loadBool(const std::string&, const std::string&, bool value)
{
	return value;
}
void saveBool(const std::string&, const std::string&, bool)
{
}
void deleteEntry(const std::string&, const std::string&)
{
}
bool isTransient(const std::string&, const std::string&)
{
	return false;
}
}

extern "C"
{
// shell/ps5/ps5_libc.cpp's, which ps5_smb_compat.c hands a name to: the PC's here.
int ps5_flycast_getaddrinfo(const char *node, const char *service, const struct addrinfo *hints, struct addrinfo **result)
{
	return getaddrinfo(node, service, hints, result);
}
void ps5_arc4random_buf(void *buffer, size_t bytes)
{
	unsigned char *to = static_cast<unsigned char *>(buffer);
	while (bytes > 0)
	{
		const ssize_t n = getrandom(to, bytes, 0);
		if (n <= 0)
			abort();
		to += n;
		bytes -= (size_t)n;
	}
}
}

namespace
{
int checks = 0, failed = 0;

void expect(bool ok, const std::string& what, const std::string& detail = "")
{
	checks++;
	if (!ok)
	{
		failed++;
		fprintf(stderr, "FAILED: %s%s%s\n", what.c_str(), detail.empty() ? "" : ": ", detail.c_str());
	}
}

std::string readLocal(const std::string& path)
{
	std::ifstream in(path, std::ios::binary);
	std::stringstream all;
	all << in.rdbuf();
	return all.str();
}

void writeLocal(const std::string& path, const std::string& data)
{
	std::ofstream(path, std::ios::binary) << data;
}

bool there(const std::string& path)
{
	struct stat st;
	return stat(path.c_str(), &st) == 0;
}

bool marked(const std::string& part)
{
	std::lock_guard<std::mutex> lock(marksMutex);
	for (const std::string& m : marks)
		if (m.find(part) != std::string::npos)
			return true;
	return false;
}

// ---- what needs no server

void offline()
{
	// Names a share lists: only those that can be joined into a path.
	expect(usableName("game.gdi"), "a plain name is usable");
	expect(usableName("Sonic (USA) [!].cdi"), "a name with spaces and brackets is usable");
	expect(usableName("\xc3\xa9t\xc3\xa9.chd"), "a UTF-8 name is usable");
	expect(usableName("..."), "\"...\" is a name like any other");
	for (const char *bad : { "", ".", "..", "a/b", "/", "a\\b", "\\", "a\nb", "tab\there", "\x01", "del\x7f", "cr\r" })
		expect(!usableName(bad), std::string("not usable: \"") + bad + "\"");
	expect(!usableName(nullptr), "no name is not usable");

	// Folders as they are typed.
	expect(normalize("192.168.1.10/Games/Dreamcast") == "smb://192.168.1.10/Games/Dreamcast", "server/share/folder");
	expect(normalize("\\\\server\\share\\folder\\") == "smb://server/share/folder", "\\\\server\\share\\folder\\");
	expect(normalize("smb://server/share") == "smb://server/share", "smb://server/share");
	expect(normalize("//server/share/") == "smb://server/share", "//server/share/");
	expect(normalize("server").empty(), "a server with no share is refused");

	// smb://server/share/a/b: the share and the path in it.
	std::string relative;
	Share *a = locate("smb://10.0.0.1/Games/Dreamcast/x.gdi", relative);
	expect(a != nullptr && a->server == "10.0.0.1" && a->share == "Games" && relative == "Dreamcast/x.gdi",
			"locate: server, share and path");
	Share *b = locate("smb://10.0.0.1/Games/", relative);
	expect(b == a && relative.empty(), "locate: the same share, its root");
	expect(locate("smb://10.0.0.1", relative) == nullptr, "locate: no share");
	expect(locate("smb:///share/x", relative) == nullptr, "locate: no server");
	expect(locate("/data/x", relative) == nullptr, "locate: not a network path");

	hostfs::CustomStorage& storage = hostfs::customStorage();
	expect(storage.getParentPath("smb://s/share/a/b.gdi") == "smb://s/share/a", "the parent of a file");
	expect(storage.getParentPath("smb://s/share/a/") == "smb://s/share", "the parent of a folder");
	expect(storage.getParentPath("smb://s/share") == "smb://s/share", "never above the share");
	expect(storage.getSubPath("smb://s/share/a", "\\b\\c.bin") == "smb://s/share/a/b/c.bin", "a sub-path with backslashes");
	expect(storage.openFile("smb://s/share/a.bin", "wb") == nullptr, "a share is never opened to write");
}

// ---- on smb://127.0.0.1/test

const std::string Share_ = "smb://127.0.0.1/test";

void browse(const std::string& disk)
{
	hostfs::CustomStorage& storage = hostfs::customStorage();
	const std::vector<hostfs::FileInfo> list = storage.listContent(Share_ + "/Games");
	std::map<std::string, hostfs::FileInfo> byName;
	for (const hostfs::FileInfo& f : list)
		byName[f.name] = f;
	expect(list.size() == 3, "the folder lists its 3 entries, without . and ..", std::to_string(list.size()));
	expect(byName.count("Dreamcast") && byName["Dreamcast"].isDirectory, "a folder is a folder");
	expect(byName.count("readme.txt") && !byName["readme.txt"].isDirectory
					&& byName["readme.txt"].size == readLocal(disk + "/Games/readme.txt").size(),
			"a file, with its size");
	expect(byName.count("Game (v1.0) [!].cdi") && byName["Game (v1.0) [!].cdi"].path == Share_ + "/Games/Game (v1.0) [!].cdi",
			"a name with spaces and brackets, and its path");
	expect(storage.exists(Share_ + "/Games/readme.txt"), "exists: a file");
	expect(!storage.exists(Share_ + "/Games/nothing.gdi"), "exists: not there");
	const hostfs::FileInfo info = storage.getFileInfo(Share_ + "/Games/Dreamcast");
	expect(info.isDirectory && info.name == "Dreamcast", "getFileInfo: a folder");
	bool threw = false;
	try
	{
		storage.getFileInfo(Share_ + "/Games/nothing.gdi");
	}
	catch (const hostfs::StorageException& e)
	{
		threw = std::string(e.what()).find("Cannot find") != std::string::npos;
	}
	expect(threw, "getFileInfo: a file that is not there throws \"Cannot find\"");
	expect(storage.listContent(Share_ + "/Games/nothing").empty() && ps5::smb::lastError().find("cannot list") != std::string::npos,
			"a folder that is not there lists nothing, and says so", ps5::smb::lastError());
	ps5::smb::clearError();
	std::vector<std::string> names;
	std::string why;
	expect(ps5::smb::listFiles(Share_ + "/Games", names, why) && names.size() == 2, "listFiles: the files, not the folder",
			std::to_string(names.size()) + " " + why);
}

// Reads of every shape through a hostfs::File, each compared with the file on disk.
void reads(hostfs::File *file, const std::string& want, const std::string& how)
{
	expect(file != nullptr, how + ": opened");
	if (file == nullptr)
		return;
	expect(file->size() == (s64)want.size(), how + ": its size");
	std::string got(1000, '\0');
	expect(file->read(got.data(), 1, 1000) == 1000 && got == want.substr(0, 1000), how + ": the first 1000 bytes");
	// Across the end of the 256 KiB buffer.
	file->seek(StreamBuffer - 100, SEEK_SET);
	got.assign(300, '\0');
	expect(file->read(got.data(), 1, 300) == 300 && got == want.substr(StreamBuffer - 100, 300), how + ": across the buffer's end");
	expect(file->tell() == (s64)StreamBuffer + 200, how + ": tell after it");
	// Larger than the buffer, from an odd place.
	file->seek(12345, SEEK_SET);
	got.assign(1000000, '\0');
	expect(file->read(got.data(), 1, got.size()) == got.size() && got == want.substr(12345, got.size()),
			how + ": 1 MB from an odd offset");
	// Backwards, from the current place and from the end.
	file->seek(-500000, SEEK_CUR);
	got.assign(777, '\0');
	expect(file->read(got.data(), 1, 777) == 777 && got == want.substr(12345 + 1000000 - 500000, 777), how + ": SEEK_CUR back");
	file->seek(-100, SEEK_END);
	got.assign(300, '\0');
	expect(file->read(got.data(), 1, 300) == 100 && got.substr(0, 100) == want.substr(want.size() - 100), how + ": short read at the end");
	expect(file->eof() != 0, how + ": eof after it");
	expect(file->read(got.data(), 1, 10) == 0, how + ": nothing past the end");
	expect(file->seek(-1, SEEK_SET) != 0, how + ": no seek before the start");
	// Items of 2048 bytes (a CD sector): whole items only.
	file->seek((s64)want.size() - 5000, SEEK_SET);
	got.assign(4 * 2048, '\0');
	expect(file->read(got.data(), 2048, 4) == 2 && got.substr(0, 4096) == want.substr(want.size() - 5000, 4096),
			how + ": whole sectors only at the end");
	// Many small reads at random places, as a disc reader makes them.
	std::mt19937 random(7);
	bool same = true;
	for (int i = 0; i < 300 && same; i++)
	{
		const size_t at = random() % want.size();
		const size_t n = 1 + random() % 70000;
		file->seek((s64)at, SEEK_SET);
		got.assign(n, '\0');
		const size_t expected = std::min(n, want.size() - at);
		same = file->read(got.data(), 1, n) == expected && got.substr(0, expected) == want.substr(at, expected);
	}
	expect(same, how + ": 300 reads at random places");
	expect(file->error() == 0, how + ": no error");
	delete file;
}

void readFiles(const std::string& disk)
{
	hostfs::CustomStorage& storage = hostfs::customStorage();
	const std::string want = readLocal(disk + "/blob.bin");
	ps5::options().ramCache = false;
	reads(storage.openFile(Share_ + "/blob.bin", "rb"), want, "streamed");

	ps5::options().ramCache = true;
	ps5::smb::beginLoad();
	hostfs::File *first = storage.openFile(Share_ + "/blob.bin", "rb");
	hostfs::File *second = storage.openFile(Share_ + "/blob.bin", "rb");
	expect(dynamic_cast<RamFile *>(first) != nullptr && dynamic_cast<RamFile *>(second) != nullptr,
			"loading a game: the file is read into memory, and opened again from there");
	expect(marked("blob.bin in memory"), "the read into memory is in the log");
	delete second;
	reads(first, want, "in memory");
	ps5::smb::endLoad();
	ps5::smb::forgetImages();
	ps5::options().ramCache = false;

	// Lines of a text file (a .gdi, a .cue).
	hostfs::File *text = storage.openFile(Share_ + "/Games/readme.txt", "rb");
	char line[64];
	expect(text != nullptr && text->gets(line, sizeof(line)) != nullptr && std::string(line) == "first line\n"
					&& text->gets(line, sizeof(line)) != nullptr && std::string(line) == "second line\n"
					&& text->gets(line, sizeof(line)) != nullptr && std::string(line) == "no newline"
					&& text->gets(line, sizeof(line)) == nullptr,
			"gets: lines of a text file, the last without a newline");
	delete text;
	hostfs::File *empty = storage.openFile(Share_ + "/empty.bin", "rb");
	expect(empty != nullptr && empty->size() == 0 && empty->read(line, 1, 10) == 0, "an empty file");
	delete empty;
	expect(storage.openFile(Share_ + "/nothing.bin", "rb") == nullptr, "a file that is not there is not opened");

	// Whole files, as the memory cards are read.
	std::vector<uint8_t> data;
	std::string why;
	expect(ps5::smb::getFile(Share_ + "/blob.bin", data, 8u << 20, why) && std::string(data.begin(), data.end()) == want,
			"getFile: the whole file", why);
	expect(!ps5::smb::getFile(Share_ + "/blob.bin", data, 1u << 20, why), "getFile: refused over its limit");
	bool exists = true;
	u64 size = 0;
	s64 mtime = 0;
	expect(ps5::smb::fileInfo(Share_ + "/blob.bin", exists, size, mtime, why) && exists && size == want.size() && mtime > 0,
			"fileInfo: a file there", why);
	expect(ps5::smb::fileInfo(Share_ + "/nothing.bin", exists, size, mtime, why) && !exists,
			"fileInfo: a file not there is an answer, not a failure", why);
}

void writes(const std::string& disk)
{
	const std::string folder = Share_ + "/PSFlyCast/Memory cards", local = disk + "/PSFlyCast/Memory cards";
	std::string why;
	expect(ps5::smb::makeFolder(folder, why) && there(local), "makeFolder: the folder and the one above it", why);
	const std::string card = "vmu_save_A1.bin", path = local + "/" + card;
	auto leftovers = [&] { return there(path + ".part") || there(path + ".old"); };
	const std::string one(128 * 1024, '1'), two(128 * 1024 + 7, '2'), three(5000, '3');

	expect(ps5::smb::storeFile(folder, card, one.data(), one.size(), why) && readLocal(path) == one && !leftovers(),
			"storeFile: a new card", why);
	expect(ps5::smb::storeFile(folder, card, two.data(), two.size(), why) && readLocal(path) == two && !leftovers(),
			"storeFile: the card replaced, nothing left beside it", why);
	writeLocal(path + ".old", "left from an earlier try");
	expect(ps5::smb::storeFile(folder, card, one.data(), one.size(), why) && readLocal(path) == one && !leftovers(),
			"storeFile: an .old left beside the card is cleared", why);
	// A run cut off after the card was moved aside: only the .old is there.
	rename(path.c_str(), (path + ".old").c_str());
	expect(ps5::smb::storeFile(folder, card, two.data(), two.size(), why) && readLocal(path) == two && !leftovers(),
			"storeFile: after a run cut off (only the .old there)", why);
	// The server refuses to put the new card in place: the old one is put back.
	refuseRenameTo = "PSFlyCast/Memory cards/" + card;
	const bool stored = ps5::smb::storeFile(folder, card, three.data(), three.size(), why);
	refuseRenameTo.clear();
	expect(!stored && !why.empty(), "storeFile: a refused rename fails, with the reason", why);
	expect(readLocal(path) == two && !there(path + ".old"), "storeFile: a refused rename leaves the card that was there");
	expect(ps5::smb::storeFile(folder, card, three.data(), three.size(), why) && readLocal(path) == three && !leftovers(),
			"storeFile: the next try puts it in place", why);

	expect(ps5::smb::putFile(Share_ + "/new/deeper", "f.bin", "abc", 3, why) && readLocal(disk + "/new/deeper/f.bin") == "abc",
			"putFile: into folders it makes", why);
}

// The account changed (Settings > Library > Network) with a file open: its next read is made on a
// connection made again with the new account, the file opened again there.
void accountChange(const std::string& disk)
{
	const std::string want = readLocal(disk + "/blob.bin");
	hostfs::File *file = hostfs::customStorage().openFile(Share_ + "/blob.bin", "rb");
	std::string relative;
	Share *share = locate(Share_, relative);
	std::string got(1000, '\0');
	expect(file != nullptr && file->read(got.data(), 1, 1000) == 1000 && got == want.substr(0, 1000), "account: a file open and read");
	const unsigned before = share->generation;
	ps5::smb::setUser("someone");
	ps5::smb::setPassword("a password");
	expect(share->stale.load(), "account: the share's connection is marked stale");
	expect(readLocal(ps5::rootDir + "network.cfg").find("user = someone\npassword = a password\n") != std::string::npos,
			"account: network.cfg written");
	file->seek(2000000, SEEK_SET);
	got.assign(5000, '\0');
	expect(file->read(got.data(), 1, 5000) == 5000 && got == want.substr(2000000, 5000), "account: the open file reads on");
	expect(share->generation == before + 1 && !share->stale.load(), "account: on a new connection",
			std::to_string(before) + " -> " + std::to_string(share->generation));
	expect(marked("connected to //127.0.0.1/test as someone"), "account: logged in as the new user");
	delete file;
	ps5::smb::setUser("");
	ps5::smb::setPassword("");
	expect(ps5::smb::user() == "guest" && !ps5::smb::hasPassword(), "account: back to guest");
	std::vector<uint8_t> data;
	std::string why;
	expect(ps5::smb::getFile(Share_ + "/Games/readme.txt", data, 1000, why), "account: the share answers as guest again", why);
}

void unreachable()
{
	std::string why;
	std::vector<std::string> names;
	const unsigned before = ps5::smb::failures();
	expect(!ps5::smb::listFiles("smb://127.0.0.1/nosuchshare/x", names, why), "a share that is not there fails");
	expect(ps5::smb::failures() == before + 1 && ps5::smb::lastError().find("nosuchshare") != std::string::npos,
			"and says which", ps5::smb::lastError());
	expect(!ps5::smb::listFiles("smb://127.0.0.1/nosuchshare/x", names, why) && why == "the share does not answer",
			"it is not asked again for 30 s", why);
}
} // namespace

int main(int argc, char **argv)
{
	if (argc != 2 && argc != 3)
	{
		fprintf(stderr, "smb_test <root folder> [<share folder on disk>]\n");
		return 2;
	}
	ps5::rootDir = std::string(argv[1]) + "/";
	offline();
	if (argc == 3)
	{
		const std::string disk = argv[2];
		writeLocal(ps5::rootDir + "network.cfg", "path = 127.0.0.1/test/Games\nuser = guest\npassword =\n");
		ps5::smb::loadConfig();
		const std::vector<std::string> folders = ps5::smb::gameFolders();
		expect(folders.size() == 1 && folders[0] == Share_ + "/Games", "network.cfg: the games folder");
		expect(ps5::smb::backupFolder() == Share_ + "/PSFlyCast/Memory cards", "the memory cards' folder on its share");
		browse(disk);
		readFiles(disk);
		writes(disk);
		accountChange(disk);
		unreachable();
		// The connections let go (a Share never does: the title ends with them open), so that
		// LeakSanitizer sees what is left over, not them.
		for (auto& [name, share] : shares)
			share->drop();
	}
	if (failed != 0)
	{
		fprintf(stderr, "smb: %d of %d checks FAILED\n", failed, checks);
		return 1;
	}
	printf("smb: %d checks passed%s\n", checks, argc == 3 ? "" : " (without a server)");
	return 0;
}
