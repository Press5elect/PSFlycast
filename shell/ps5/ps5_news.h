/*
	PSFlyCast - "What's new": a version's notes, as the releases and the README write them in
	Markdown, made into lines to show (the update offer, Settings > System > What's new).

	Copyright 2026 Press5elect and the PSFlyCast contributors
	SPDX-License-Identifier: GPL-3.0-or-later

	The notes are "## New in v1.4.3", then "Added:" / "Changed:" / "Fixed:" (or **Added** ...),
	each followed by items "- **What**: how", an item running on over the indented lines under it.
	A paragraph that is no item is a note. A release's page goes on after its notes (Install or
	update, Source, Build): what comes under the next "## " heading is not the notes.
*/
#pragma once
#include <string>
#include <vector>

namespace ps5::news
{
struct Line
{
	enum Kind { Version, Section, Item, Note } kind;
	std::string head;		// Version: "v1.4.3"; Section: "Added"; Item: its bold words
	std::string text;		// Version: its date, or ""; Item: the rest; Note: the paragraph
	int section = 0;		// 1 Added, 2 Changed, 3 Fixed, 0 none (an Item's and a Section's)
};

struct News
{
	std::vector<Line> lines;
	int versions = 0, added = 0, changed = 0, fixed = 0, other = 0;
	bool empty() const { return lines.empty(); }
};

// Markdown's inline marks taken out: **bold**, `code`, [text](link) as the text.
std::string plain(const std::string& markdown);
// One version's notes, appended: `version` "v1.4.3", `date` "2026-11-29" or "".
void addVersion(News& news, const std::string& version, const std::string& date, const std::string& markdown);
// The README's versions, newest first: each "## New in vX" (and "## Next version (in test)"), at
// most `most` of them.
News fromReadme(const std::string& readme, int most);
// "1 version  ·  3 added  ·  5 changed  ·  9 fixed"
std::string summary(const News& news);
}
