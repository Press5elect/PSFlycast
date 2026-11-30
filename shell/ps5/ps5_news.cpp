/*
	PSFlyCast - "What's new" from the notes' Markdown (ps5_news.h).

	Copyright 2026 Press5elect and the PSFlyCast contributors
	SPDX-License-Identifier: GPL-3.0-or-later
*/
#include "ps5_news.h"

#include <cctype>
#include <cstdio>
#include <cstring>

namespace ps5::news
{
namespace
{
std::string trim(const std::string& s)
{
	size_t a = 0, b = s.size();
	while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r'))
		a++;
	while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r'))
		b--;
	return s.substr(a, b - a);
}

bool startsWith(const std::string& s, const char *with)
{
	return s.rfind(with, 0) == 0;
}

// "Added", "Changed", "Fixed" as a section's line ("Added:", "**Added**", "### Added"): its number.
int sectionOf(const std::string& line)
{
	std::string word = line;
	while (!word.empty() && (word[0] == '#' || word[0] == ' '))
		word.erase(0, 1);
	word = plain(word);
	while (!word.empty() && (word.back() == ':' || word.back() == ' '))
		word.pop_back();
	std::string lower;
	for (char c : word)
		lower += (char)tolower((unsigned char)c);
	return lower == "added" ? 1 : lower == "changed" ? 2 : lower == "fixed" ? 3 : 0;
}

const char *sectionName(int section)
{
	return section == 1 ? "Added" : section == 2 ? "Changed" : "Fixed";
}

// A heading that starts a version's notes: "## New in v1.4.3", "## Next version (in test)".
bool isVersionHeading(const std::string& line, std::string& version)
{
	if (startsWith(line, "## New in "))
	{
		version = trim(line.substr(10));
		return true;
	}
	if (startsWith(line, "## Next version"))
	{
		version = "Next version (in test)";
		return true;
	}
	return false;
}
}

std::string plain(const std::string& markdown)
{
	std::string out;
	for (size_t i = 0; i < markdown.size(); i++)
	{
		const char c = markdown[i];
		// Notes pasted as HTML: its tags go, its entities are their characters.
		if (c == '<')
		{
			const size_t close = markdown.find('>', i + 1);
			if (close != std::string::npos && close > i + 1 && (isalpha((unsigned char)markdown[i + 1])
					|| markdown[i + 1] == '/' || markdown[i + 1] == '!'))
			{
				i = close;
				continue;
			}
		}
		if (c == '&')
		{
			static const struct { const char *name; char c; } entities[] = { { "&gt;", '>' }, { "&lt;", '<' },
					{ "&amp;", '&' }, { "&quot;", '"' }, { "&#39;", '\'' } };
			bool found = false;
			for (const auto& e : entities)
				if (markdown.compare(i, strlen(e.name), e.name) == 0)
				{
					out += e.c;
					i += strlen(e.name) - 1;
					found = true;
					break;
				}
			if (found)
				continue;
		}
		if (c == '*' && i + 1 < markdown.size() && markdown[i + 1] == '*')
		{
			i++;
			continue;
		}
		if (c == '`')
			continue;
		if (c == '[')
		{
			// [text](address): the text.
			const size_t close = markdown.find(']', i + 1);
			if (close != std::string::npos && close + 1 < markdown.size() && markdown[close + 1] == '(')
			{
				const size_t end = markdown.find(')', close + 2);
				if (end != std::string::npos)
				{
					out += plain(markdown.substr(i + 1, close - i - 1));
					i = end;
					continue;
				}
			}
		}
		out += c;
	}
	return out;
}

void addVersion(News& news, const std::string& version, const std::string& date, const std::string& markdown)
{
	news.lines.push_back({ Line::Version, version, date, 0 });
	news.versions++;
	int section = 0;
	bool started = false;		// past the version's own heading
	std::string paragraph;		// a note being read
	Line *item = nullptr;		// the item being read (its indented lines go on)
	const auto endParagraph = [&] {
		const std::string text = trim(plain(paragraph));
		if (!text.empty())
			news.lines.push_back({ Line::Note, "", text, section });
		paragraph.clear();
	};
	// Notes pasted as HTML: their items' lines run on without an indent.
	const bool html = markdown.find("<li>") != std::string::npos;
	size_t at = 0;
	while (at <= markdown.size())
	{
		size_t end = markdown.find('\n', at);
		if (end == std::string::npos)
			end = markdown.size();
		const std::string raw = markdown.substr(at, end - at);
		at = end + 1;
		std::string line = trim(raw);
		// HTML notes: a heading or a list item as its tags say, its bold as Markdown's.
		if (html)
		{
			for (const char *tag : { "<strong>", "</strong>", "<b>", "</b>" })
				for (size_t t = line.find(tag); t != std::string::npos; t = line.find(tag, t))
					line.replace(t, strlen(tag), "**");
			if (line.find("<h2>") != std::string::npos)
				line = "## " + line;
			else if (startsWith(line, "<li>"))
				line = "- " + trim(line.substr(4));
		}
		if (startsWith(line, "## "))
		{
			// The version's own heading ("## New in v1.4.3", "## New since v1.3.5 (...)") is the first;
			// the notes end where the page's next part begins (Install or update, Source, ...).
			if (!started)
			{
				started = true;
				continue;
			}
			break;
		}
		if (plain(line).empty() && !line.empty())
			continue;		// a line of tags only
		started = true;
		if (line.empty())
		{
			endParagraph();
			item = nullptr;
			continue;
		}
		if (const int s = sectionOf(line); s != 0 && !startsWith(line, "- "))
		{
			endParagraph();
			item = nullptr;
			section = s;
			news.lines.push_back({ Line::Section, sectionName(s), "", s });
			continue;
		}
		if (startsWith(line, "- ") || startsWith(line, "* "))
		{
			endParagraph();
			std::string rest = trim(line.substr(2));
			Line one{ Line::Item, "", "", section };
			if (startsWith(rest, "**"))
			{
				const size_t close = rest.find("**", 2);
				if (close != std::string::npos)
				{
					one.head = trim(plain(rest.substr(2, close - 2)));
					rest = trim(rest.substr(close + 2));
					while (!rest.empty() && (rest[0] == ':' || rest[0] == '-'))
						rest = trim(rest.substr(1));
					// "**What.** more": the head's own full stop stays with it.
				}
			}
			one.text = trim(plain(rest));
			// "**What**, more": the comma goes with the words in bold, shown apart.
			while (!one.text.empty() && one.text[0] == ',')
				one.text = trim(one.text.substr(1));
			news.lines.push_back(one);
			item = &news.lines.back();
			(section == 1 ? news.added : section == 2 ? news.changed : section == 3 ? news.fixed : news.other)++;
			continue;
		}
		if (item != nullptr && ((raw.size() > line.size() && (raw[0] == ' ' || raw[0] == '\t')) || (html && line[0] != '<')))
		{
			// The item goes on.
			item->text += (item->text.empty() ? "" : " ") + plain(line);
			continue;
		}
		item = nullptr;
		paragraph += (paragraph.empty() ? "" : " ") + line;
	}
	endParagraph();
}

News fromReadme(const std::string& readme, int most)
{
	News news;
	size_t at = 0;
	while (at < readme.size() && news.versions < most)
	{
		size_t end = readme.find('\n', at);
		if (end == std::string::npos)
			end = readme.size();
		const std::string line = trim(readme.substr(at, end - at));
		std::string version;
		if (isVersionHeading(line, version))
		{
			// This version's part: to the next "## " heading.
			size_t next = readme.find("\n## ", end);
			if (next == std::string::npos)
				next = readme.size();
			addVersion(news, version, "", readme.substr(at, next - at));
			at = next + 1;
			continue;
		}
		at = end + 1;
	}
	return news;
}

std::string summary(const News& news)
{
	std::string out;
	const auto add = [&out](int count, const char *what) {
		if (count == 0)
			return;
		if (!out.empty())
			out += "  \xc2\xb7  ";
		char text[48];
		snprintf(text, sizeof(text), "%d %s", count, what);
		out += text;
	};
	if (news.versions > 1)
		add(news.versions, "versions");
	add(news.added, "added");
	add(news.changed, "changed");
	add(news.fixed, "fixed");
	if (news.added + news.changed + news.fixed == 0)
		add(news.other, "changes");
	return out;
}
}
