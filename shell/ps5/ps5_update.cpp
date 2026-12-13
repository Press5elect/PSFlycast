/*
	PSFlyCast - updating the title from its releases on GitHub.

	Copyright 2026 Press5elect and the PSFlyCast contributors
	SPDX-License-Identifier: GPL-2.0-or-later

	A release is a ZIP of the title's folder, published on the project's
	GitHub page with its SHA-256 beside it. Updating is what the release notes
	tell the user to do by hand - copy the ZIP's PPSA99247 folder over the one
	on the console - done by the title itself:

	  1. Ask GitHub for the project's releases (one HTTPS request, the
	     console's own client, ps5_covers.cpp) and take the one with the
	     highest version: its tag, its notes, the ZIP's address, size and
	     SHA-256. Drafts are left out; pre-releases are not.
	  2. Download the ZIP to <root>/update/, and check its size and SHA-256.
	     A ZIP that is not the one the release names is deleted.
	  3. Unpack it to <root>/update/new/. libzip checks each file against the
	     ZIP's own checksum as it is read.
	  4. Put the files in place: each file of the title that the ZIP has is
	     copied to <root>/update/old/, and the new one renamed over it. A
	     rename over a file is whole or not done, so at no moment is a file
	     of the title missing. Before the program, update/installed.txt is
	     written: the new tag, and which build wrote it. The running eboot.bin
	     is replaced like the rest: the console goes on running the file it
	     opened, and starts the new one next time. If any step is refused,
	     every file already replaced gets its copy back, and the title is as
	     it was.
	  5. The next start, which is the new version's, keeps update/old as the
	     build before (below) and deletes the rest of <root>/update/.
	     A start of the build that wrote installed.txt, or one with update/old
	     and no installed.txt, is the old program's: the update was stopped
	     half way, and the copies in update/old are put back.
	     (A version from before build 40 does not know to: after going back
	     to one, the folder stays until a newer version starts.)

	The build before, kept (after PSSwanStation's 10b4640, itself after OGBox's
	4bd791d, 7f8268c and 4564298; OGBox by Press5elect). The start that
	finds an update in place does not delete update/old: it becomes
	<root>/.previous/files/ by a rename (no copy is made), and
	<root>/.previous/manifest is written last, once files/ is whole:
	    PSFlyCast kept build 1
	    name v1.4.2 (build 110)        the build kept, as the dialog names it
	    by from 1.4.3 build 118        the build that kept it: it is offered
	                                   only while that one runs
	    file <SHA-256> <bytes> <path>  each file of files/
	    added <path>                   each file the update added, which a
	                                   going back takes away
	Not kept when the drive would be left with under 256 MB free, nor for an
	install of the build that runs; removed when a download may need the room,
	and at a start when it cannot be offered. goBack() checks every file
	against the manifest and puts them back through swapIn, as an update's:
	update/goback.txt first (an update cut half way that has it returns the
	kept files to .previous/files/ as it puts this build's back), and
	installed.txt with a third line, "back": the start after it deletes
	update/ and keeps nothing. The build gone back from is then skipped
	(not offered at the start; Settings still offers it).

	Only what a release ZIP has is replaced. Whatever is the user's is never
	touched, whatever a ZIP says: games, bios, covers, data, logs, patches,
	the settings (*.cfg) and logo.png.

	Every step is a line of flycast-boot.log ("update: ..."), with errno where
	a file operation failed.
*/
#include "ps5_frontend.h"
#include "ps5_build.h"
#include "ps5_diag.h"

#include "json.hpp"
#include <zip.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <mutex>
#include <string>
#include <set>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <thread>
#include <unistd.h>
#include <vector>

namespace ps5::update
{
namespace
{

// The project's releases, newest first. (GitHub's "latest release" leaves out
// the ones marked pre-release, which this project's have been.)
constexpr const char *ReleasesUrl = "https://api.github.com/repos/Press5elect/PSFlycast/releases?per_page=20";
constexpr const char *TitleFolder = "PPSA99247/";

// ---- SHA-256 (FIPS 180-4)

struct Sha256
{
	uint32_t state[8] = { 0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19 };
	uint8_t block[64];
	size_t filled = 0;
	uint64_t length = 0;

	static uint32_t rotr(uint32_t v, int n) { return (v >> n) | (v << (32 - n)); }

	void transform(const uint8_t *p)
	{
		static const uint32_t k[64] = {
			0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
			0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
			0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
			0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
			0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
			0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
			0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
			0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
		};
		uint32_t w[64];
		for (int i = 0; i < 16; i++)
			w[i] = ((uint32_t)p[i * 4] << 24) | ((uint32_t)p[i * 4 + 1] << 16) | ((uint32_t)p[i * 4 + 2] << 8) | p[i * 4 + 3];
		for (int i = 16; i < 64; i++)
		{
			const uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
			const uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
			w[i] = w[i - 16] + s0 + w[i - 7] + s1;
		}
		uint32_t a = state[0], b = state[1], c = state[2], d = state[3], e = state[4], f = state[5], g = state[6], h = state[7];
		for (int i = 0; i < 64; i++)
		{
			const uint32_t t1 = h + (rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25)) + ((e & f) ^ (~e & g)) + k[i] + w[i];
			const uint32_t t2 = (rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
			h = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
		}
		state[0] += a; state[1] += b; state[2] += c; state[3] += d; state[4] += e; state[5] += f; state[6] += g; state[7] += h;
	}

	void add(const uint8_t *data, size_t size)
	{
		length += size;
		while (size > 0)
		{
			const size_t n = std::min(size, sizeof(block) - filled);
			memcpy(block + filled, data, n);
			filled += n;
			data += n;
			size -= n;
			if (filled == sizeof(block))
			{
				transform(block);
				filled = 0;
			}
		}
	}

