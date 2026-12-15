/*
	PSFlyCast - cheats from GameHacking.org for the running Dreamcast game.

	Copyright 2026 Press5elect and the PSFlyCast contributors
	SPDX-License-Identifier: GPL-3.0-or-later
	After Crux2's ps5/frontend/ps5_gamehacking.cpp (Crux2 by Press5elect; GPL-3.0-or-later,
	with the additional term: keep the attribution "Crux2 by Press5elect").

	What is asked and read is in ps5_gamehacking_logic.h. Here:
	- the requests, on a thread of their own, a few seconds apart, through the title's one HTTP
	  client (ps5::net::request: its timeouts, redirects and size limit);
	- which page is the disc's: the pages of its name, compared with what its header says
	  (version, regions, product number, year); one that says it is for another disc is not taken,
	  and when two fit as well the player chooses;
	- the codes made cheats with Flycast's own reading of Action Replay codes, in a work file of
	  their own (CheatManager::addGameSharkCheat saves the game's cheat file after each code: it is
	  pointed at the work file, never at a file of the player's), then written beside the others
	  under a temporary name, checked, and put in place in one step;
	- a file written here is known by its fingerprint: one changed since (or one of that name not
	  made here) is never replaced, the new one gets another name;
	- what was found is remembered per disc (Download then uses the file it made, Update asks
	  again), "nothing found" for a week; the codes that could not be made cheats are listed, with
	  why, on the Cheats page and in <root>/data/gamehacking/<file>.txt.
*/
#include "ps5_frontend.h"
#include "ps5_gamehacking_logic.h"
#include "ps5_diag.h"

#include "cheats.h"
#include "cfg/option.h"
#include "emulator.h"
#include "reios/reios.h"
#include "stdclass.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <ctime>
#include <mutex>
#include <string>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>
#include <vector>

namespace ps5::cheats
{
void applyStates();
}

