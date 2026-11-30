/*
	PSFlyCast - "What's new" (ps5_news.cpp) on a PC: release notes and the README as they are written.

	Copyright 2026 Press5elect and the PSFlyCast contributors
	SPDX-License-Identifier: GPL-3.0-or-later
*/
#include "ps5_news.h"

#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

using namespace ps5::news;

static int checks = 0, failures = 0;

static void expect(bool ok, const char *what, const std::string& got = "")
{
	checks++;
	if (!ok)
	{
		failures++;
		std::printf("FAIL: %s%s%s\n", what, got.empty() ? "" : ": got ", got.c_str());
	}
}

int main(int argc, char **argv)
{
	expect(plain("**Bold** and `code` and [a link](https://x.y/z)") == "Bold and code and a link", "plain",
			plain("**Bold** and `code` and [a link](https://x.y/z)"));

	// A release's page: the notes, then what every page has.
	const std::string page =
			"## New in v1.4.3\n\n**Fixed**\n\n"
			"- **A crash when a second game was started** after the first was quit (v1.4.2): the code went\n"
			"  to a new place.\n"
			"- **Rewind** works again.\n\n"
			"Everyone on v1.4.2 should update.\n\n"
			"## Install or update\n1. Copy the folder.\n\n## Build\n\nComponent | Version\n";
	News news;
	addVersion(news, "v1.4.3", "2026-11-29", page);
	expect(news.versions == 1 && news.fixed == 2 && news.added == 0, "the counts", summary(news));
	expect(news.lines.size() == 5, "version, section, two items, a note", std::to_string(news.lines.size()));
	if (news.lines.size() == 5)
	{
		expect(news.lines[0].kind == Line::Version && news.lines[0].head == "v1.4.3" && news.lines[0].text == "2026-11-29", "the version");
		expect(news.lines[1].kind == Line::Section && news.lines[1].head == "Fixed", "the section");
		expect(news.lines[2].kind == Line::Item && news.lines[2].head == "A crash when a second game was started"
				&& news.lines[2].text == "after the first was quit (v1.4.2): the code went to a new place.", "an item that runs on",
				news.lines[2].text);
		expect(news.lines[3].head == "Rewind" && news.lines[3].text == "works again.", "a short item", news.lines[3].text);
		expect(news.lines[4].kind == Line::Note && news.lines[4].text == "Everyone on v1.4.2 should update.", "a note");
	}
	for (const Line& l : news.lines)
		expect(l.text.find("Copy the folder") == std::string::npos && l.text.find("Component") == std::string::npos,
				"nothing of the page after the notes");

	// "Added:" as the README writes it, and an item without bold words.
	News two;
	addVersion(two, "v2", "", "Added:\n\n- **Home**, the first place on start.\n- plain item\n\nChanged:\n\n- **Faster**: menus.\n");
	expect(two.added == 2 && two.changed == 1, "Added: and Changed:", summary(two));
	expect(two.lines.size() == 6 && two.lines[4].kind == Line::Section && two.lines[5].head == "Faster" && two.lines[5].text == "menus.",
			"a colon after the bold words goes", two.lines.size() == 6 ? two.lines[5].text : "");
	expect(summary(two) == "2 added  \xc2\xb7  1 changed", "the summary", summary(two));

	// Headings of other forms, Windows line ends, and notes pasted as HTML (as published).
	News since;
	addVersion(since, "v1.3.9", "", "## New since v1.3.5 (v1.3.6 to v1.3.9)\r\n\r\n**Added**\r\n\r\n- **HDR** (Settings &gt; Video): on.\r\n\r\n"
			"## Install or update\r\n1. Copy.\r\n");
	expect(since.added == 1 && since.lines.size() == 3 && since.lines[2].head == "HDR" && since.lines[2].text == "(Settings > Video): on.",
			"another heading, CR LF, an entity", since.lines.size() == 3 ? since.lines[2].text : summary(since));
	News html;
	addVersion(html, "v1.3.5", "", "<html><body>\r\n<h2>New in v1.3.5</h2>\r\n<p><strong>Fixed</strong></p>\r\n<ul>\r\n"
			"<li><strong>A wake-up</strong> no longer passes.</li>\r\n</ul>\r\n<h2>Install or update</h2>\r\n<ol><li>Copy.</li></ol>\r\n");
	expect(html.fixed == 1 && html.lines.size() == 3, "HTML notes: a section and an item, not the page after", summary(html));
	for (const Line& l : html.lines)
		expect(l.text.find('<') == std::string::npos && l.head.find('<') == std::string::npos, "no tag left", l.text);

	// The README: the newest versions, at most so many.
	const std::string readme = "# PSFlyCast\n\n## Status\n\nLatest.\n\n## Next version (in test)\n\nFixed:\n\n- **One** fix.\n\n"
			"## New in v1.4.3\n\nFixed:\n\n- **Two** fixes.\n\n## New in v1.4.2\n\nAdded:\n\n- **Three**.\n\n## Older versions\n\nSee.\n";
	const News r = fromReadme(readme, 2);
	expect(r.versions == 2 && r.fixed == 2 && r.added == 0, "the README's two newest", summary(r));
	expect(!r.lines.empty() && r.lines[0].head == "Next version (in test)", "the version in test first");
	const News all = fromReadme(readme, 10);
	expect(all.versions == 3 && all.added == 1, "every version, not what follows", summary(all));

	// The real README, when its path is given: every version is read, each has items.
	if (argc > 1)
	{
		std::ifstream f(argv[1]);
		std::stringstream ss;
		ss << f.rdbuf();
		const News real = fromReadme(ss.str(), 10);
		expect(real.versions >= 5, "the README has its last five versions", std::to_string(real.versions));
		int items = 0;
		for (const Line& l : real.lines)
			items += l.kind == Line::Item && !l.head.empty();
		expect(items >= 20, "the README's items have their bold words", std::to_string(items));
		std::printf("news: the README: %s\n", summary(real).c_str());
	}

	std::printf("news: %d checks, %d failed\n", checks, failures);
	return failures == 0 ? 0 : 1;
}