	std::string hex()
	{
		const uint64_t bits = length * 8;
		const uint8_t one = 0x80, zero = 0;
		add(&one, 1);
		while (filled != 56)
			add(&zero, 1);
		uint8_t size[8];
		for (int i = 0; i < 8; i++)
			size[i] = (uint8_t)(bits >> (56 - 8 * i));
		add(size, 8);
		char text[65];
		for (int i = 0; i < 8; i++)
			snprintf(text + i * 8, 9, "%08x", state[i]);
		return text;
	}
};

// A file's SHA-256 in lower-case hex, or "" when it cannot be read.
std::string sha256Of(const std::string& path)
{
	FILE *f = fopen(path.c_str(), "rb");
	if (f == nullptr)
		return "";
	Sha256 sum;
	std::vector<uint8_t> buffer(256 * 1024);
	size_t n;
	while ((n = fread(buffer.data(), 1, buffer.size(), f)) > 0)
		sum.add(buffer.data(), n);
	const bool failed = ferror(f) != 0;
	fclose(f);
	return failed ? "" : sum.hex();
}

// ---- versions

// "v1.0.2" or "1.0.2" as numbers; missing parts are 0. A fifth number ranks
// what follows them: a version with nothing after its numbers is the release
// itself and ranks above every candidate of it ("v1.1.0-rc2" is over
// "v1.1.0-rc1" and under "v1.1.0"); a candidate's rank is the number its
// suffix ends with.
constexpr int FinalRank = 1000000;

std::vector<int> versionParts(const std::string& text)
{
	std::vector<int> parts;
	size_t at = !text.empty() && (text[0] == 'v' || text[0] == 'V') ? 1 : 0;
	while (at < text.size() && parts.size() < 4)
	{
		if (text[at] < '0' || text[at] > '9')
			break;
		int value = 0;
		while (at < text.size() && text[at] >= '0' && text[at] <= '9')
			value = std::min(value * 10 + (text[at++] - '0'), 1000000);
		parts.push_back(value);
		if (at < text.size() && text[at] == '.')
			at++;
		else
			break;
	}
	const bool numbered = !parts.empty();
	parts.resize(4, 0);
	int rank = FinalRank;
	if (numbered && at < text.size())
	{
		// "-rc1", "-rc.2", "-beta": the digits it ends with, 0 when it has none.
		size_t digits = text.size();
		while (digits > at && text[digits - 1] >= '0' && text[digits - 1] <= '9')
			digits--;
		rank = 0;
		for (size_t i = digits; i < text.size(); i++)
			rank = std::min(rank * 10 + (text[i] - '0'), FinalRank - 1);
	}
	parts.push_back(rank);
	return parts;
}

// A candidate of a release ("v1.1.0-rc1"), not the release itself.
bool isCandidate(const std::string& tag)
{
	return versionParts(tag)[4] != FinalRank;
}

// Under 0, 0 or over 0 as a is older than, the same as or newer than b.
int compareVersions(const std::string& a, const std::string& b)
{
	const std::vector<int> pa = versionParts(a), pb = versionParts(b);
	for (size_t i = 0; i < pa.size(); i++)
		if (pa[i] != pb[i])
			return pa[i] < pb[i] ? -1 : 1;
	return 0;
}

// ---- a release, from GitHub's answer

struct Release
{
	std::string tag;			// "v1.0.2"
	std::string asset;			// "PSFlyCast-v1.0.2.zip"
	std::string url;
	uint64_t size = 0;
	std::string sha256;			// lower-case hex, or empty when the release names none
	std::vector<std::string> notes;
	std::string body;			// the notes as written (Markdown), for What's new
	std::string date;			// "2026-11-29", when it was published; "" when not said
};

bool endsWith(const std::string& text, const char *end)
{
	const size_t n = strlen(end);
	return text.size() >= n && text.compare(text.size() - n, n, end) == 0;
}

std::string lower(std::string text)
{
	for (char& c : text)
		c = (char)tolower((unsigned char)c);
	return text;
}

// What changed, from the notes: the heading of each entry of their lists
// ("- **Heading.** More about it" gives "Heading"), the first few.
std::vector<std::string> notesOf(const std::string& body)
{
	std::vector<std::string> notes;
	// From where the changes begin: what is above that heading (the notice
	// every release's notes open with) has lists of its own.
	size_t at = 0;
	for (const char *heading : { "\n## Changes", "\n## What's new", "\n## Highlights" })
		if (const size_t found = body.find(heading); found != std::string::npos)
		{
			at = found + 1;
			break;
		}
	while (at < body.size() && notes.size() < 4)
	{
		size_t end = body.find('\n', at);
		if (end == std::string::npos)
			end = body.size();
		std::string line = body.substr(at, end - at);
		at = end + 1;
		if (line.rfind("- **", 0) != 0)
			continue;
		const size_t close = line.find("**", 4);
		if (close == std::string::npos || close <= 4)
			continue;
		std::string heading = line.substr(4, close - 4);
		while (!heading.empty() && (heading.back() == '.' || heading.back() == ' '))
			heading.pop_back();
		if (!heading.empty())
			notes.push_back(heading);
	}
	return notes;
}

// The SHA-256 the notes give for a file: "SHA-256 of `name`: `hex`".
std::string sha256InNotes(const std::string& body, const std::string& name)
{
	const size_t named = body.find("`" + name + "`");
	if (named == std::string::npos)
		return "";
	const size_t open = body.find('`', named + name.size() + 2);
	if (open == std::string::npos || open > named + name.size() + 8)
		return "";
	const size_t close = body.find('`', open + 1);
	if (close == std::string::npos || close - open - 1 != 64)
		return "";
	const std::string hex = lower(body.substr(open + 1, 64));
	return hex.find_first_not_of("0123456789abcdef") == std::string::npos ? hex : "";
}

// One release of GitHub's list. False when it is not one to install: a
// draft, or one with no ZIP of the title.
bool readRelease(const nlohmann::json& entry, Release& release, std::string& why)
{
	if (!entry.is_object() || !entry.contains("tag_name") || !entry["tag_name"].is_string())
	{
		why = "GitHub's answer names no release";
		return false;
	}
	release = Release{};
	release.tag = entry["tag_name"].get<std::string>();
	if (entry.contains("draft") && entry["draft"].is_boolean() && entry["draft"].get<bool>())
	{
		why = release.tag + " is a draft";
		return false;
	}
	const std::string body = entry.contains("body") && entry["body"].is_string() ? entry["body"].get<std::string>() : "";
	release.notes = notesOf(body);
	release.body = body;
	if (entry.contains("published_at") && entry["published_at"].is_string())
		release.date = entry["published_at"].get<std::string>().substr(0, 10);
	// The title's ZIP: named for the tag, else the one ZIP that is not source.
	const std::string wanted = "PSFlyCast-" + release.tag + ".zip";
	const nlohmann::json none = nlohmann::json::array();
	const nlohmann::json& assets = entry.contains("assets") && entry["assets"].is_array() ? entry["assets"] : none;
	const nlohmann::json *chosen = nullptr;
	for (const auto& asset : assets)
	{
		if (!asset.is_object() || !asset.contains("name") || !asset["name"].is_string())
			continue;
		const std::string name = asset["name"].get<std::string>();
		if (name == wanted)
		{
			chosen = &asset;
			break;
		}
		if (chosen == nullptr && endsWith(lower(name), ".zip") && lower(name).find("source") == std::string::npos)
			chosen = &asset;
	}
	if (chosen == nullptr || !chosen->contains("browser_download_url") || !(*chosen)["browser_download_url"].is_string())
	{
		why = release.tag + " has no ZIP of the title";
		return false;
	}
	release.asset = (*chosen)["name"].get<std::string>();
	release.url = (*chosen)["browser_download_url"].get<std::string>();
	if (chosen->contains("size") && (*chosen)["size"].is_number_unsigned())
		release.size = (*chosen)["size"].get<uint64_t>();
	if (chosen->contains("digest") && (*chosen)["digest"].is_string())
	{
		const std::string digest = lower((*chosen)["digest"].get<std::string>());
		if (digest.rfind("sha256:", 0) == 0 && digest.size() == 7 + 64)
			release.sha256 = digest.substr(7);
	}
	if (release.sha256.empty())
		release.sha256 = sha256InNotes(body, release.asset);
	// Only GitHub's own addresses are downloaded from.
	if (release.url.rfind("https://github.com/", 0) != 0)
	{
		why = "the ZIP's address is not on github.com";
		return false;
	}
	return true;
}

// The release with the highest version in GitHub's answer (a list of
// releases, or one). Candidates are for those who run one: a release's build
// is offered releases only (candidates: whether they are looked at). `all`,
// when given, gets every release that is usable, the newest first.
bool parseRelease(const std::string& text, Release& release, std::string& why, bool candidates = true,
		std::vector<Release> *all = nullptr)
{
	try {
		const nlohmann::json answer = nlohmann::json::parse(text);
		if (!answer.is_array())
		{
			const bool ok = readRelease(answer, release, why);
			if (ok && all != nullptr)
				all->push_back(release);
			return ok;
		}
		bool any = false;
		why = "The project has no release yet";
		for (const auto& entry : answer)
		{
			Release one;
			std::string reason;
			if (!readRelease(entry, one, reason))
			{
				if (!any)
					why = reason;
				continue;
			}
			if (!candidates && isCandidate(one.tag))
				continue;
			if (!any || compareVersions(one.tag, release.tag) > 0)
				release = one;
			if (all != nullptr)
				all->push_back(one);
			any = true;
		}
		if (all != nullptr)
			std::stable_sort(all->begin(), all->end(), [](const Release& a, const Release& b) { return compareVersions(a.tag, b.tag) > 0; });
		if (any)
			why.clear();
		return any;
	} catch (const std::exception& e) {
		why = std::string("GitHub's answer could not be read: ") + e.what();
		return false;
	}
}

// ---- files

bool exists(const std::string& path)
{
	struct stat st;
	return stat(path.c_str(), &st) == 0;
}

// Makes the folders of a file's path, below a root that exists.
void makeFoldersFor(const std::string& root, const std::string& relative)
{
	for (size_t slash = relative.find('/'); slash != std::string::npos; slash = relative.find('/', slash + 1))
	{
		const std::string folder = root + relative.substr(0, slash);
		if (mkdir(folder.c_str(), 0777) == 0)
			chmod(folder.c_str(), 0777);
	}
}

void removeTree(const std::string& path)
{
	struct stat st;
	if (lstat(path.c_str(), &st) != 0)
		return;
	if (!S_ISDIR(st.st_mode))
	{
		unlink(path.c_str());
		return;
	}
	std::vector<std::string> names;
	if (DIR *list = opendir(path.c_str()))
	{
		while (const dirent *entry = readdir(list))
		{
			const std::string name = entry->d_name;
			if (name != "." && name != "..")
				names.push_back(name);
		}
		closedir(list);
	}
	for (const std::string& name : names)
		removeTree(path + "/" + name);
	rmdir(path.c_str());
}

bool copyFile(const std::string& from, const std::string& to);

#ifdef PS5_UPDATE_TEST
// The test's: which build runs ("" and 0: this source's), the bytes free on the drive (-2: asked
// of the drive), and a power cut before the folder's change number `cutAt` (0: none).
std::string testVersion;
int testBuildNumber = 0;
int64_t testFree = -2;
int cutAt = 0, changes = 0;
bool wasCut = false;
// Copies whose destination has one of these in its path fail as on a full drive.
std::vector<std::string> failCopies;
bool cut()
{
	if (cutAt > 0 && ++changes >= cutAt)
		wasCut = true;
	return wasCut;
}
#else
constexpr bool wasCut = false;
constexpr bool cut() { return false; }
#endif

// An update that was stopped while its files were being put in place (the title closed, the power
// lost): some new files are in the title's folder, and this version's copies of them are in
// `old`. Each is put back over the new one, so that the title is whole again, of one version
// (this one: the program is the last file to be replaced, so what runs now is the old one).
// A copy that was not finished (".part") is not one: the title's file was not replaced yet.
// Returns how many files went back; `failed` those that could not.
// `kept` (a going back's: .previous/files/): a file that left it for the title's folder goes back
// to it first, so that the kept build is whole again.
int restoreFrom(const std::string& old, const std::string& root, const std::string& relative, int& failed,
		const std::string& kept = "")
{
	int count = 0;
	std::vector<std::string> names;
	if (DIR *list = opendir((old + relative).c_str()))
	{
		while (const dirent *entry = readdir(list))
		{
			const std::string name = entry->d_name;
			if (name != "." && name != "..")
				names.push_back(name);
		}
		closedir(list);
	}
	for (const std::string& name : names)
	{
		const std::string file = relative + name;
		struct stat st;
		if (lstat((old + file).c_str(), &st) != 0)
			continue;
		if (S_ISDIR(st.st_mode))
			count += restoreFrom(old, root, file + "/", failed, kept);
		else if (endsWith(name, ".part"))
			unlink((old + file).c_str());
		else
		{
			// A going back's: the title's file is the kept build's when it is no longer in kept/.
			// It goes back there as a copy, and this version's is then renamed over it, so that the
			// title never lacks the file (libkernel gives a title no link()). Should the copy fail
			// (the drive full, a read error), the file itself is moved back there first, as before
			// the copy was made: the kept build's only copy is never renamed over. Should neither
			// work, this version's is still put over it (the title whole comes first; the kept
			// build is then incomplete, and not offered).
			if (!kept.empty() && exists(root + file) && !exists(kept + file))
			{
				if (cut())
					return count;
				makeFoldersFor(kept, file);
				if (!copyFile(root + file, kept + file))
				{
					diag::mark("update: %s: copying the kept build's back to .previous failed: %s (errno %d); moved back instead",
							file.c_str(), strerror(errno), errno);
					if (rename((root + file).c_str(), (kept + file).c_str()) != 0)
						diag::mark("update: %s: returning the kept build's to .previous failed: %s (errno %d)", file.c_str(),
								strerror(errno), errno);
				}
			}
			if (cut())
				return count;
			if (rename((old + file).c_str(), (root + file).c_str()) == 0)
				count++;
			else
			{
				diag::mark("update: %s: putting this version's back failed: %s (errno %d)", file.c_str(), strerror(errno), errno);
				failed++;
			}
		}
	}
	return count;
}

// Whether a file of a ZIP may be put in the title's folder: a plain path
// inside it, and not one of the user's own files, whatever the ZIP says.
bool mayReplace(const std::string& relative)
{
	if (relative.empty() || relative[0] == '/' || relative.find("..") != std::string::npos
			|| relative.find('\\') != std::string::npos || relative.find(':') != std::string::npos)
		return false;
	const std::string top = relative.substr(0, relative.find('/'));
	for (const char *users : { "games", "bios", "covers", "data", "logs", "patches", "update", ".previous", "radv-shader-cache" })
		if (top == users)
			return false;
	const std::string name = lower(relative.substr(relative.rfind('/') + 1));
	return !endsWith(name, ".cfg") && name != "logo.png";
}

// Unpacks a release ZIP's title folder to `staging` (with a trailing '/').
// `files` gets what was unpacked, as paths within the title's folder.
bool unpack(const std::string& zipPath, const std::string& staging, std::vector<std::string>& files, std::string& why,
		const std::atomic<bool>& stop)
{
	files.clear();
	if (mkdir(staging.c_str(), 0777) != 0 && errno != EEXIST)
	{
		why = staging + " cannot be made: " + strerror(errno);
		return false;
	}
	int code = 0;
	zip_t *zip = zip_open(zipPath.c_str(), ZIP_RDONLY, &code);
	if (zip == nullptr)
	{
		why = "the ZIP cannot be opened (libzip " + std::to_string(code) + ")";
		return false;
	}
	bool ok = true;
	std::vector<char> buffer(256 * 1024);
	const zip_int64_t count = zip_get_num_entries(zip, 0);
	for (zip_int64_t i = 0; ok && i < count; i++)
	{
		if (stop)
		{
			why = "stopped";
			ok = false;
			break;
		}
		zip_stat_t st;
		if (zip_stat_index(zip, (zip_uint64_t)i, 0, &st) != 0 || st.name == nullptr)
			continue;
		const std::string name = st.name;
		if (name.rfind(TitleFolder, 0) != 0 || name.back() == '/')
			continue;		// a folder, or something beside the title's folder
		const std::string relative = name.substr(strlen(TitleFolder));
		if (!mayReplace(relative))
		{
			diag::mark("update: %s is left out (not the title's to replace)", relative.c_str());
			continue;
		}
		zip_file_t *in = zip_fopen_index(zip, (zip_uint64_t)i, 0);
		if (in == nullptr)
		{
			why = relative + " cannot be read from the ZIP";
			ok = false;
			break;
		}
		makeFoldersFor(staging, relative);
		const std::string target = staging + relative;
		FILE *out = fopen(target.c_str(), "wb");
		if (out == nullptr)
		{
			why = relative + " cannot be written: " + strerror(errno);
			zip_fclose(in);
			ok = false;
			break;
		}
		zip_uint64_t written = 0;
		zip_int64_t n;
		while ((n = zip_fread(in, buffer.data(), buffer.size())) > 0)
		{
			if (fwrite(buffer.data(), 1, (size_t)n, out) != (size_t)n)
			{
				why = relative + " cannot be written: " + strerror(errno);
				ok = false;
				break;
			}
			written += (zip_uint64_t)n;
		}
		if (ok && n < 0)
		{
			why = relative + " is damaged in the ZIP";
			ok = false;
		}
		// On the drive before it is renamed into the title's folder.
		if (ok && (fflush(out) != 0 || fsync(fileno(out)) != 0) && errno != EINVAL && errno != ENOSYS && errno != ENOTSUP)
		{
			why = relative + " cannot be written: " + strerror(errno);
			ok = false;
		}
		if (fclose(out) != 0 && ok)
		{
			why = relative + " cannot be written: " + strerror(errno);
			ok = false;
		}
		// libzip compares the file's checksum with the ZIP's when it is closed.
		if (zip_fclose(in) != 0 && ok)
		{
			why = relative + " does not match the ZIP's checksum";
			ok = false;
		}
		if (ok && (st.valid & ZIP_STAT_SIZE) != 0 && written != st.size)
		{
			why = relative + " is cut short in the ZIP";
			ok = false;
		}
		if (ok)
		{
			chmod(target.c_str(), 0777);
			files.push_back(relative);
		}
	}
	zip_close(zip);
	if (ok && (std::find(files.begin(), files.end(), "eboot.bin") == files.end()
			|| std::find(files.begin(), files.end(), "sce_sys/param.json") == files.end()))
	{
		why = "the ZIP is not a PSFlyCast release (no " + std::string(TitleFolder) + "eboot.bin in it)";
		ok = false;
	}
	return ok;
}

// A small file written whole and on the drive: a sudden stop leaves it whole, or nothing
// but a ".part" beside it.
bool writeWhole(const std::string& path, const std::string& text)
{
	const std::string part = path + ".part";
	FILE *f = fopen(part.c_str(), "w");
	if (f == nullptr)
		return false;
	bool ok = fwrite(text.data(), 1, text.size(), f) == text.size();
	ok = ok && fflush(f) == 0 && (fsync(fileno(f)) == 0 || errno == EINVAL || errno == ENOSYS || errno == ENOTSUP);
	ok = fclose(f) == 0 && ok;
	if (!ok || rename(part.c_str(), path.c_str()) != 0)
	{
		unlink(part.c_str());
		return false;
	}
	return true;
}

// A line added at the end of a file, on the drive before it returns.
bool appendLine(const std::string& path, const std::string& line)
{
	FILE *f = fopen(path.c_str(), "a");
	if (f == nullptr)
		return false;
	bool ok = fwrite(line.data(), 1, line.size(), f) == line.size();
	ok = ok && fflush(f) == 0 && (fsync(fileno(f)) == 0 || errno == EINVAL || errno == ENOSYS || errno == ENOTSUP);
	return fclose(f) == 0 && ok;
}

// A copy of a file, with its permissions: whole and on the drive, or not there (a ".part"
// may stay after a sudden stop; restoreFrom leaves it out).
bool copyFile(const std::string& from, const std::string& to)
{
#ifdef PS5_UPDATE_TEST
	for (const std::string& part : failCopies)
		if (to.find(part) != std::string::npos)
		{
			errno = ENOSPC;
			return false;
		}
#endif
	struct stat st;
	if (stat(from.c_str(), &st) != 0)
		return false;
	FILE *in = fopen(from.c_str(), "rb");
	if (in == nullptr)
		return false;
	const std::string part = to + ".part";
	FILE *out = fopen(part.c_str(), "wb");
	if (out == nullptr)
	{
		const int error = errno;
		fclose(in);
		errno = error;
		return false;
	}
	std::vector<char> buffer(1 << 20);
	bool ok = true;
	size_t n;
	while (ok && (n = fread(buffer.data(), 1, buffer.size(), in)) > 0)
		ok = fwrite(buffer.data(), 1, n, out) == n;
	ok = ok && ferror(in) == 0;
	fclose(in);
	ok = ok && fflush(out) == 0 && (fsync(fileno(out)) == 0 || errno == EINVAL || errno == ENOSYS || errno == ENOTSUP);
	ok = fclose(out) == 0 && ok;
	if (ok)
		chmod(part.c_str(), st.st_mode & 07777);
	if (!ok || rename(part.c_str(), to.c_str()) != 0)
	{
		const int error = errno;
		unlink(part.c_str());
		errno = error;
		return false;
	}
	return true;
}

const char *versionNumber()
{
#ifdef PS5_UPDATE_TEST
	if (!testVersion.empty())
		return testVersion.c_str();
#endif
	return PS5_VERSION;
}

int buildNumber()
{
#ifdef PS5_UPDATE_TEST
	if (testBuildNumber != 0)
		return testBuildNumber;
#endif
	return PS5_BUILD_NUMBER;
}

// Which build this is, as installed.txt records the build that wrote it.
std::string ownIdentity()
{
	return std::string("from ") + versionNumber() + " build " + std::to_string(buildNumber());
}

// The bytes free on the drive of a folder, -1 when not known.
int64_t freeBytes(const std::string& folder)
{
#ifdef PS5_UPDATE_TEST
	if (testFree != -2)
		return testFree;
#endif
	struct statvfs vfs{};
	if (statvfs(folder.c_str(), &vfs) != 0)
		return -1;
	const unsigned long long bytes = (unsigned long long)vfs.f_bavail * vfs.f_frsize;
	return bytes > (unsigned long long)INT64_MAX ? INT64_MAX : (int64_t)bytes;
}

// Puts the unpacked files in place: for each, the title's file is copied to
// `old` and the new one from `staging` renamed over it. The program itself
// last; before it, `marker` (when given) is written with `markerText` and an
// "added <path>" line for each file that was not there before, and the
// install fails when it cannot be. A going back first moves the files of
// `remove` (an update's additions) to `old`, and gives the files it put in
// place back to `staging` (`returnStaged`) if it is undone, and records in `record` (goback.txt)
// an "added <path>" line for each it puts where the title had none. When a step is
// refused, every file already replaced gets its copy back. `restored` says
// whether the title is then as it was.
bool swapIn(const std::string& root, const std::string& staging, const std::string& old, std::vector<std::string> files,
		std::string& why, bool& restored, const std::string& marker = "", const std::string& markerText = "",
		const std::vector<std::string>& remove = {}, bool returnStaged = false, const std::string& record = "")
{
	restored = true;
	std::stable_partition(files.begin(), files.end(), [](const std::string& file) { return file != "eboot.bin"; });
	struct Moved { std::string file; bool hadOld; bool removed; };
	std::vector<Moved> moved;
	std::string added;
	bool ok = true;
	for (const std::string& file : remove)
	{
		const std::string target = root + file;
		if (!exists(target))
			continue;
		if (cut())
			return false;
		makeFoldersFor(old, file);
		if (rename(target.c_str(), (old + file).c_str()) != 0)
		{
			why = file + " could not be taken away: " + strerror(errno);
			diag::mark("update: %s: taking it away failed: %s (errno %d)", file.c_str(), strerror(errno), errno);
			ok = false;
			break;
		}
		diag::mark("update: %s: added by the update gone back from, moved aside", file.c_str());
		moved.push_back({ file, false, true });
	}
	for (const std::string& file : files)
	{
		if (!ok)
			break;
		// Each cheat file and licence text would be a line: the others are.
		const bool say = file.rfind("cheats/", 0) != 0 && file.rfind("licenses/", 0) != 0;
		const std::string target = root + file;
		const bool hadOld = exists(target);
		makeFoldersFor(root, file);
		if (file == "eboot.bin" && !marker.empty() && (cut() || !writeWhole(marker, markerText + added)))
		{
			if (wasCut)
				return false;
			why = "update/installed.txt could not be written: " + std::string(strerror(errno));
			diag::mark("update: installed.txt could not be written: %s (errno %d)", strerror(errno), errno);
			ok = false;
			break;
		}
		if (hadOld)
		{
			if (cut())
				return false;
			makeFoldersFor(old, file);
			if (!copyFile(target, old + file))
			{
				why = "this version's " + file + " could not be copied aside: " + strerror(errno);
				diag::mark("update: %s: copying this version's aside failed: %s (errno %d)", file.c_str(), strerror(errno), errno);
				ok = false;
				break;
			}
		}
		// A file the title does not have yet (a going back's: one the update took away) is
		// recorded first, in `record`: a start after a cut returns it to where it was kept.
		if (!hadOld && !record.empty())
		{
			if (cut())
				return false;
			if (!appendLine(record, "added " + file + "\n"))
			{
				why = "update/" + record.substr(record.rfind('/') + 1) + " could not be written: " + strerror(errno);
				diag::mark("update: %s: recording it failed: %s (errno %d)", file.c_str(), strerror(errno), errno);
				ok = false;
				break;
			}
		}
		if (cut())
			return false;
		// Over the title's file in one step: it is the old one or the new one, never missing.
		if (rename((staging + file).c_str(), target.c_str()) != 0)
		{
			why = "the new " + file + " could not be put in place: " + strerror(errno);
			diag::mark("update: %s: putting the new one in place failed: %s (errno %d)", file.c_str(), strerror(errno), errno);
			// The title's own is still in place: its copy is not needed.
			if (hadOld)
				unlink((old + file).c_str());
			ok = false;
			break;
		}
		if (say)
			diag::mark("update: %s: %s", file.c_str(), hadOld ? "this version's copied aside, the new one in place" : "new, in place");
		if (!hadOld)
			added += "added " + file + "\n";
		moved.push_back({ file, hadOld, false });
	}
	if (ok)
	{
		diag::mark("update: %d files in place", (int)moved.size());
		return true;
	}
	// The program was not replaced: nothing says it was.
	if (!marker.empty())
		unlink(marker.c_str());
	// Back to what it was, the last file first.
	for (auto it = moved.rbegin(); it != moved.rend(); ++it)
	{
		const std::string target = root + it->file;
		if (it->removed || it->hadOld)
		{
			// A going back's file goes back to where it was kept, as a copy, before this version's
			// is renamed over it. Should the copy fail, the file itself is moved back there first
			// (its only copy is never renamed over); should that fail too, this version's is still
			// put over it: the title whole comes first.
			if (returnStaged && !it->removed && !copyFile(target, staging + it->file))
			{
				diag::mark("update: %s: copying the kept one back failed: %s (errno %d); moved back instead", it->file.c_str(),
						strerror(errno), errno);
				if (rename(target.c_str(), (staging + it->file).c_str()) != 0)
					diag::mark("update: %s: returning the kept one failed: %s (errno %d)", it->file.c_str(), strerror(errno), errno);
			}
			// The copy over the new one, in one step.
			if (rename((old + it->file).c_str(), target.c_str()) != 0)
			{
				diag::mark("update: %s: putting this version's back failed: %s (errno %d)", it->file.c_str(), strerror(errno), errno);
				restored = false;
			}
		}
		else if (rename(target.c_str(), (staging + it->file).c_str()) != 0)
			diag::mark("update: %s: taking the new one out again failed: %s (errno %d)", it->file.c_str(), strerror(errno), errno);
	}
	diag::mark("update: %d files moved back: %s", (int)moved.size(),
			restored ? "the title is as it was" : "NOT every file could be put back (see the lines above)");
	return false;
}

// ---- this build, and the state the interface shows

std::mutex mutex;
Status current;
Release found;
std::atomic<bool> busy;
std::atomic<bool> stop;
bool offered;				// the start-up's offer was made, or is not to be
bool justUpdated;			// this start is the first after an update was installed
std::string ownTag;			// "v1.0.1" for a release's build, empty for a test build
std::string buildLine;		// BUILD.txt's first line
// The build kept from before the last update that can be gone back to (refreshKept()): its name
// and its files' bytes; "" when none. Under `mutex`.
std::string keptName;
uint64_t keptBytes;

void set(Phase phase)
{
	std::lock_guard<std::mutex> lock(mutex);
	current.phase = phase;
}

void fail(const std::string& why, bool restored = true)
{
	diag::mark("update: failed: %s", why.c_str());
	std::lock_guard<std::mutex> lock(mutex);
	current.phase = Phase::Failed;
	current.error = why;
	current.restored = restored;
}

std::string workDir()
{
	return rootDir + "update/";
}

std::string skipFile()
{
	return rootDir + "data/update-skip.txt";
}

std::string readLine(const std::string& path)
{
	char line[256] = "";
	if (FILE *f = fopen(path.c_str(), "r"))
	{
		if (fgets(line, sizeof(line), f) == nullptr)
			line[0] = '\0';
		fclose(f);
	}
	std::string text = line;
	while (!text.empty() && (text.back() == '\n' || text.back() == '\r' || text.back() == ' '))
		text.pop_back();
	return text;
}

// The release this build is compared with: its own, or for a test build the
// one it follows.
std::string baseVersion()
{
	return ownTag.empty() ? std::string("v") + versionNumber() : ownTag;
}

// ---- the build before, kept

// Kept only when the drive keeps this much free beside it.
constexpr uint64_t KeepMargin = 256ull << 20;
constexpr const char *KeptHeader = "PSFlyCast kept build 1";

std::string keptDir()
{
	return rootDir + ".previous/";
}

bool readText(const std::string& path, std::string& text, size_t most = 1 << 20)
{
	text.clear();
	FILE *f = fopen(path.c_str(), "rb");
	if (f == nullptr)
		return false;
	char buffer[4096];
	size_t n;
	while ((n = fread(buffer, 1, sizeof(buffer), f)) > 0 && text.size() <= most)
		text.append(buffer, n);
	const bool ok = ferror(f) == 0 && text.size() <= most;
	fclose(f);
	return ok;
}

std::vector<std::string> linesOf(const std::string& text)
{
	std::vector<std::string> lines;
	size_t at = 0;
	while (at < text.size())
	{
		size_t end = text.find('\n', at);
		if (end == std::string::npos)
			end = text.size();
		std::string line = text.substr(at, end - at);
		if (!line.empty() && line.back() == '\r')
			line.pop_back();
		lines.push_back(line);
		at = end + 1;
	}
	return lines;
}

// A build's name from its BUILD.txt's first line: "v1.4.2 (build 110)", "test build 117"; ""
// when it does not say.
std::string nameOfBuild(const std::string& line)
{
	const size_t build = line.find(", build ");
	if (line.rfind("PSFlyCast", 0) != 0 || build == std::string::npos)
		return "";
	std::string number = line.substr(build + 8);
	number = number.substr(0, number.find_first_not_of("0123456789"));
	if (number.empty())
		return "";
	if (line.rfind("PSFlyCast v", 0) == 0)
		return line.substr(10, line.find_first_of(", ", 10) - 10) + " (build " + number + ")";
	return "test build " + number;
}

struct KeptFile
{
	std::string path, hash;
	uint64_t size = 0;
};

struct Kept
{
	std::string name, by;
	std::vector<KeptFile> files;
	std::vector<std::string> added;
	uint64_t bytes = 0;
};

// The kept build's manifest, and each of its files at its size (and, with `digests`, with its
// SHA-256). "" when it can be put back, else why not; `unreadable` when a file could not be
// read (not known to be damaged).
std::string readKept(Kept& kept, bool digests, bool *unreadable = nullptr)
{
	kept = Kept();
	if (unreadable != nullptr)
		*unreadable = false;
	const std::string dir = keptDir();
	std::string text;
	if (!readText(dir + "manifest", text))
		return "No earlier version is kept";
	const std::string damaged = "The kept version's list of files is damaged";
	const std::vector<std::string> lines = linesOf(text);
	if (lines.empty() || lines[0] != KeptHeader)
		return damaged;
	std::set<std::string> paths;
	for (size_t i = 1; i < lines.size(); i++)
	{
		const std::string& line = lines[i];
		if (line.rfind("name ", 0) == 0)
			kept.name = line.substr(5);
		else if (line.rfind("by ", 0) == 0)
			kept.by = line.substr(3);
		else if (line.rfind("added ", 0) == 0)
		{
			if (!mayReplace(line.substr(6)))
				return damaged;
			kept.added.push_back(line.substr(6));
		}
		else if (line.rfind("file ", 0) == 0 && line.size() > 5 + 64 + 3 && line[69] == ' '
				&& line.find_first_not_of("0123456789abcdef", 5) >= 69)
		{
			KeptFile file;
			file.hash = line.substr(5, 64);
			const size_t space = line.find(' ', 70);
			if (space == std::string::npos || space == 70 || space - 70 > 15)
				return damaged;
			const std::string digits = line.substr(70, space - 70);
			if (digits.find_first_not_of("0123456789") != std::string::npos)
				return damaged;
			file.size = strtoull(digits.c_str(), nullptr, 10);
			file.path = line.substr(space + 1);
			if (!mayReplace(file.path) || !paths.insert(file.path).second)
				return damaged;
			kept.bytes += file.size;
			kept.files.push_back(file);
		}
		else if (!line.empty())
			return damaged;
	}
	// The program is the last file put back, after installed.txt: without it a going back
	// could not be told from one cut half way.
	if (kept.name.empty() || kept.by.empty() || paths.count("eboot.bin") == 0)
		return damaged;
	for (const KeptFile& file : kept.files)
	{
		struct stat st;
		const std::string path = dir + "files/" + file.path;
		if (lstat(path.c_str(), &st) != 0 || !S_ISREG(st.st_mode) || (uint64_t)st.st_size != file.size)
			return "The kept copy of " + kept.name + " is incomplete (" + file.path + ")";
		if (!digests)
			continue;
		const std::string hash = sha256Of(path);
		if (hash.empty())
		{
			if (unreadable != nullptr)
				*unreadable = true;
			return "The kept copy of " + kept.name + " could not be read (" + file.path + ")";
		}
		if (hash != file.hash)
			return "The kept copy of " + kept.name + " is damaged (" + file.path + " is not as it was kept)";
	}
	return "";
}

// What status() says of the kept build: one that is whole, kept by the update to the build
// that runs (a folder copied over by hand is another build).
void refreshKept()
{
	Kept kept;
	const bool usable = readKept(kept, false).empty() && kept.by == ownIdentity();
	std::lock_guard<std::mutex> lock(mutex);
	keptName = usable ? kept.name : "";
	keptBytes = usable ? kept.bytes : 0;
}

// The files below a folder, as paths within it (copies not finished, ".part", left out).
void listFiles(const std::string& dir, const std::string& relative, std::vector<std::string>& out, int depth = 0)
{
	if (depth > 32)
		return;
	DIR *list = opendir((dir + relative).c_str());
	if (list == nullptr)
		return;
	std::vector<std::string> names;
	while (const dirent *entry = readdir(list))
	{
		const std::string name = entry->d_name;
		if (name != "." && name != "..")
			names.push_back(name);
	}
	closedir(list);
	std::sort(names.begin(), names.end());
	for (const std::string& name : names)
	{
		struct stat st;
		if (lstat((dir + relative + name).c_str(), &st) != 0)
			continue;
		if (S_ISDIR(st.st_mode))
			listFiles(dir, relative + name + "/", out, depth + 1);
		else if (S_ISREG(st.st_mode) && !endsWith(name, ".part"))
			out.push_back(relative + name);
	}
}

// At the first start after an update: update/old (the files it replaced) becomes .previous/files
// by a rename, and the manifest is written once that is done. `added` is installed.txt's
// "added" lines. False when it is not kept (update/ is then deleted as before).
bool keepPrevious(const std::string& work, const std::vector<std::string>& added)
{
	const std::string old = work + "old/";
	const std::string dir = keptDir();
	std::vector<std::string> files;
	listFiles(old, "", files);
	if (std::find(files.begin(), files.end(), "eboot.bin") == files.end())
	{
		diag::mark("update: the version before is not kept: its program is not among the files the update replaced");
		return false;
	}
	const int64_t free = freeBytes(rootDir);
	if (free >= 0 && (uint64_t)free < KeepMargin)
	{
		diag::mark("update: the version before is not kept: %lld MB free, %llu MB wanted beside it",
				(long long)(free >> 20), (unsigned long long)(KeepMargin >> 20));
		return false;
	}
	std::string name = nameOfBuild(readLine(old + "BUILD.txt"));
	if (name.empty())
		name = "the version before";
	std::string manifest = std::string(KeptHeader) + "\nname " + name + "\nby " + ownIdentity() + "\n";
	uint64_t bytes = 0;
	for (const std::string& file : files)
	{
		if (!mayReplace(file))
			continue;
		struct stat st;
		const std::string hash = sha256Of(old + file);
		if (hash.empty() || stat((old + file).c_str(), &st) != 0)
		{
			diag::mark("update: the version before is not kept: %s cannot be read", file.c_str());
			return false;
		}
		manifest += "file " + hash + " " + std::to_string((unsigned long long)st.st_size) + " " + file + "\n";
		bytes += (uint64_t)st.st_size;
	}
	for (const std::string& file : added)
		if (mayReplace(file))
			manifest += "added " + file + "\n";
	// One version is kept: the one before is of no use from here on.
	if (cut())
		return false;
	removeTree(keptDir());
	mkdir(dir.c_str(), 0777);
	chmod(dir.c_str(), 0777);
	if (cut())
		return false;
	if (rename((work + "old").c_str(), (dir + "files").c_str()) != 0)
	{
		diag::mark("update: the version before could not be kept: %s (errno %d)", strerror(errno), errno);
		removeTree(dir);
		return false;
	}
	// Written last: without it the folder is not offered, and is removed at a start.
	if (cut())
		return false;
	if (!writeWhole(dir + "manifest", manifest))
	{
		diag::mark("update: the version before could not be kept: its list could not be written (errno %d)", errno);
		removeTree(dir);
		return false;
	}
	diag::mark("update: %s is kept in .previous (%d files, %llu KB): Settings > System > Updates can go back to it",
			name.c_str(), (int)files.size(), (unsigned long long)(bytes >> 10));
	return true;
}

// At a start with no update half done: a kept build that can never be offered (its list
// missing or damaged, a file missing, or kept by an update to another build than the one that
// runs: the folder was changed by hand) is removed, not left on the drive for good.
void dropUnusableKept()
{
	if (!exists(keptDir()) || exists(workDir()))
		return;
	Kept kept;
	const std::string why = readKept(kept, false);
	if (why.empty() && kept.by == ownIdentity())
		return;
	diag::mark("update: the kept version cannot be gone back to (%s); removed",
			why.empty() ? ("it was kept by the build " + kept.by + ", and this is the build " + ownIdentity()).c_str() : why.c_str());
	removeTree(keptDir());
}

// Before a download of `size` bytes: the drive needs room for the ZIP, what it unpacks to and
// the copies of the files it replaces. When there is not that much (four times the ZIP, and
// 64 MB), the kept build goes first: the update would replace it anyway.
void makeRoom(uint64_t size)
{
	if (!exists(keptDir()))
		return;
	const int64_t free = freeBytes(rootDir);
	// The size is the release's word: one too large to multiply asks for all there is.
	const uint64_t margin = 64ull << 20;
	const uint64_t needed = size > (UINT64_MAX - margin) / 4 ? UINT64_MAX : size * 4 + margin;
	if (free < 0 || (uint64_t)free >= needed)
		return;
	diag::mark("update: the kept version is removed to make room (%lld MB free, %llu MB wanted)",
			(long long)(free >> 20), (unsigned long long)(needed >> 20));
	removeTree(keptDir());
	refreshKept();
}

bool doCheck()
{
	{
		std::lock_guard<std::mutex> lock(mutex);
		current.phase = Phase::Checking;
		current.back = false;
	}
	diag::mark("update: asking GitHub for the newest release");
	std::vector<uint8_t> answer;
	const int status = net::get(ReleasesUrl, answer, 20);
	if (status != 200)
	{
		if (status < 0)
		{
			char code[16];
			snprintf(code, sizeof(code), "%#x", (unsigned)net::lastError());
			fail(net::lastError() == 0 ? "The console is not connected to the internet"
					: std::string("GitHub did not answer (") + code + ")");
		}
		else if (status == 403 || status == 429)
			fail("GitHub takes no more questions from this network for now. Try again in an hour");
		else if (status == 404)
			fail("The project has no release yet");
		else
			fail("GitHub answered " + std::to_string(status));
		return false;
	}
	Release release;
	std::string why;
	std::vector<Release> all;
	if (!parseRelease(std::string(answer.begin(), answer.end()), release, why, isCandidate(baseVersion()), &all))
	{
		fail(why);
		return false;
	}
	const bool newer = compareVersions(release.tag, baseVersion()) > 0;
	// What's new: every release newer than this build, the newest first (at most eight); with none
	// newer, the newest release's own notes (what an update to it just brought).
	news::News news;
	for (const Release& one : all)
		if (news.versions < 8 && (newer ? compareVersions(one.tag, baseVersion()) > 0 : one.tag == release.tag))
			news::addVersion(news, one.tag, one.date, one.body);
	diag::mark("update: the newest release is %s (%s, %llu bytes, sha256 %s); this is %s: %s", release.tag.c_str(),
			release.asset.c_str(), (unsigned long long)release.size, release.sha256.empty() ? "not given" : release.sha256.c_str(),
			thisBuild().c_str(), newer ? "there is an update" : "nothing newer");
	std::lock_guard<std::mutex> lock(mutex);
	found = release;
	current.phase = newer ? Phase::Available : Phase::UpToDate;
	current.latest = release.tag;
	current.notes = release.notes;
	current.news = news;
	current.size = release.size;
	current.done = 0;
	current.error.clear();
	return true;
}

void doInstall()
{
	Release release;
	{
		std::lock_guard<std::mutex> lock(mutex);
		release = found;
		current.back = false;
	}
	if (release.url.empty())
	{
		if (!doCheck())
			return;
		std::lock_guard<std::mutex> lock(mutex);
		release = found;
	}
	if (release.sha256.empty())
	{
		fail(release.tag + " gives no SHA-256 to check the download against");
		return;
	}
	const std::string work = workDir();
	// update/old: copies an update put aside. While they are there they may be the only ones
	// (an update that could not put every file back), and are not deleted for another.
	if (exists(work + "installed.txt"))
	{
		fail("An update is in place already: it starts the next time the title is opened");
		return;
	}
	if (exists(work + "old"))
	{
		fail("An earlier update could not put every file back (they are in update/old). Start the title again "
				"to put them back, or copy the release's ZIP over the title's folder", false);
		return;
	}
	removeTree(work + "new");
	makeRoom(release.size);
	mkdir(work.c_str(), 0777);
	chmod(work.c_str(), 0777);
	const std::string zipPath = work + "download.zip";
	unlink(zipPath.c_str());

	// 1. The ZIP.
	{
		std::lock_guard<std::mutex> lock(mutex);
		current.phase = Phase::Downloading;
		current.latest = release.tag;
		current.size = release.size;
		current.done = 0;
	}
	diag::mark("update: downloading %s", release.url.c_str());
	const int status = net::download(release.url, zipPath, [](uint64_t done) {
		std::lock_guard<std::mutex> lock(mutex);
		current.done = done;
		return !stop.load();
	});
	if (status == -2)
	{
		diag::mark("update: the download was stopped");
		removeTree(work);
		set(Phase::Available);
		return;
	}
	if (status != 200)
	{
		char code[32];
		snprintf(code, sizeof(code), status < 0 ? "%#x" : "HTTP %d", status < 0 ? (unsigned)net::lastError() : (unsigned)status);
		removeTree(work);
		if (status < 0 && net::lastError() == 0)
			fail("The download could not start: the console is not connected, or the update folder cannot be written");
		else
			fail(std::string("The download did not finish (") + code + ")");
		return;
	}

	// 2. Is it the file the release names?
	set(Phase::Verifying);
	struct stat st{};
	stat(zipPath.c_str(), &st);
	const std::string sum = sha256Of(zipPath);
	diag::mark("update: downloaded %lld bytes, sha256 %s", (long long)st.st_size, sum.c_str());
	if ((release.size != 0 && (uint64_t)st.st_size != release.size) || sum != release.sha256)
	{
		removeTree(work);
		fail("The download is not the file the release names (its SHA-256 differs). Nothing was changed");
		return;
	}

	// 3. Unpacked beside the title's files.
	set(Phase::Unpacking);
	std::vector<std::string> files;
	std::string why;
	if (!unpack(zipPath, work + "new/", files, why, stop))
	{
		removeTree(work);
		if (stop)
		{
			diag::mark("update: unpacking was stopped");
			set(Phase::Available);
		}
		else
			fail("Unpacking failed: " + why + ". Nothing was changed");
		return;
	}
	diag::mark("update: %d files unpacked", (int)files.size());

	// 4. In place. Not stopped half way.
	set(Phase::Swapping);
	mkdir((work + "old").c_str(), 0777);
	bool restored = true;
	if (!swapIn(rootDir, work + "new/", work + "old/", files, why, restored, work + "installed.txt",
			release.tag + "\n" + ownIdentity() + "\n"))
	{
		if (wasCut)
			return;		// the test's power cut: the next start finds the folder as it is
		if (restored)
			removeTree(work);
		fail("The console did not let the files be replaced: " + why + (restored ? ". The title is as it was"
				: ". Some files could not be put back: copy the release's ZIP over the title's folder"), restored);
		return;
	}
	if (cut())
		return;
	unlink(zipPath.c_str());
	removeTree(work + "new");
	diag::mark("update: %s is in place; it starts the next time the title is opened", release.tag.c_str());
	set(Phase::Installed);
}

// goBack()'s worker: the kept build checked against its manifest, then put in place by swapIn
// from .previous/files/ as an update's files are, taking away what that update added.
void doGoBack()
{
	Kept kept;
	{
		std::lock_guard<std::mutex> lock(mutex);
		current = Status{};
		current.phase = Phase::Verifying;
		current.back = true;
		current.latest = keptName;
	}
	diag::mark("update: going back to the kept version was asked for; checking its files");
	bool unreadable = false;
	std::string why = readKept(kept, true, &unreadable);
	if (why.empty() && kept.by != ownIdentity())
		why = "The kept copy of " + kept.name + " was kept by another build than this one";
	if (!why.empty())
	{
		// One that is not whole, or not as it was kept, is not offered again; one that could
		// not be read (not known to be damaged) stays.
		if (!unreadable && exists(keptDir()))
		{
			diag::mark("update: the kept version is refused, and removed: %s", why.c_str());
			removeTree(keptDir());
			why += ". It was removed";
		}
		refreshKept();
		fail(why);		// the dialog says that nothing of the title was changed
		return;
	}
	const std::string work = workDir();
	if (exists(work + "installed.txt"))
	{
		fail("An update is in place already: it starts the next time the title is opened");
		return;
	}
	if (exists(work + "old"))
	{
		fail("An earlier update could not put every file back (they are in update/old). Start the title again "
				"to put them back, or copy the release's ZIP over the title's folder", false);
		return;
	}
	diag::mark("update: the kept copy of %s is sound (%d files, %llu KB)", kept.name.c_str(), (int)kept.files.size(),
			(unsigned long long)(kept.bytes >> 10));
	set(Phase::Swapping);
	std::vector<std::string> files, remove;
	std::set<std::string> putBack;
	for (const KeptFile& file : kept.files)
	{
		files.push_back(file.path);
		putBack.insert(file.path);
	}
	for (const std::string& file : kept.added)
		if (putBack.count(file) == 0)
			remove.push_back(file);
	// What a download left goes; then the mark that this is a going back, before anything of the
	// title's is touched: a cut from here returns the kept files to .previous/files/.
	removeTree(work);
	mkdir(work.c_str(), 0777);
	chmod(work.c_str(), 0777);
	if (cut())
		return;
	if (!writeWhole(work + "goback.txt", kept.name + "\n"))
	{
		removeTree(work);
		fail("The title's folder cannot be written: " + std::string(strerror(errno)));
		return;
	}
	mkdir((work + "old").c_str(), 0777);
	bool restored = true;
	if (!swapIn(rootDir, keptDir() + "files/", work + "old/", files, why, restored, work + "installed.txt",
			kept.name + "\n" + ownIdentity() + "\nback\n", remove, true, work + "goback.txt"))
	{
		if (wasCut)
			return;
		if (restored)
			removeTree(work);
		refreshKept();
		fail("The console did not let the files be replaced: " + why + (restored ? ". The title is as it was"
				: ". Some files could not be put back: start the title again, or copy the release's ZIP over the title's folder"),
				restored);
		return;
	}
	// Used up: the program in place is the kept one's, and installed.txt says so. What is left of
	// .previous goes now (a version before this feature would leave it for good).
	if (cut())
		return;
	removeTree(keptDir());
	refreshKept();
	// The version gone back from is not offered at the start again; Settings still offers it,
	// and a newer one is offered as before.
	if (isRelease())
	{
		if (FILE *f = fopen(skipFile().c_str(), "w"))
		{
			fprintf(f, "%s\n", ownTag.c_str());
			fclose(f);
		}
		diag::mark("update: %s will not be offered at start-up", ownTag.c_str());
	}
	diag::mark("update: %s is back in place; it starts the next time the title is opened", kept.name.c_str());
	{
		std::lock_guard<std::mutex> lock(mutex);
		current.phase = Phase::Installed;
		current.latest = kept.name;
	}
}

void run(void (*work)())
{
	if (busy.exchange(true))
		return;
	stop = false;
	std::thread([work] {
		work();
		busy = false;
	}).detach();
}

} // namespace

void init()
{
	// An update stopped while its files were being put in place: this version's files go back
	// first, before anything of the title's folder is read (BUILD.txt may be the new one's).
	// The program is the last file put in place, by a rename out of the staged files (update/new/,
	// or a going back's .previous/files/): while it is still there, what runs is the program from
	// before. installed.txt is written just before that rename and taken away again when the
	// update is undone: without it, the program was not replaced either. (Who wrote installed.txt
	// does not tell it: installing the build that runs again writes its own name.)
	bool stopped = false;
	bool again = false;			// the build that runs installed itself again
	{
		const std::string work = workDir();
		if (exists(work + "old"))
		{
			const std::string staged = exists(work + "goback.txt") ? keptDir() + "files/eboot.bin" : work + "new/eboot.bin";
			stopped = !exists(work + "installed.txt") || exists(staged);
			if (!stopped)
			{
				// Its second line; a build before this one wrote none, after the program.
				std::string from;
				if (FILE *f = fopen((work + "installed.txt").c_str(), "r"))
				{
					char line[256];
					if (fgets(line, sizeof(line), f) != nullptr && fgets(line, sizeof(line), f) != nullptr)
						from = line;
					fclose(f);
				}
				while (!from.empty() && (from.back() == '\n' || from.back() == '\r' || from.back() == ' '))
					from.pop_back();
				again = from == ownIdentity();
			}
		}
		if (stopped)
		{
			// A going back's (goback.txt): the kept files it had put in place return to .previous.
			const bool goingBack = exists(work + "goback.txt");
			unlink((work + "installed.txt").c_str());
			int failed = 0;
			const int back = restoreFrom(work + "old/", rootDir, "", failed, goingBack ? keptDir() + "files/" : "");
			// A going back's kept file the title did not have goes back to .previous in one step
			// (should it not, the title is still whole: the kept build is then not offered).
			if (goingBack && !wasCut)
			{
				std::string text;
				readText(work + "goback.txt", text);
				for (const std::string& line : linesOf(text))
				{
					if (line.rfind("added ", 0) != 0 || !mayReplace(line.substr(6)))
						continue;
					const std::string file = line.substr(6), kept = keptDir() + "files/";
					if (!exists(rootDir + file) || exists(kept + file))
						continue;
					if (cut())
						break;
					makeFoldersFor(kept, file);
					if (rename((rootDir + file).c_str(), (kept + file).c_str()) != 0)
						diag::mark("update: %s: returning the kept build's to .previous failed: %s (errno %d)", file.c_str(),
								strerror(errno), errno);
				}
			}
			if (wasCut)
				return;		// the test's power cut: the next start finds the folder as it is
			diag::mark("update: %s was stopped while its files were put in place: %d of this version's files put back%s",
					goingBack ? "going back to the kept version" : "an update",
					back, failed == 0 ? "" : "; some could NOT be (see the lines above): copy the release's ZIP over the title's folder");
			// Kept while a file is still only there, to be tried again at the next start.
			if (failed == 0)
				removeTree(work);
		}
	}
	buildLine = readLine(rootDir + "BUILD.txt");
	// "PSFlyCast v1.0.1, build 39, built ..." is a release's; a test build's has no tag.
	ownTag.clear();
	if (buildLine.rfind("PSFlyCast v", 0) == 0)
		ownTag = buildLine.substr(10, buildLine.find_first_of(", ", 10) - 10);
	diag::mark("update: this is %s", thisBuild().c_str());

	// What an update left behind.
	const std::string work = workDir();
	const std::string installed = stopped ? std::string() : readLine(work + "installed.txt");
	if (!installed.empty())
	{
		std::string text;
		readText(work + "installed.txt", text, 1 << 20);
		const std::vector<std::string> lines = linesOf(text);
		if (lines.size() > 2 && lines[2] == "back")
		{
			// Gone back: nothing is kept (the build gone back from is offered as an update).
			diag::mark("update: %s was put back, and %s has started; update/ is deleted", installed.c_str(), thisBuild().c_str());
			removeTree(work);
			removeTree(keptDir());
		}
		else
		{
			// The title started with the new files in place: the ones before them are kept, once,
			// to go back to (.previous), or deleted. (What started is named, in case it is not
			// the version that was installed.)
			std::vector<std::string> added;
			for (const std::string& line : lines)
				if (line.rfind("added ", 0) == 0)
					added.push_back(line.substr(6));
			diag::mark("update: %s was installed, and %s has started", installed.c_str(), thisBuild().c_str());
			// Installed again over itself: what update/old holds is this very build (perhaps with
			// a damaged file the install replaced); the build kept from before stays the one kept.
			if (again)
				diag::mark("update: it was this build installed again: the version kept before stays kept");
			const bool kept = !again && exists(work + "old") && keepPrevious(work, added);
			if (wasCut)
				return;
			if (!kept)
				diag::mark("update: the previous version's files (update/old) are deleted");
			removeTree(work);
			justUpdated = true;
		}
	}
	else if (!stopped && exists(work) && !exists(work + "old"))
	{
		diag::mark("update: an unfinished download is deleted");
		removeTree(work);
	}
	dropUnusableKept();
	refreshKept();
	// A release's build looks for a newer one as it starts, unless that is off.
	if (isRelease() && options().updateCheck)
		check();
	else
		offered = true;
}

std::string thisVersion()
{
	return baseVersion();
}

bool isRelease()
{
	return !ownTag.empty();
}

std::string thisBuild()
{
	if (isRelease())
		return ownTag + ", build " + std::to_string(buildNumber());
	return "Test build " + std::to_string(buildNumber()) + ", after v" + versionNumber();
}

Status status()
{
	std::lock_guard<std::mutex> lock(mutex);
	Status now = current;
	now.previous = keptName;
	now.previousBytes = keptBytes;
	return now;
}

void check()
{
	run([] { doCheck(); });
}

void install()
{
	run(doInstall);
}

void cancel()
{
	stop = true;
}

void goBack()
{
	if (status().previous.empty())
		return;
	run(doGoBack);
}

void skip()
{
	const std::string tag = status().latest;
	if (tag.empty())
		return;
	if (FILE *f = fopen(skipFile().c_str(), "w"))
	{
		fprintf(f, "%s\n", tag.c_str());
		fclose(f);
	}
	diag::mark("update: %s will not be offered at start-up", tag.c_str());
}

bool whatsNew()
{
	if (!justUpdated)
		return false;
	const Status now = status();
	if (now.phase == Phase::Checking || now.phase == Phase::Idle)
		return false;		// not known yet
	justUpdated = false;
	// The newest release is this one: its notes are what the update brought.
	return now.phase == Phase::UpToDate && isRelease() && (!now.news.empty() || !now.notes.empty());
}

bool offerAtStart()
{
	if (offered)
		return false;
	const Status now = status();
	if (now.phase == Phase::Checking || now.phase == Phase::Idle)
		return false;		// not known yet
	offered = true;
	return now.phase == Phase::Available && now.latest != readLine(skipFile());
}

} // namespace ps5::update