namespace ps5::gamehacking
{
namespace
{
constexpr unsigned PauseSeconds = 3;					// between two requests
constexpr time_t NothingKept = 7 * 24 * 60 * 60;		// "nothing found" is not asked again for a week

// A download: what is asked, for which disc.
struct Job
{
	Disc disc;
	std::string key;				// discKey
	std::string game;				// the game's file: the answer is only for it
	std::vector<std::string> names;
	std::string page;				// a page chosen or remembered: read it, no search
	bool again = false;				// Update: the "nothing" of the week does not hold
};

std::mutex mutex;
std::atomic<bool> working{false};
std::string lastNote;						// under mutex
// Under mutex: the last download's answer, until finish() or a choice.
std::vector<Code> found;
std::string foundTitle, foundPage, foundGame, foundKey;
std::vector<Candidate> choice;				// pages the player chooses between
Job choiceJob;
std::vector<std::string> skippedLines;		// the last file's codes that are not cheats, with why
std::string skippedGame, skippedFile;		// the game and the file they are of
std::string noteGame;						// the game lastNote is of (set on the page's thread)

void say(const std::string& line)
{
	std::lock_guard<std::mutex> lock(mutex);
	lastNote = line;
}

std::string dataDir()
{
	return rootDir + "data/gamehacking/";
}

std::string cheatsDir()
{
	return rootDir + "cheats/";
}

bool readFile(const std::string& path, std::string& out, size_t most = 4u << 20)
{
	out.clear();
	FILE *f = fopen(path.c_str(), "rb");
	if (f == nullptr)
		return false;
	char buf[16384];
	size_t n;
	while ((n = fread(buf, 1, sizeof(buf), f)) > 0 && out.size() <= most)
		out.append(buf, n);
	fclose(f);
	return out.size() <= most;
}

bool writeFile(const std::string& path, const std::string& text)
{
	mkdir((rootDir + "data").c_str(), 0777);
	mkdir(dataDir().c_str(), 0777);
	FILE *f = fopen(path.c_str(), "wb");
	if (f == nullptr)
		return false;
	const bool ok = fwrite(text.data(), 1, text.size(), f) == text.size();
	return fclose(f) == 0 && ok;
}

// What was found for a disc, in <key>.found.
bool remembered(const std::string& key, Remembered& r)
{
	std::string text;
	return !key.empty() && readFile(dataDir() + key + ".found", text, 4096) && parseRemembered(text, r);
}

struct Answer
{
	int status = -1;
	std::string body;
};

// One request, after the pause the one before it asks for. (The title's client keeps no cookies;
// none is needed here: the Dreamcast has no export, the pages and groups are read as they are.)
class Session
{
public:
	Answer ask(const char *method, const std::string& url, const std::string& form = std::string(),
			const std::string& referer = std::string())
	{
		if (asked++ > 0)
			sleep(PauseSeconds);
		std::vector<std::pair<std::string, std::string>> headers{ { "User-Agent", net::userAgent() } };
		if (!form.empty())
			headers.emplace_back("Content-Type", "application/x-www-form-urlencoded");
		if (!referer.empty())
		{
			headers.emplace_back("Referer", referer);
			headers.emplace_back("X-Requested-With", "XMLHttpRequest");
		}
		std::vector<uint8_t> out;
		Answer a;
		a.status = net::request(method, url, headers, form, out, 30);
		a.body.assign(out.begin(), out.end());
		return a;
	}

private:
	unsigned asked = 0;
};

// A page read: its title, the codes on it, its groups, what its file names say.
struct Page
{
	int status = -1;
	bool blocked = false;
	std::string title;
	std::vector<Code> codes;
	std::vector<std::string> groups, files;
};

Page readPage(Session& session, const std::string& id)
{
	Page p;
	const Answer a = session.ask("GET", gameUrl(id));
	p.status = a.status;
	p.blocked = a.status >= 0 && isBlocked(a.status, a.body);
	if (a.status != 200 || p.blocked)
		return p;
	p.title = pageTitle(a.body);
	p.codes = codes(a.body);
	p.groups = groups(a.body);
	p.files = pageFiles(a.body);
	return p;
}

// The codes of a page's groups, added to those of the page.
void readGroups(Session& session, const std::string& id, Page& p)
{
	for (size_t g = 0; g < p.groups.size(); g++)
	{
		say("Reading its codes (" + std::to_string(g + 1) + " of " + std::to_string(p.groups.size()) + " groups)...");
		const Answer group = session.ask("POST", groupUrl(), groupForm(id, p.groups[g]), std::string(Base) + "/game/" + id);
		if (group.status != 200 || isBlocked(group.status, group.body))
		{
			ps5::diag::mark("cheats: gamehacking.org: game %s group %s: HTTP %d", id.c_str(), p.groups[g].c_str(), group.status);
			continue;
		}
		for (Code& c : codes(group.body))
			if (std::none_of(p.codes.begin(), p.codes.end(), [&c](const Code& o) { return o.id == c.id; }))
				p.codes.push_back(std::move(c));
	}
}

std::string blockedLine(int status)
{
	return "GameHacking.org's Cloudflare check refused the console (HTTP " + std::to_string(status) + ").";
}

void run(Job job)
{
	auto end = [](const std::string& line) {
		ps5::diag::mark("cheats: gamehacking.org: %s", line.c_str());
		say(line);
		working = false;
	};
	auto deliver = [&job, &end](Page& page, const std::string& id, const std::string& title) {
		if (page.codes.empty())
			return end("its game page has no codes.");
		size_t count;
		{
			std::lock_guard<std::mutex> lock(mutex);
			found = std::move(page.codes);
			count = found.size();
			foundTitle = title;
			foundPage = id;
			foundGame = job.game;
			foundKey = job.key;
		}
		end(std::to_string(count) + " codes found; making them cheats...");
	};
	const std::string nothing = dataDir() + job.key + ".none";
	auto remember = [&nothing](const std::string& why) {
		writeFile(nothing, why + "\n");
	};

	Session session;
	if (!job.page.empty())
	{
		// A page chosen by the player, or the one this disc's cheats came from (Update).
		say("Reading its game page on GameHacking.org...");
		Page p = readPage(session, job.page);
		if (p.status < 0)
			return end("no answer from GameHacking.org (no network?).");
		if (p.blocked)
			return end(blockedLine(p.status));
		if (p.status != 200)
			return end("GameHacking.org answered HTTP " + std::to_string(p.status) + " for the game page.");
		readGroups(session, job.page, p);
		ps5::diag::mark("cheats: gamehacking.org: game %s (%s): %zu codes", job.page.c_str(), p.title.c_str(), p.codes.size());
		return deliver(p, job.page, p.title.empty() ? job.names.front() : p.title);
	}

	struct stat st;
	if (!job.again && stat(nothing.c_str(), &st) == 0 && time(nullptr) - st.st_mtime < NothingKept)
		return end("nothing for this disc a few days ago; asked again after a week.");

	bool sure = true;		// every answer was the site's own: "nothing" can be remembered
	std::vector<Link> pages;
	for (const std::string& title : searches(job.names))
	{
		say("Looking for \"" + title + "\" on GameHacking.org...");
		const Answer a = session.ask("GET", searchUrl(title));
		if (a.status < 0)
			return end("no answer from GameHacking.org (no network?).");
		if (isBlocked(a.status, a.body))
			return end(blockedLine(a.status));
		sure &= a.status == 200 || a.status == 404;
		const std::vector<Link> listed = a.status == 200 ? links(a.body) : std::vector<Link>();
		for (const Link& l : pickLinks(listed, job.names))
			if (std::none_of(pages.begin(), pages.end(), [&l](const Link& o) { return o.id == l.id; }))
				pages.push_back(l);
		ps5::diag::mark("cheats: gamehacking.org: \"%s\": HTTP %d, %zu listed, %zu of this name", title.c_str(), a.status,
				listed.size(), pages.size());
		if (!pages.empty())
			break;
	}
	if (pages.empty())
	{
		const std::string why = "GameHacking.org lists no game called \"" + searchTitle(job.names.front()) + "\".";
		if (sure)
			remember(why);
		return end(why);
	}

	// Each page compared with the disc: first by its title in the list (no request for a page
	// that says it is another disc), then by the file names on the page itself.
	std::vector<Candidate> cands;
	std::vector<Page> pagesRead;
	for (const Link& l : pages)
	{
		Candidate c;
		c.link = l;
		readTitle(l.title, c.says);
		c.fit = fit(job.disc, c.says);
		Page p;
		if (!c.fit.other)
		{
			say("Reading a game page of GameHacking.org (" + std::to_string(pagesRead.size() + 1) + ")...");
			p = readPage(session, l.id);
			if (p.status < 0)
				return end("no answer from GameHacking.org (no network?).");
			if (p.blocked)
				return end(blockedLine(p.status));
			if (p.status != 200)
			{
				sure = false;
				continue;
			}
			for (const std::string& f : p.files)
				readTitle(f, c.says);
			c.fit = fit(job.disc, c.says);
		}
		ps5::diag::mark("cheats: gamehacking.org: game %s \"%s\": %s%s (%d)", l.id.c_str(), l.title.c_str(),
				c.fit.other ? "another disc: " : "", c.fit.why.c_str(), c.fit.score);
		cands.push_back(std::move(c));
		pagesRead.push_back(std::move(p));
	}
	const Decision d = decide(cands);
	if (d.take >= 0)
	{
		Page& p = pagesRead[d.take];
		const std::string& id = cands[d.take].link.id;
		readGroups(session, id, p);
		ps5::diag::mark("cheats: gamehacking.org: game %s taken: %zu codes", id.c_str(), p.codes.size());
		if (p.codes.empty() && cands.size() > 1)
		{
			// Its codes are all for another device, or its groups did not answer: the other pages
			// found are offered (never taken unasked), and the week's "nothing" is not written.
			std::vector<Candidate> rest;
			for (size_t i = 0; i < cands.size(); i++)
				if ((int)i != d.take)
					rest.push_back(cands[i]);
			{
				std::lock_guard<std::mutex> lock(mutex);
				choice = std::move(rest);
				choiceJob = job;
			}
			return end("The page that fits this disc best has no Action Replay codes. Another page found may "
					"have them; choose one only if you know it fits:");
		}
		if (p.codes.empty() && sure)
			remember("its game page has no codes.");
		return deliver(p, id, p.title.empty() ? cands[d.take].link.title : p.title);
	}
	if (d.choose)
	{
		{
			std::lock_guard<std::mutex> lock(mutex);
			choice = cands;
			choiceJob = job;
		}
		return end(d.onlyOthers ? "GameHacking.org has this game, but each of its pages says it is for another version "
				"or region. Choose one only if you know it fits:"
				: "GameHacking.org has several pages that fit this disc as well. Choose one:");
	}
	end("GameHacking.org's pages for this game could not be read.");
}

// The disc of the running game: its names, its header.
Job jobForGame()
{
	Job job;
	// The game by its name: the Dreamcast list has no serials. The file's name first (it carries
	// the region: "A Game (USA)"), then the disc's own title, then its folder's name (a disc kept
	// as "A Game (USA)/disc.gdi").
	const std::string& path = settings.content.fileName;
	const size_t slash = path.find_last_of("/\\");
	const std::string file = get_file_basename(slash == std::string::npos ? path : path.substr(slash + 1));
	std::string folder;
	if (slash != std::string::npos && slash > 0)
	{
		const size_t up = path.find_last_of("/\\", slash - 1);
		folder = path.substr(up == std::string::npos ? 0 : up + 1, slash - (up == std::string::npos ? 0 : up + 1));
	}
	for (const std::string& n : { file, settings.content.title, folder })
		if (!nameKey(n).empty() && std::none_of(job.names.begin(), job.names.end(),
				[&n](const std::string& o) { return nameKey(o) == nameKey(n); }))
			job.names.push_back(n);
	job.disc = discOf(std::string(ip_meta.product_number, sizeof(ip_meta.product_number)),
			std::string(ip_meta.product_version, sizeof(ip_meta.product_version)),
			std::string(ip_meta.release_date, sizeof(ip_meta.release_date)),
			std::string(ip_meta.area_symbols, sizeof(ip_meta.area_symbols)));
	job.key = job.names.empty() ? std::string() : discKey(job.disc, job.names.front());
	job.game = settings.content.fileName;
	return job;
}

bool begin(Job job, const char *what)
{
	if (!settings.platform.isConsole() || job.names.empty())
	{
		say("Only for Dreamcast games.");
		return false;
	}
	if (working.exchange(true))
		return false;
	{
		std::lock_guard<std::mutex> lock(mutex);
		found.clear();
		choice.clear();
		skippedLines.clear();
		lastNote = "Asking GameHacking.org...";
	}
	ps5::diag::mark("cheats: gamehacking.org: %s \"%s\" (product %s, version %s, %zu regions)", what,
			job.names.front().c_str(), job.disc.product.c_str(), job.disc.version.c_str(), job.disc.regions.size());
	std::thread(run, std::move(job)).detach();
	return true;
}
} // namespace

// The note shown is of the game whose page asked (a note of another game's download is not shown).
void noteFor(const std::string& game)
{
	std::lock_guard<std::mutex> lock(mutex);
	if (noteGame != game)
		lastNote.clear();
	noteGame = game;
}

void start()
{
	noteFor(settings.content.fileName);
	Job job = jobForGame();
	Remembered r;
	if (remembered(job.key, r) && !r.file.empty())
	{
		struct stat st;
		if (stat((cheatsDir() + r.file).c_str(), &st) == 0)
		{
			// Downloaded before: that file, without asking the site (Update asks).
			ps5::cheats::select(r.file);
			say("Downloaded before: \"" + r.file.substr(0, r.file.size() - 4) + "\" chosen. Update asks GameHacking.org again.");
			return;
		}
	}
	begin(std::move(job), "asked for");
}

void update()
{
	noteFor(settings.content.fileName);
	Job job = jobForGame();
	Remembered r;
	if (remembered(job.key, r))
		job.page = r.page;
	job.again = true;
	begin(std::move(job), "update of");
}

// Asked each frame the Cheats page is open: read once per game, again after a download.
std::string downloadedGame;
bool downloadedNow = false;

bool downloaded()
{
	if (!settings.platform.isConsole())
		return false;
	if (downloadedGame != settings.content.fileName)
	{
		Remembered r;
		downloadedNow = remembered(jobForGame().key, r);
		downloadedGame = settings.content.fileName;
	}
	return downloadedNow;
}

std::vector<std::string> choices()
{
	std::lock_guard<std::mutex> lock(mutex);
	std::vector<std::string> out;
	if (choiceJob.game != settings.content.fileName)
		return out;		// another game's
	for (const Candidate& c : choice)
		out.push_back(c.link.title + (c.fit.why.empty() ? "" : " (" + std::string(c.fit.other ? "says: " : "fits: ") + c.fit.why + ")"));
	return out;
}

void choose(size_t index)
{
	Job job;
	{
		std::lock_guard<std::mutex> lock(mutex);
		if (index >= choice.size() || choiceJob.game != settings.content.fileName)
			return;
		job = choiceJob;
		job.page = choice[index].link.id;
	}
	begin(std::move(job), "chosen page for");
}

bool busy()
{
	return working;
}

std::string note()
{
	std::lock_guard<std::mutex> lock(mutex);
	return noteGame == settings.content.fileName ? lastNote : std::string();
}

std::vector<std::string> notUsable()
{
	// Of this game's last download: of the file it made while that is the game's chosen file, or of
	// none when it made none (then the note says so).
	const std::string chosen = ps5::cheats::current();
	std::lock_guard<std::mutex> lock(mutex);
	if (skippedGame != settings.content.fileName || (!skippedFile.empty() && skippedFile != chosen))
		return {};
	return skippedLines;
}

std::string finish()
{
	std::vector<Code> codes;
	std::string title, page, key;
	{
		std::lock_guard<std::mutex> lock(mutex);
		if (working || found.empty() || foundGame != settings.content.fileName)
			return "";
		codes = std::move(found);
		found.clear();
		title = foundTitle;
		page = foundPage;
		key = foundKey;
	}
	const std::string gameId = settings.content.gameId;
	if (gameId.empty())
		return "";
	// Flycast saves the game's cheat file after each code it reads: while these are read, that
	// file is a work file of this download's own, never a file of the player's.
	const std::string before = config::loadStr("cheats", gameId);
	const std::string work = dataDir() + "work.cht";
	mkdir((rootDir + "data").c_str(), 0777);
	mkdir(dataDir().c_str(), 0777);
	unlink(work.c_str());
	config::saveStr("cheats", gameId, work);
	cheatManager.reset("");
	cheatManager.reset(gameId);
	auto restore = [&]() {
		config::saveStr("cheats", gameId, before);
		cheatManager.reset("");
		cheatManager.reset(gameId);
		ps5::cheats::applyStates();
		unlink(work.c_str());
	};

	unsigned made = 0;
	std::vector<std::string> skipped;
	for (const Code& c : codes)
	{
		if (!usable(c.code))
		{
			skipped.push_back(c.name + ": not whole Action Replay codes (a value to fill in, or another device's)");
			ps5::diag::mark("cheats: gamehacking.org: code %s not usable: %s", c.id.c_str(), c.code.c_str());
			continue;
		}
		try {
			cheatManager.addGameSharkCheat(c.name, c.code);
			made++;
		} catch (const std::exception& e) {
			skipped.push_back(c.name + ": " + e.what() + " (" + c.device + ")");
			ps5::diag::mark("cheats: gamehacking.org: code %s not read: %s", c.id.c_str(), e.what());
		}
	}
	{
		std::lock_guard<std::mutex> lock(mutex);
		skippedLines = skipped;
		skippedGame = settings.content.fileName;
		skippedFile.clear();		// the file's name, once it is written
	}
	if (made == 0)
	{
		restore();
		say("None of its " + std::to_string(codes.size()) + " codes could be made cheats (listed below).");
		return "";
	}

	// The file's name; one there that was not written here as it is now is kept.
	std::string kept;
	const std::string name = placeFor(fileName(title),
			[](const std::string& n, std::string& text) {
				// There when it is there, read or not: one that cannot be read is kept, not replaced.
				struct stat st;
				if (stat((cheatsDir() + n).c_str(), &st) != 0)
					return false;
				if (!readFile(cheatsDir() + n, text))
					text = "\x01not read";
				return true;
			},
			[](const std::string& n, std::string& text) { return readFile(dataDir() + n + ".made", text, 64); }, &kept);
	if (name.empty())
	{
		restore();
		say("The cheats folder has 99 files of this name already; nothing was written.");
		return "";
	}
	mkdir(cheatsDir().c_str(), 0777);
	const std::string path = cheatsDir() + name;
	const std::string part = cheatsDir() + "." + name + ".part";
	unlink(part.c_str());
	try {
		cheatManager.saveCheatFile(part);
	} catch (const std::exception& e) {
		unlink(part.c_str());
		restore();
		say(std::string("The cheat file could not be written: ") + e.what());
		return "";
	}
	std::string written;
	const int count = readFile(part, written) ? chtCount(written) : -1;
	if (count <= 0 || rename(part.c_str(), path.c_str()) != 0)
	{
		unlink(part.c_str());
		restore();
		say("The cheat file could not be written whole; the cheats there were left as they were.");
		return "";
	}
	chmod(path.c_str(), 0666);
	writeFile(dataDir() + name + ".made", fingerprint(written) + "\n");
	writeFile(dataDir() + key + ".found", rememberedText({ page, title, name }));
	downloadedGame.clear();
	unlink((dataDir() + key + ".none").c_str());
	std::string report;
	for (const std::string& s : skipped)
		report += s + "\n";
	if (skipped.empty())
		unlink((dataDir() + name + ".txt").c_str());
	else
		writeFile(dataDir() + name + ".txt", report);
	ps5::cheats::select(name);
	unlink(work.c_str());
	{
		std::lock_guard<std::mutex> lock(mutex);
		skippedFile = name;
	}

	std::string line = std::to_string(made) + (made == 1 ? " code" : " codes") + " saved as \"" + name.substr(0, name.size() - 4) + "\"";
	if (!skipped.empty())
		line += "; " + std::to_string(skipped.size()) + " codes could not be made cheats (listed below)";
	if (!kept.empty())
		line += "; \"" + kept.substr(0, kept.size() - 4) + "\" is kept as it is (changed since it was downloaded, or not made by this download)";
	line += ".";
	ps5::diag::mark("cheats: gamehacking.org: %s", line.c_str());
	say(line);
	return name;
}

} // namespace ps5::gamehacking
