/*
	PSFlyCast - cheats from GameHacking.org for the running Dreamcast game.

	Copyright 2026 Press5elect and the PSFlyCast contributors
	SPDX-License-Identifier: GPL-3.0-or-later
	After Crux2's ps5/frontend/ps5_gamehacking.cpp (Crux2 by Press5elect; GPL-3.0-or-later,
	with the additional term: keep the attribution "Crux2 by Press5elect").

	What is asked and read is in ps5_gamehacking_logic.h. Here: the requests, on a
	thread of their own, a few seconds apart, through the title's one HTTP client;
	"nothing found" remembered for a week (<root>/data/gamehacking/<title>.none);
	and the codes made the game's cheats with Flycast's own reading of Action
	Replay codes, saved as a cheat file beside the others.
*/
#include "ps5_frontend.h"
#include "ps5_gamehacking_logic.h"
#include "ps5_diag.h"

#include "cheats.h"
#include "emulator.h"
#include "stdclass.h"

#include <algorithm>
#include <atomic>
#include <ctime>
#include <mutex>
#include <string>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>
#include <vector>

namespace ps5::gamehacking
{
namespace
{
constexpr unsigned PauseSeconds = 3;					// between two requests
constexpr time_t NothingKept = 7 * 24 * 60 * 60;		// "nothing found" is not asked again for a week

std::mutex mutex;
std::atomic<bool> working{false};
std::string lastNote;			// under mutex
std::vector<Code> found;		// under mutex: the codes of the last download, until finish()
std::string foundTitle;			// under mutex
std::string foundGame;			// under mutex: the game file they were asked for

void say(const std::string& line)
{
	std::lock_guard<std::mutex> lock(mutex);
	lastNote = line;
}

std::string nothingPath(const std::string& key)
{
	std::string file;
	for (char c : key)
		file.push_back(c == ' ' ? '_' : c);
	return rootDir + "data/gamehacking/" + file.substr(0, 100) + ".none";
}

struct Answer
{
	int status = -1;
	std::string body;
};

// One request, after the pause the one before it asks for.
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

void run(std::string game, std::vector<std::string> names)
{
	auto end = [](const std::string& line) {
		ps5::diag::mark("cheats: gamehacking.org: %s", line.c_str());
		say(line);
		working = false;
	};
	struct stat st;
	std::string key;	// the names asked for: two games of one file name ("disc.gdi") are not one
	for (const std::string& n : names)
		key += (key.empty() ? "" : "+") + nameKey(n);
	const std::string nothing = nothingPath(key);
	if (stat(nothing.c_str(), &st) == 0 && time(nullptr) - st.st_mtime < NothingKept)
		return end("nothing for \"" + key + "\" a few days ago; asked again after a week.");

	Session session;
	bool sure = true;		// every answer was the site's own: "nothing" can be remembered
	std::vector<std::string> pages;
	for (const std::string& title : searches(names))
	{
		say("Looking for \"" + title + "\" on GameHacking.org...");
		const Answer a = session.ask("GET", searchUrl(title));
		if (a.status < 0)
			return end("no answer from GameHacking.org (no network?).");
		if (isBlocked(a.status, a.body))
			return end("GameHacking.org's Cloudflare check refused the console (HTTP " + std::to_string(a.status) + ").");
		sure &= a.status == 200 || a.status == 404;
		const std::vector<Link> listed = a.status == 200 ? links(a.body) : std::vector<Link>();
		for (const std::string& id : pick(listed, names))
			if (std::find(pages.begin(), pages.end(), id) == pages.end())
				pages.push_back(id);
		ps5::diag::mark("cheats: gamehacking.org: \"%s\": HTTP %d, %zu listed, %zu of this game", title.c_str(), a.status,
				listed.size(), pages.size());
		if (!pages.empty())
			break;
	}

	std::vector<Code> codes;
	std::string title;
	unsigned read = 0;
	for (const std::string& id : pages)
	{
		if (read++ >= MostPages)
			break;
		say("Reading a game page of GameHacking.org (" + std::to_string(read) + ")...");
		const std::string url = gameUrl(id);
		const Answer page = session.ask("GET", url);
		if (page.status < 0)
			return end("no answer from GameHacking.org (no network?).");
		if (isBlocked(page.status, page.body))
			return end("GameHacking.org's Cloudflare check refused the console (HTTP " + std::to_string(page.status) + ").");
		if (page.status != 200)
		{
			sure = false;
			continue;
		}
		title = pageTitle(page.body);
		codes = ps5::gamehacking::codes(page.body);
		const std::vector<std::string> more = groups(page.body);
		for (size_t g = 0; g < more.size(); g++)
		{
			say("Reading its codes (" + std::to_string(g + 1) + " of " + std::to_string(more.size()) + " groups)...");
			const Answer group = session.ask("POST", groupUrl(), groupForm(id, more[g]), std::string(Base) + "/game/" + id);
			if (group.status != 200 || isBlocked(group.status, group.body))
			{
				ps5::diag::mark("cheats: gamehacking.org: game %s group %s: HTTP %d", id.c_str(), more[g].c_str(), group.status);
				continue;
			}
			for (Code& c : ps5::gamehacking::codes(group.body))
				if (std::none_of(codes.begin(), codes.end(), [&c](const Code& o) { return o.id == c.id; }))
					codes.push_back(std::move(c));
		}
		ps5::diag::mark("cheats: gamehacking.org: game %s (%s): %zu codes, %zu groups", id.c_str(), title.c_str(),
				codes.size(), more.size());
		if (!codes.empty())
			break;
	}

	if (codes.empty())
	{
		const std::string why = title.empty() ? "GameHacking.org lists no game called \"" + searchTitle(names.front()) + "\"."
				: "its game page has no codes.";
		if (sure)
		{
			mkdir((rootDir + "data/gamehacking").c_str(), 0777);
			if (FILE *f = fopen(nothing.c_str(), "w"))
			{
				fprintf(f, "%s\n", why.c_str());
				fclose(f);
			}
		}
		return end(why);
	}
	{
		std::lock_guard<std::mutex> lock(mutex);
		found = std::move(codes);
		foundTitle = title.empty() ? names.front() : title;
		foundGame = game;
	}
	end(std::to_string(found.size()) + " codes found; making them cheats...");
}
} // namespace

void start()
{
	if (working.exchange(true))
		return;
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
	std::vector<std::string> names;
	for (const std::string& n : { file, settings.content.title, folder })
		if (!nameKey(n).empty() && std::none_of(names.begin(), names.end(),
				[&n](const std::string& o) { return nameKey(o) == nameKey(n); }))
			names.push_back(n);
	if (!settings.platform.isConsole() || names.empty())
	{
		say("Only for Dreamcast games.");
		working = false;
		return;
	}
	const std::string game = settings.content.fileName;
	{
		std::lock_guard<std::mutex> lock(mutex);
		found.clear();
		lastNote = "Asking GameHacking.org...";
	}
	ps5::diag::mark("cheats: gamehacking.org: asked for \"%s\"", names.front().c_str());
	std::thread(run, game, names).detach();
}

bool busy()
{
	return working;
}

std::string note()
{
	std::lock_guard<std::mutex> lock(mutex);
	return lastNote;
}

std::string finish()
{
	std::vector<Code> codes;
	std::string title;
	{
		std::lock_guard<std::mutex> lock(mutex);
		if (working || found.empty() || foundGame != settings.content.fileName)
			return "";
		codes = std::move(found);
		found.clear();
		title = foundTitle;
	}
	// The game's cheats are only these while they are made (the fixes Flycast applies to a few games
	// by itself stay, and are not written); the file is then chosen for the game as any other.
	ps5::cheats::select("");
	unsigned made = 0, skipped = 0;
	for (const Code& c : codes)
	{
		if (!usable(c.code))
		{
			skipped++;
			continue;
		}
		try {
			cheatManager.addGameSharkCheat(c.name, c.code);
			made++;
		} catch (const std::exception& e) {
			skipped++;
			ps5::diag::mark("cheats: gamehacking.org: code %s not read: %s", c.id.c_str(), e.what());
		}
	}
	if (made == 0)
	{
		say("None of its " + std::to_string(codes.size()) + " codes could be read as Action Replay codes.");
		ps5::diag::mark("cheats: gamehacking.org: none of %zu codes read", codes.size());
		return "";
	}
	const std::string name = fileName(title);
	const std::string dir = rootDir + "cheats/";
	mkdir(dir.c_str(), 0777);
	try {
		cheatManager.saveCheatFile(dir + name);
	} catch (const std::exception& e) {
		say(std::string("The cheat file could not be written: ") + e.what());
		return "";
	}
	chmod((dir + name).c_str(), 0666);
	ps5::cheats::select(name);
	const std::string line = std::to_string(made) + " cheats saved as \"" + name.substr(0, name.size() - 4) + "\"" +
			(skipped ? " (" + std::to_string(skipped) + " codes not usable)" : "") + ".";
	ps5::diag::mark("cheats: gamehacking.org: %s", line.c_str());
	say(line);
	return name;
}
} // namespace ps5::gamehacking
