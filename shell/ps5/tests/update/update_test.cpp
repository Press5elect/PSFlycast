/*
	PSFlyCast - the updater's test (ps5_update.cpp), after PSSwanStation's ps5/tests/update.

	Copyright 2026 Press5elect and the PSFlyCast contributors
	SPDX-License-Identifier: GPL-2.0-or-later

	A title folder in a temporary directory, three releases served by the stand-in for GitHub
	(stubs.cpp), and the updater's own entry points, as the interface calls them. "A start" is
	init() as the title's start makes it, by the build whose eboot.bin is in the folder: so an
	install cut short before the program was replaced starts the old build, and after it the new.

	  update_test <work folder> <name of the build>
*/
#include "ps5_frontend.h"

#include "json.hpp"
#include <zip.h>

#include <chrono>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>
#include <vector>

namespace mock
{
extern std::mutex lock;
extern int status;
extern std::string releases;
extern std::string server;
extern std::vector<std::string> marks;
}

namespace ps5::update::test
{
std::string sha256(const std::string& path);
void pretend(const std::string& version, int build);
void setFree(int64_t bytes);
void cutBefore(int n);
bool wasCutShort();
void failCopiesTo(const std::vector<std::string>& parts);
bool idle();
bool updatedThisStart();
void reset();
}