#ifdef PS5_UPDATE_TEST
// The parts that need no console, for a test on the build machine.
namespace ps5::update::test
{
std::string sha256(const std::string& path) { return sha256Of(path); }
int compare(const std::string& a, const std::string& b) { return compareVersions(a, b); }
std::string newestTag(const std::string& json, bool candidates)
{
	Release r;
	std::string why;
	return parseRelease(json, r, why, candidates) ? r.tag : "none: " + why;
}
bool release(const std::string& json, std::string& tag, std::string& asset, std::string& url, uint64_t& size, std::string& sum,
		std::vector<std::string>& notes, std::string& why)
{
	Release r;
	const bool ok = parseRelease(json, r, why);
	tag = r.tag; asset = r.asset; url = r.url; size = r.size; sum = r.sha256; notes = r.notes;
	return ok;
}
bool unpackTo(const std::string& zip, const std::string& staging, std::vector<std::string>& files, std::string& why)
{
	std::atomic<bool> never{false};
	return unpack(zip, staging, files, why, never);
}
bool swap(const std::string& root, const std::string& staging, const std::string& old, const std::vector<std::string>& files,
		std::string& why, bool& restored)
{
	return swapIn(root, staging, old, files, why, restored);
}
// The build the test pretends runs ("", 0: this source's), and the bytes free (-2: the drive's).
void pretend(const std::string& version, int build)
{
	testVersion = version;
	testBuildNumber = build;
}
void setFree(int64_t bytes) { testFree = bytes; }
// A power cut before the folder's change number n (0: none): the work stops there, leaving the
// folder as it is, as when the console loses power.
void cutBefore(int n)
{
	cutAt = n;
	changes = 0;
	wasCut = false;
}
bool wasCutShort() { return wasCut; }
// Copies to a path with one of `parts` in it fail (ENOSPC); {}: none.
void failCopiesTo(const std::vector<std::string>& parts) { failCopies = parts; }
bool idle() { return !busy.load(); }
bool updatedThisStart() { return justUpdated; }
// As at a new start of the title: nothing known yet. Only while idle().
void reset()
{
	std::lock_guard<std::mutex> lock(mutex);
	current = Status{};
	found = Release{};
	offered = false;
	justUpdated = false;
	ownTag.clear();
	buildLine.clear();
	keptName.clear();
	keptBytes = 0;
}
}
#endif