namespace
{
namespace up = ps5::update;
using up::Phase;

int checks = 0, failures = 0;
std::string scene;

#define CHECK(cond) check((cond), #cond, __LINE__)
void check(bool ok, const char *what, int line)
{
	checks++;
	if (!ok)
	{
		failures++;
		fprintf(stderr, "FAILED (%s) line %d: %s\n", scene.c_str(), line, what);
	}
}

// ---- files

std::string readFile(const std::string& path)
{
	std::string text;
	if (FILE *f = fopen(path.c_str(), "rb"))
	{
		char buffer[65536];
		size_t n;
		while ((n = fread(buffer, 1, sizeof(buffer), f)) > 0)
			text.append(buffer, n);
		fclose(f);
	}
	return text;
}

bool exists(const std::string& path)
{
	struct stat st;
	return lstat(path.c_str(), &st) == 0;
}

void makeFolders(const std::string& path)
{
	for (size_t slash = path.find('/', 1); slash != std::string::npos; slash = path.find('/', slash + 1))
		mkdir(path.substr(0, slash).c_str(), 0777);
}

void writeFile(const std::string& path, const std::string& text)
{
	makeFolders(path);
	FILE *f = fopen(path.c_str(), "wb");
	if (f == nullptr)
	{
		fprintf(stderr, "cannot write %s\n", path.c_str());
		exit(2);
	}
	fwrite(text.data(), 1, text.size(), f);
	fclose(f);
}

void removeTree(const std::string& path)
{
	struct stat st;
	if (lstat(path.c_str(), &st) != 0)
		return;
	if (S_ISDIR(st.st_mode))
	{
		std::vector<std::string> names;
		if (DIR *d = opendir(path.c_str()))
		{
			while (const dirent *e = readdir(d))
				if (strcmp(e->d_name, ".") != 0 && strcmp(e->d_name, "..") != 0)
					names.push_back(e->d_name);
			closedir(d);
		}
		for (const std::string& name : names)
			removeTree(path + "/" + name);
		rmdir(path.c_str());
	}
	else
		unlink(path.c_str());
}

// Every file below a folder, as paths within it.
void listFiles(const std::string& dir, const std::string& relative, std::set<std::string>& out)
{
	DIR *d = opendir((dir + relative).c_str());
	if (d == nullptr)
		return;
	std::vector<std::string> names;
	while (const dirent *e = readdir(d))
		if (strcmp(e->d_name, ".") != 0 && strcmp(e->d_name, "..") != 0)
			names.push_back(e->d_name);
	closedir(d);
	for (const std::string& name : names)
	{
		struct stat st;
		lstat((dir + relative + name).c_str(), &st);
		if (S_ISDIR(st.st_mode))
			listFiles(dir, relative + name + "/", out);
		else
			out.insert(relative + name);
	}
}

// ---- releases

struct Release
{
	std::string tag, version;
	int build;
	std::map<std::string, std::string> files;
};

std::string filler(size_t size, unsigned seed)
{
	std::string text(size, '\0');
	unsigned x = seed * 2654435761u + 1;
	for (char& c : text)
	{
		x ^= x << 13; x ^= x >> 17; x ^= x << 5;
		c = (char)(x & 0xff);
	}
	return text;
}

Release makeRelease(const std::string& version, int build, int added)
{
	Release r;
	r.version = version;
	r.tag = "v" + version;
	r.build = build;
	r.files["eboot.bin"] = "PROGRAM " + version + " " + std::to_string(build) + "\n" + filler(300000, build);
	r.files["sce_sys/param.json"] = "{\"version\": \"" + version + "\"}\n";
	r.files["BUILD.txt"] = "PSFlyCast " + r.tag + ", build " + std::to_string(build) + ", built 2026-12-01\nflycast: x\n";
	r.files["README.md"] = "# PSFlyCast " + r.tag + "\n" + filler(5000, build + 1);
	r.files["shaders/a.bin"] = filler(200000, build + 2);
	r.files["licenses/zlib.txt"] = "the zlib licence\n";
	r.files["cheats/one.cht"] = "cheat " + version + "\n";
	if (added >= 1)
		r.files["extra/new.txt"] = "added in " + version + "\n";
	if (added >= 2)
		r.files["extra/deeper/more.txt"] = "also added in " + version + "\n";
	return r;
}

const Release v100 = makeRelease("1.0.0", 10, 0);
const Release v110 = makeRelease("1.1.0", 20, 1);
const Release v120 = makeRelease("1.2.0", 30, 2);
const Release *const all[] = { &v100, &v110, &v120 };

std::string work, root, server;

// The user's own files, which nothing may touch.
const std::map<std::string, std::string> userFiles = {
	{ "games/game.cdi", "a game" }, { "emu.cfg", "settings" }, { "covers/game.png", "a cover" },
	{ "data/vmu.bin", "saves" }, { "logo.png", "the user's logo" }, { "bios/dc_boot.bin", "bios" },
};

// The release's ZIP: the title's folder, and what a ZIP may carry that is not to be put in place.
std::string makeZip(const Release& r)
{
	const std::string path = server + "/PSFlyCast-" + r.tag + ".zip";
	int error = 0;
	zip_t *zip = zip_open(path.c_str(), ZIP_CREATE | ZIP_TRUNCATE, &error);
	if (zip == nullptr)
	{
		fprintf(stderr, "cannot make %s\n", path.c_str());
		exit(2);
	}
	std::vector<std::pair<std::string, std::string>> entries(r.files.begin(), r.files.end());
	entries.push_back({ "emu.cfg", "the release's settings" });
	entries.push_back({ "games/demo.cdi", "not the title's" });
	for (const auto& [name, data] : entries)
	{
		zip_source_t *source = zip_source_buffer(zip, data.data(), data.size(), 0);
		if (source == nullptr || zip_file_add(zip, ("PPSA99247/" + name).c_str(), source, ZIP_FL_OVERWRITE) < 0)
		{
			fprintf(stderr, "cannot add %s\n", name.c_str());
			exit(2);
		}
	}
	if (zip_close(zip) != 0)
	{
		fprintf(stderr, "cannot write %s\n", path.c_str());
		exit(2);
	}
	return path;
}

// GitHub's answer: these releases.
void publish(std::vector<const Release *> releases)
{
	nlohmann::json list = nlohmann::json::array();
	for (const Release *r : releases)
	{
		const std::string zip = server + "/PSFlyCast-" + r->tag + ".zip";
		struct stat st{};
		stat(zip.c_str(), &st);
		list.push_back({
			{ "tag_name", r->tag }, { "draft", false }, { "published_at", "2026-12-01T10:00:00Z" },
			{ "body", "## Changes\n- **Something new in " + r->tag + ".** More.\n" },
			{ "assets", nlohmann::json::array({ {
				{ "name", "PSFlyCast-" + r->tag + ".zip" },
				{ "browser_download_url", "https://github.com/Press5elect/PSFlycast/releases/download/" + r->tag + "/PSFlyCast-" + r->tag + ".zip" },
				{ "size", (uint64_t)st.st_size },
				{ "digest", "sha256:" + up::test::sha256(zip) },
			} }) },
		});
	}
	std::lock_guard<std::mutex> hold(mock::lock);
	mock::status = 200;
	mock::releases = list.dump();
}

bool marked(const std::string& words)
{
	std::lock_guard<std::mutex> hold(mock::lock);
	for (const std::string& line : mock::marks)
		if (line.find(words) != std::string::npos)
			return true;
	return false;
}

void clearMarks()
{
	std::lock_guard<std::mutex> hold(mock::lock);
	mock::marks.clear();
}

// ---- the title

void waitIdle()
{
	const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(60);
	while (!up::test::idle())
	{
		if (std::chrono::steady_clock::now() > until)
		{
			fprintf(stderr, "the updater did not finish (%s)\n", scene.c_str());
			exit(2);
		}
		std::this_thread::sleep_for(std::chrono::milliseconds(2));
	}
}

// A new folder with release `r` copied in by hand, and the user's files.
void fresh(const Release& r)
{
	removeTree(root);
	mkdir(root.c_str(), 0777);
	for (const auto& [name, data] : r.files)
		writeFile(root + name, data);
	for (const auto& [name, data] : userFiles)
		writeFile(root + name, data);
}

// Which release's program is in the folder.
const Release *running()
{
	const std::string program = readFile(root + "eboot.bin");
	for (const Release *r : all)
		if (program == r->files.at("eboot.bin"))
			return r;
	return nullptr;
}

// A start of the title, by the build whose program is in the folder. `ask`: the option to look
// for an update at the start is on.
void start(bool ask = false)
{
	waitIdle();
	const Release *r = running();
	if (r == nullptr)
	{
		fprintf(stderr, "no release's program in the folder (%s)\n", scene.c_str());
		exit(2);
	}
	up::test::reset();
	up::test::pretend(r->version, r->build);
	ps5::options().updateCheck = ask;
	up::init();
	waitIdle();
}

void checkNow()
{
	up::check();
	waitIdle();
}

// The title's folder is release `r`, whole and nothing more (but `stray`: files an install cut
// short added, which a version before it does not take away), and the user's files are as they were.
bool titleIs(const Release& r, const std::set<std::string>& stray = {})
{
	bool same = true;
	std::set<std::string> present;
	listFiles(root, "", present);
	for (const auto& [name, data] : r.files)
		if (readFile(root + name) != data || present.count(name) == 0)
		{
			fprintf(stderr, "  (%s) %s is not %s's\n", scene.c_str(), name.c_str(), r.tag.c_str());
			same = false;
		}
	for (const auto& [name, data] : userFiles)
		if (readFile(root + name) != data)
		{
			fprintf(stderr, "  (%s) the user's %s was changed\n", scene.c_str(), name.c_str());
			same = false;
		}
	for (const std::string& name : present)
	{
		if (r.files.count(name) != 0 || userFiles.count(name) != 0 || stray.count(name) != 0
				|| name.rfind("update/", 0) == 0 || name.rfind(".previous/", 0) == 0 || name == "data/update-skip.txt")
			continue;
		fprintf(stderr, "  (%s) %s should not be in the folder\n", scene.c_str(), name.c_str());
		same = false;
	}
	return same;
}

// Installs the newest published release from the running build, then starts the title.
bool installAndStart()
{
	checkNow();
	up::install();
	waitIdle();
	const bool installed = up::status().phase == Phase::Installed;
	start();
	return installed;
}

// v1.0.0, updated to v1.1.0 and started: v1.0.0 is kept.
void updatedOnce()
{
	fresh(v100);
	publish({ &v110, &v100 });
	start();
	installAndStart();
}

// ---- the tests

void testBasics()
{
	scene = "basics";
	writeFile(work + "/abc", "abc");
	CHECK(up::test::sha256(work + "/abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
}

void testInstall()
{
	scene = "install";
	fresh(v100);
	publish({ &v110, &v100 });
	start(true);
	CHECK(up::status().phase == Phase::Available);
	CHECK(up::status().latest == "v1.1.0");
	CHECK(up::status().previous.empty());
	CHECK(up::offerAtStart());
	up::install();
	waitIdle();
	CHECK(up::status().phase == Phase::Installed);
	CHECK(!up::status().back);
	CHECK(titleIs(v110));
	CHECK(exists(root + "update/installed.txt"));
	CHECK(readFile(root + "update/old/eboot.bin") == v100.files.at("eboot.bin"));
	CHECK(readFile(root + "update/installed.txt").find("added extra/new.txt") != std::string::npos);
	// The next start is v1.1.0's: v1.0.0 is kept, by a rename.
	clearMarks();
	start(true);
	CHECK(titleIs(v110));
	CHECK(!exists(root + "update"));
	CHECK(exists(root + ".previous/manifest"));
	CHECK(!exists(root + ".previous/files/extra/new.txt"));
	CHECK(readFile(root + ".previous/files/eboot.bin") == v100.files.at("eboot.bin"));
	CHECK(up::status().previous == "v1.0.0 (build 10)");
	uint64_t bytes = 0;
	for (const auto& [name, data] : v100.files)
		bytes += data.size();
	CHECK(up::status().previousBytes == bytes);
	CHECK(up::status().phase == Phase::UpToDate);
	CHECK(up::test::updatedThisStart() || up::whatsNew());
	CHECK(marked("v1.0.0 (build 10) is kept in .previous"));
	const std::string manifest = readFile(root + ".previous/manifest");
	CHECK(manifest.rfind("PSFlyCast kept build 1\nname v1.0.0 (build 10)\nby from 1.1.0 build 20\n", 0) == 0);
	CHECK(manifest.find("added extra/new.txt\n") != std::string::npos);
	CHECK(manifest.find("file " + up::test::sha256(root + ".previous/files/eboot.bin") + " "
			+ std::to_string(v100.files.at("eboot.bin").size()) + " eboot.bin\n") != std::string::npos);
	// The ZIP's emu.cfg and games/ were left out.
	CHECK(!exists(root + "games/demo.cdi"));
}

void testGoBack()
{
	scene = "go back";
	updatedOnce();
	CHECK(up::status().previous == "v1.0.0 (build 10)");
	clearMarks();
	up::goBack();
	waitIdle();
	const up::Status now = up::status();
	CHECK(now.phase == Phase::Installed);
	CHECK(now.back);
	CHECK(now.latest == "v1.0.0 (build 10)");
	CHECK(now.previous.empty());
	CHECK(titleIs(v100));
	CHECK(!exists(root + "extra/new.txt"));
	CHECK(!exists(root + ".previous"));
	CHECK(readFile(root + "data/update-skip.txt") == "v1.1.0\n");
	CHECK(marked("the kept copy of v1.0.0 (build 10) is sound"));
	// An update or a going back again waits for the start.
	up::goBack();
	waitIdle();
	CHECK(up::status().phase == Phase::Installed);
	// The start after it is v1.0.0's: nothing is kept; v1.1.0 is not offered at the start.
	start(true);
	CHECK(titleIs(v100));
	CHECK(!exists(root + "update"));
	CHECK(!exists(root + ".previous"));
	CHECK(up::status().previous.empty());
	CHECK(!up::test::updatedThisStart());
	CHECK(up::status().phase == Phase::Available);
	CHECK(up::status().latest == "v1.1.0");
	CHECK(!up::offerAtStart());

	scene = "a second update after going back";
	// A newer release is offered at the start again, and installs; v1.0.0 is kept again.
	makeZip(v120);
	publish({ &v120, &v110, &v100 });
	start(true);
	CHECK(up::status().latest == "v1.2.0");
	CHECK(up::offerAtStart());
	up::install();
	waitIdle();
	CHECK(up::status().phase == Phase::Installed);
	start();
	CHECK(titleIs(v120));
	CHECK(up::status().previous == "v1.0.0 (build 10)");
	const std::string manifest = readFile(root + ".previous/manifest");
	CHECK(manifest.find("added extra/new.txt\n") != std::string::npos);
	CHECK(manifest.find("added extra/deeper/more.txt\n") != std::string::npos);
	up::goBack();
	waitIdle();
	CHECK(up::status().phase == Phase::Installed);
	start();
	CHECK(titleIs(v100));
	CHECK(!exists(root + "extra/deeper/more.txt"));

	scene = "one kept, the newest";
	// v1.0.0 -> v1.1.0 -> v1.2.0: v1.1.0 is kept in v1.0.0's place; going back to it takes
	// away only what v1.2.0 added.
	fresh(v100);
	publish({ &v110, &v100 });
	start();
	installAndStart();
	publish({ &v120, &v110, &v100 });
	installAndStart();
	CHECK(titleIs(v120));
	CHECK(up::status().previous == "v1.1.0 (build 20)");
	const std::string second = readFile(root + ".previous/manifest");
	CHECK(second.find("added extra/deeper/more.txt\n") != std::string::npos);
	CHECK(second.find("added extra/new.txt\n") == std::string::npos);
	up::goBack();
	waitIdle();
	start();
	CHECK(titleIs(v110));
	CHECK(exists(root + "extra/new.txt"));
	CHECK(!exists(root + "extra/deeper/more.txt"));
	CHECK(readFile(root + "data/update-skip.txt") == "v1.2.0\n");
}

// An install cut short at each of its changes to the folder, then the next start.
void testInstallCut()
{
	int cuts = 0;
	for (int n = 1; n < 200; n++)
	{
		scene = "install cut before change " + std::to_string(n);
		fresh(v100);
		publish({ &v110, &v100 });
		start();
		checkNow();
		up::test::cutBefore(n);
		up::install();
		waitIdle();
		const bool wasCut = up::test::wasCutShort();
		up::test::cutBefore(0);
		if (!wasCut)
		{
			CHECK(up::status().phase == Phase::Installed);
			break;
		}
		cuts++;
		const Release *next = running();
		start();
		CHECK(!exists(root + "update"));
		if (next == &v110)
		{
			CHECK(titleIs(v110));
			CHECK(up::status().previous == "v1.0.0 (build 10)");
		}
		else
		{
			CHECK(next == &v100);
			// A file the update added stays (a version before it does not know to take it away).
			CHECK(titleIs(v100, { "extra/new.txt" }));
			CHECK(up::status().previous.empty());
			// And the update goes through afterwards.
			CHECK(installAndStart());
			CHECK(titleIs(v110));
			CHECK(up::status().previous == "v1.0.0 (build 10)");
		}
	}
	scene = "install cuts";
	CHECK(cuts >= 15);
	printf("  an install cut at each of its %d changes, then started\n", cuts);

	// The start that keeps the version before, cut short at each of its changes.
	cuts = 0;
	for (int n = 1; n < 20; n++)
	{
		scene = "keeping cut before change " + std::to_string(n);
		fresh(v100);
		publish({ &v110, &v100 });
		start();
		checkNow();
		up::install();
		waitIdle();
		up::test::cutBefore(n);
		start();
		const bool wasCut = up::test::wasCutShort();
		up::test::cutBefore(0);
		if (!wasCut)
		{
			CHECK(up::status().previous == "v1.0.0 (build 10)");
			break;
		}
		cuts++;
		start();
		CHECK(titleIs(v110));
		CHECK(!exists(root + "update"));
		// Kept whole, or not at all.
		CHECK(up::status().previous == "v1.0.0 (build 10)" || !exists(root + ".previous"));
	}
	scene = "keeping cuts";
	CHECK(cuts >= 3);
}

// A going back cut short at each of its changes, then the next start.
void testGoBackCut()
{
	int cuts = 0, backs = 0;
	for (int n = 1; n < 200; n++)
	{
		scene = "going back cut before change " + std::to_string(n);
		updatedOnce();
		up::test::cutBefore(n);
		up::goBack();
		waitIdle();
		const bool wasCut = up::test::wasCutShort();
		up::test::cutBefore(0);
		if (!wasCut)
		{
			CHECK(up::status().phase == Phase::Installed);
			break;
		}
		cuts++;
		const Release *next = running();
		start();
		CHECK(!exists(root + "update"));
		if (next == &v100)
		{
			// Gone back: the program was the last file.
			backs++;
			CHECK(titleIs(v100));
			CHECK(!exists(root + ".previous"));
		}
		else
		{
			// As it was, and the kept copy whole again: going back works.
			CHECK(next == &v110);
			CHECK(titleIs(v110));
			CHECK(up::status().previous == "v1.0.0 (build 10)");
			up::goBack();
			waitIdle();
			CHECK(up::status().phase == Phase::Installed);
			start();
			CHECK(titleIs(v100));
		}
	}
	scene = "going back cuts";
	CHECK(cuts >= 15);
	CHECK(backs >= 1);
	printf("  a going back cut at each of its %d changes, then started\n", cuts);

	// A kept file the title does not have (taken away by hand): put in place without a copy of
	// the title's to put back; a going back cut short returns it to .previous all the same.
	cuts = 0;
	for (int n = 1; n < 200; n++)
	{
		scene = "going back to a file the title lacks, cut before change " + std::to_string(n);
		updatedOnce();
		unlink((root + "cheats/one.cht").c_str());
		up::test::cutBefore(n);
		up::goBack();
		waitIdle();
		const bool wasCut = up::test::wasCutShort();
		up::test::cutBefore(0);
		if (!wasCut)
		{
			CHECK(up::status().phase == Phase::Installed);
			start();
			CHECK(titleIs(v100));
			break;
		}
		cuts++;
		const Release *next = running();
		start();
		CHECK(!exists(root + "update"));
		if (next == &v100)
			CHECK(titleIs(v100));
		else
		{
			CHECK(next == &v110);
			CHECK(!exists(root + "cheats/one.cht"));
			CHECK(readFile(root + ".previous/files/cheats/one.cht") == v100.files.at("cheats/one.cht"));
			CHECK(up::status().previous == "v1.0.0 (build 10)");
		}
	}
	scene = "going back to a file the title lacks, cuts";
	CHECK(cuts >= 15);

	// The start that puts a going back cut short right again, itself cut at each of its changes:
	// at no point is a file of the title missing, and the next start finishes it.
	int recoveries = 0;
	for (int n = 1; n < 200; n++)
	{
		bool goneBack = false;
		for (int m = 1; m < 100; m++)
		{
			scene = "going back cut before change " + std::to_string(n) + ", its recovery before " + std::to_string(m);
			updatedOnce();
			up::test::cutBefore(n);
			up::goBack();
			waitIdle();
			if (!up::test::wasCutShort())
			{
				up::test::cutBefore(0);
				goneBack = true;
				break;
			}
			up::test::cutBefore(m);
			start();
			const bool recoveryCut = up::test::wasCutShort();
			up::test::cutBefore(0);
			if (!recoveryCut)
				break;
			recoveries++;
			// Every file of the title is there, of one build or the other.
			for (const auto& [name, data] : v100.files)
			{
				const std::string now = readFile(root + name);
				CHECK(exists(root + name));
				CHECK(now == data || now == v110.files.at(name));
			}
			start();
			CHECK(!exists(root + "update"));
			CHECK(titleIs(v110));
			CHECK(up::status().previous == "v1.0.0 (build 10)");
		}
		if (goneBack)
			break;
	}
	scene = "going back recoveries cut";
	CHECK(recoveries >= 10);
	printf("  the recovery of a going back cut at each of its %d changes, then started\n", recoveries);

	// The recovery of a going back cut short, its copies back to .previous failing (the drive
	// full): each kept file is moved back instead, never renamed over; the kept build stays whole.
	int failedCopies = 0;
	for (int n = 1; n < 200; n++)
	{
		scene = "going back cut before change " + std::to_string(n) + ", its recovery's copies failing";
		updatedOnce();
		up::test::cutBefore(n);
		up::goBack();
		waitIdle();
		const bool wasCut = up::test::wasCutShort();
		up::test::cutBefore(0);
		if (!wasCut)
			break;
		const Release *next = running();
		up::test::failCopiesTo({ ".previous/files/" });
		start();
		up::test::failCopiesTo({});
		CHECK(!exists(root + "update"));
		if (next == &v100)
			CHECK(titleIs(v100));
		else
		{
			failedCopies++;
			CHECK(titleIs(v110));
			CHECK(up::status().previous == "v1.0.0 (build 10)");
			up::goBack();
			waitIdle();
			CHECK(up::status().phase == Phase::Installed);
			start();
			CHECK(titleIs(v100));
		}
	}
	scene = "going back recoveries, copies failing";
	CHECK(failedCopies >= 10);
}

void testRefused()
{
	scene = "a kept file changed";
	updatedOnce();
	{
		std::string readme = readFile(root + ".previous/files/README.md");
		CHECK(readme.size() > 100);
		if (readme.size() > 100)
			readme[100] ^= 1;
		writeFile(root + ".previous/files/README.md", readme);
	}
	CHECK(up::status().previous == "v1.0.0 (build 10)");		// the same size: seen when it is checked
	up::goBack();
	waitIdle();
	up::Status now = up::status();
	CHECK(now.phase == Phase::Failed);
	CHECK(now.back);
	CHECK(now.restored);
	CHECK(now.error.find("damaged (README.md") != std::string::npos);
	CHECK(now.error.find("removed") != std::string::npos);
	CHECK(now.previous.empty());
	CHECK(!exists(root + ".previous"));
	CHECK(!exists(root + "update"));
	CHECK(titleIs(v110));
	CHECK(!exists(root + "data/update-skip.txt"));

	scene = "a kept file missing";
	updatedOnce();
	unlink((root + ".previous/files/shaders/a.bin").c_str());
	up::goBack();
	waitIdle();
	now = up::status();
	CHECK(now.phase == Phase::Failed);
	CHECK(now.error.find("incomplete (shaders/a.bin)") != std::string::npos);
	CHECK(titleIs(v110));
	CHECK(!exists(root + ".previous"));

	scene = "a kept file missing, seen at the start";
	updatedOnce();
	unlink((root + ".previous/files/README.md").c_str());
	start();
	CHECK(up::status().previous.empty());
	CHECK(!exists(root + ".previous"));
	CHECK(marked("cannot be gone back to"));

	scene = "a damaged list";
	updatedOnce();
	{
		std::string manifest = readFile(root + ".previous/manifest");
		manifest += "file 12 ../../etc/passwd\n";
		writeFile(root + ".previous/manifest", manifest);
	}
	start();
	CHECK(up::status().previous.empty());
	CHECK(!exists(root + ".previous"));

	scene = "a list naming a file outside the title's";
	updatedOnce();
	{
		std::string manifest = readFile(root + ".previous/manifest");
		manifest += "added games/game.cdi\n";
		writeFile(root + ".previous/manifest", manifest);
	}
	start();
	CHECK(up::status().previous.empty());
	CHECK(readFile(root + "games/game.cdi") == "a game");

	scene = "a folder copied over by hand";
	updatedOnce();
	for (const auto& [name, data] : v120.files)
		writeFile(root + name, data);
	start();
	CHECK(up::status().previous.empty());
	CHECK(!exists(root + ".previous"));

	scene = "nothing kept";
	fresh(v100);
	start();
	up::goBack();
	waitIdle();
	CHECK(up::status().phase == Phase::Idle);
	CHECK(titleIs(v100));
}

// A going back the console refuses half way (a folder where a kept file goes): every file
// back, the kept copy whole again.
void testGoBackRefusedHalfWay()
{
	scene = "going back refused half way";
	updatedOnce();
	unlink((root + "sce_sys/param.json").c_str());
	writeFile(root + "sce_sys/param.json/in-the-way", "x");
	up::goBack();
	waitIdle();
	const up::Status now = up::status();
	CHECK(now.phase == Phase::Failed);
	CHECK(now.back);
	CHECK(now.restored);
	CHECK(now.error.find("sce_sys/param.json") != std::string::npos);
	CHECK(!exists(root + "update"));
	CHECK(readFile(root + "eboot.bin") == v110.files.at("eboot.bin"));
	CHECK(readFile(root + "README.md") == v110.files.at("README.md"));
	CHECK(readFile(root + "extra/new.txt") == v110.files.at("extra/new.txt"));
	CHECK(now.previous == "v1.0.0 (build 10)");
	removeTree(root + "sce_sys/param.json");
	writeFile(root + "sce_sys/param.json", v110.files.at("sce_sys/param.json"));
	up::goBack();
	waitIdle();
	CHECK(up::status().phase == Phase::Installed);
	start();
	CHECK(titleIs(v100));

	// The same, and the kept files' copies back to .previous fail as well (the drive full): each
	// is moved back instead, so the kept build is whole and can still be gone back to.
	scene = "going back refused half way, the copies back failing";
	updatedOnce();
	unlink((root + "sce_sys/param.json").c_str());
	writeFile(root + "sce_sys/param.json/in-the-way", "x");
	up::test::failCopiesTo({ ".previous/files/" });
	up::goBack();
	waitIdle();
	up::test::failCopiesTo({});
	{
		const up::Status failed = up::status();
		CHECK(failed.phase == Phase::Failed);
		CHECK(failed.restored);
		CHECK(failed.previous == "v1.0.0 (build 10)");
	}
	CHECK(!exists(root + "update"));
	CHECK(readFile(root + "eboot.bin") == v110.files.at("eboot.bin"));
	CHECK(readFile(root + "README.md") == v110.files.at("README.md"));
	CHECK(marked("moved back instead"));
	removeTree(root + "sce_sys/param.json");
	writeFile(root + "sce_sys/param.json", v110.files.at("sce_sys/param.json"));
	up::goBack();
	waitIdle();
	CHECK(up::status().phase == Phase::Installed);
	start();
	CHECK(titleIs(v100));
}

void testRoom()
{
	scene = "too little room to keep";
	fresh(v100);
	publish({ &v110, &v100 });
	start();
	checkNow();
	up::install();
	waitIdle();
	up::test::setFree(100ll << 20);
	start();
	up::test::setFree(-2);
	CHECK(titleIs(v110));
	CHECK(!exists(root + "update"));
	CHECK(!exists(root + ".previous"));
	CHECK(up::status().previous.empty());

	scene = "the kept copy makes room for a download";
	updatedOnce();
	makeZip(v120);
	publish({ &v120, &v110, &v100 });
	checkNow();
	up::test::setFree(10ll << 20);
	up::install();
	waitIdle();
	up::test::setFree(-2);
	CHECK(up::status().phase == Phase::Installed);
	CHECK(marked("removed to make room"));
	CHECK(up::status().previous.empty());
	start();
	CHECK(titleIs(v120));
	CHECK(up::status().previous == "v1.1.0 (build 20)");

	scene = "room enough: the kept copy stays for a download";
	updatedOnce();
	clearMarks();
	checkNow();
	up::install();		// v1.1.0 again: room enough
	waitIdle();
	CHECK(!marked("removed to make room"));
	CHECK(up::status().previous == "v1.0.0 (build 10)");
	publish({ &v110, &v100 });
}

// Install again: the running build put in place over itself keeps what was kept.
void testInstallAgain()
{
	scene = "install again";
	updatedOnce();
	// A damaged file the install again is to repair.
	writeFile(root + "README.md", "damaged");
	checkNow();
	CHECK(up::status().phase == Phase::UpToDate);
	up::install();
	waitIdle();
	CHECK(up::status().phase == Phase::Installed);
	clearMarks();
	start();
	// Not taken for an install cut short: the repaired file stays, What's new is shown.
	CHECK(titleIs(v110));
	CHECK(!marked("was stopped while its files were put in place"));
	CHECK(up::test::updatedThisStart() || up::whatsNew());
	CHECK(!exists(root + "update"));
	CHECK(up::status().previous == "v1.0.0 (build 10)");
	up::goBack();
	waitIdle();
	start();
	CHECK(titleIs(v100));

	// Installed again, cut short at each change: the title whole (the damaged file repaired or
	// still damaged, nothing else), the kept version still kept.
	int cuts = 0;
	for (int n = 1; n < 200; n++)
	{
		scene = "install again cut before change " + std::to_string(n);
		updatedOnce();
		writeFile(root + "README.md", "damaged");
		checkNow();
		up::test::cutBefore(n);
		up::install();
		waitIdle();
		const bool wasCut = up::test::wasCutShort();
		up::test::cutBefore(0);
		if (!wasCut)
			break;
		cuts++;
		start();
		CHECK(!exists(root + "update"));
		const std::string readme = readFile(root + "README.md");
		CHECK(readme == "damaged" || readme == v110.files.at("README.md"));
		writeFile(root + "README.md", v110.files.at("README.md"));
		CHECK(titleIs(v110));
		CHECK(up::status().previous == "v1.0.0 (build 10)");
	}
	scene = "install again cuts";
	CHECK(cuts >= 15);
}
// What a build before installed.txt had a second line left: the update in place, and a one-line
// installed.txt written after the program. Taken as installed, not as cut short.
void testOneLineMarker()
{
	scene = "a one-line installed.txt";
	fresh(v110);
	for (const auto& [name, data] : v100.files)
		writeFile(root + "update/old/" + name, data);
	writeFile(root + "update/installed.txt", "v1.1.0\n");
	publish({ &v110, &v100 });
	start();
	CHECK(titleIs(v110));
	CHECK(!exists(root + "update"));
	CHECK(up::status().previous == "v1.0.0 (build 10)");

	scene = "an update stopped before its program, no installed.txt";
	fresh(v100);
	writeFile(root + "update/old/README.md", v100.files.at("README.md"));
	writeFile(root + "README.md", v110.files.at("README.md"));
	writeFile(root + "update/new/eboot.bin", v110.files.at("eboot.bin"));
	start();
	CHECK(titleIs(v100));
	CHECK(!exists(root + "update"));
}
}

int main(int argc, char **argv)
{
	if (argc < 3)
	{
		fprintf(stderr, "usage: update_test <work folder> <name>\n");
		return 2;
	}
	work = argv[1];
	removeTree(work);
	mkdir(work.c_str(), 0777);
	root = work + "/PPSA99247/";
	server = work + "/server";
	mkdir(server.c_str(), 0777);
	ps5::rootDir = root;
	{
		std::lock_guard<std::mutex> hold(mock::lock);
		mock::server = server;
	}
	for (const Release *r : { &v100, &v110 })
		makeZip(*r);

	testBasics();
	testInstall();
	testGoBack();
	testInstallCut();
	testGoBackCut();
	testRefused();
	testGoBackRefusedHalfWay();
	testRoom();
	testInstallAgain();
	testOneLineMarker();
	waitIdle();

	if (failures != 0)
	{
		printf("update (%s): %d of %d checks FAILED\n", argv[2], failures, checks);
		return 1;
	}
	printf("update (%s): %d checks passed\n", argv[2], checks);
	return 0;
}
