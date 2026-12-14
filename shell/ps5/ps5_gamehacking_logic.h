/*
	PSFlyCast - cheats from GameHacking.org: what is read of its pages and what is sent to it.

	Copyright 2026 Press5elect and the PSFlyCast contributors
	SPDX-License-Identifier: GPL-3.0-or-later
	Ported from Crux2's ps5/frontend/ps5_gamehacking_logic.h (Crux2 by Press5elect;
	GPL-3.0-or-later, with the additional term: keep the attribution "Crux2 by Press5elect").

	GameHacking.org keeps the codes of the old cheat devices. It has no API, and
	for the Dreamcast no export (its export's list of formats is empty there), so
	for one game, when its player asks (never for all games at once), the console

	  1. asks the Dreamcast list for the game's title (gamehacking.org/system/dc/<title>):
	     links to game pages, each with its title ("A Game (USA)");
	  2. keeps those whose title is the game's (brackets and case aside; the
	     Dreamcast list has no serials to go by), the one of the game's region
	     ("(USA)", "(Europe)", as its file is named) first;
	  3. reads that page, as Action Replay codes (the page's own Device filter,
	     ?format=ar): the codes written on it (a checkbox named codID[], the code's name,
	     its device, the code in a <pre>), and those of its groups, which the page
	     loads apart (/modules/game.php).

	Flycast turns the codes into its own cheats (CheatManager::addGameSharkCheat).
	A few seconds between requests: this is someone's server. The site is behind
	Cloudflare, which can answer a program with a browser check instead of the
	page: that is told apart (isBlocked) and said plainly.

	Nothing of Flycast or the console here: shell/ps5/tests/gamehacking runs it on a PC.
*/
#pragma once

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

namespace ps5::gamehacking
{
inline constexpr const char *Base = "https://gamehacking.org";
inline constexpr unsigned MostSearches = 2;	// spellings of the title asked for
inline constexpr unsigned MostPages = 3;	// game pages read for one game
inline constexpr unsigned MostGroups = 8;	// groups of codes asked for on a page

namespace detail
{
inline char up(char c) { return (char)std::toupper((unsigned char)c); }
inline bool alnum(char c) { return std::isalnum((unsigned char)c) != 0; }

inline std::string lower(std::string_view s)
{
	std::string out(s);
	for (char& c : out)
		c = (char)std::tolower((unsigned char)c);
	return out;
}

inline std::string trim(std::string_view s)
{
	size_t a = 0, b = s.size();
	while (a < b && std::isspace((unsigned char)s[a]))
		a++;
	while (b > a && std::isspace((unsigned char)s[b - 1]))
		b--;
	return std::string(s.substr(a, b - a));
}

// The few entities the pages use, and numeric ones.
inline std::string unescape(std::string_view s)
{
	std::string out;
	for (size_t i = 0; i < s.size(); i++)
	{
		if (s[i] != '&')
		{
			out.push_back(s[i]);
			continue;
		}
		const size_t semi = s.find(';', i);
		if (semi == std::string_view::npos || semi - i > 8)
		{
			out.push_back('&');
			continue;
		}
		const std::string_view name = s.substr(i + 1, semi - i - 1);
		unsigned code = 0;
		if (name == "amp") out.push_back('&');
		else if (name == "lt") out.push_back('<');
		else if (name == "gt") out.push_back('>');
		else if (name == "quot") out.push_back('"');
		else if (name == "apos") out.push_back('\'');
		else if (name == "nbsp") out.push_back(' ');
		else if (!name.empty() && name[0] == '#' && std::sscanf(std::string(name.substr(1)).c_str(),
				name.size() > 1 && (name[1] == 'x' || name[1] == 'X') ? "x%x" : "%u", &code) == 1 && code > 0 && code < 128)
			out.push_back((char)code);
		else
		{
			out.push_back('&');
			continue;
		}
		i = semi;
	}
	return out;
}

// The text of a piece of HTML: tags left out (a <br> is a line), entities read, spaces made single.
inline std::string text(std::string_view html, bool lines = false)
{
	std::string raw;
	for (size_t i = 0; i < html.size(); i++)
	{
		if (html[i] == '<')
		{
			const size_t end = html.find('>', i);
			if (end == std::string_view::npos)
				break;
			const std::string tag = lower(html.substr(i + 1, std::min<size_t>(3, end - i - 1)));
			raw.push_back(lines && tag.rfind("br", 0) == 0 ? '\n' : ' ');
			i = end;
		}
		else
			raw.push_back(html[i]);
	}
	raw = unescape(raw);
	std::string out;
	bool space = false;
	for (char c : raw)
	{
		if (c == '\n' && lines)
		{
			while (!out.empty() && out.back() == ' ')
				out.pop_back();
			out.push_back('\n');
			space = false;
		}
		else if (std::isspace((unsigned char)c))
			space = !out.empty() && out.back() != '\n';
		else
		{
			if (space)
				out.push_back(' ');
			out.push_back(c);
			space = false;
		}
	}
	return trim(out);
}

// What comes after `key` up to the next `end`, from `at`.
inline std::string_view between(std::string_view s, size_t at, std::string_view key, std::string_view end)
{
	const size_t a = s.find(key, at);
	if (a == std::string_view::npos)
		return {};
	const size_t b = s.find(end, a + key.size());
	if (b == std::string_view::npos)
		return {};
	return s.substr(a + key.size(), b - a - key.size());
}
} // namespace detail

/// The title as the search is asked it: without what is in brackets ("(USA)", "[!]"), spaces made
/// single; empty when nothing is left.
inline std::string searchTitle(std::string_view title)
{
	std::string out;
	int depth = 0;
	for (char c : title)
	{
		if (c == '(' || c == '[')
			depth++;
		else if ((c == ')' || c == ']') && depth > 0)
			depth--;
		else if (depth == 0)
			out.push_back(c);
	}
	std::string single;
	for (char c : detail::trim(out))
	{
		if (std::isspace((unsigned char)c) && !single.empty() && single.back() == ' ')
			continue;
		single.push_back(std::isspace((unsigned char)c) ? ' ' : c);
	}
	// A disc's version as TOSEC names it ("A Game v1.001": a dot in it) is not the game's title.
	std::string out2;
	size_t i = 0;
	while (i < single.size())
	{
		size_t e = single.find(' ', i);
		if (e == std::string::npos)
			e = single.size();
		const std::string_view w = std::string_view(single).substr(i, e - i);
		const bool version = w.size() >= 2 && (w[0] == 'v' || w[0] == 'V') && std::isdigit((unsigned char)w[1])
				&& w.find('.') != std::string_view::npos
				&& std::all_of(w.begin() + 1, w.end(), [](char c) { return std::isdigit((unsigned char)c) || c == '.'; });
		if (!version)
		{
			if (!out2.empty())
				out2.push_back(' ');
			out2.append(w);
		}
		i = e + 1;
	}
	return out2;
}

/// A title as titles are compared: its words, lower case, letters and digits only ("&" is "and"),
/// what is in brackets and a version left out: "A Game: Second-Run v1.001 (USA)" is
/// "a game second run".
inline std::string nameKey(std::string_view title)
{
	std::string out;
	bool space = false;
	for (char c : searchTitle(title))
	{
		if (detail::alnum(c))
		{
			if (space && !out.empty())
				out.push_back(' ');
			out.push_back((char)std::tolower((unsigned char)c));
			space = false;
		}
		else if (c == '&')
		{
			if (!out.empty())
				out.push_back(' ');
			out += "and";
			space = true;
		}
		else
			space = true;
	}
	return out;
}

/// What a title has in brackets, lower case, each word apart, a region named one way whichever way
/// the name writes it (TOSEC's "US", "PAL", "JP" are "usa", "europe", "japan"):
/// "A Game (USA, Europe) [!]" has "usa", "europe" and "!".
inline std::vector<std::string> tags(std::string_view title)
{
	std::vector<std::string> out;
	std::string word;
	int depth = 0;
	auto put = [&]() {
		if (word == "us")
			word = "usa";
		else if (word == "eu" || word == "pal")
			word = "europe";
		else if (word == "jp" || word == "ja" || word == "jpn")
			word = "japan";
		if (!word.empty() && std::find(out.begin(), out.end(), word) == out.end())
			out.push_back(word);
		word.clear();
	};
	for (char c : title)
	{
		if (c == '(' || c == '[')
			depth++;
		else if (c == ')' || c == ']')
		{
			put();
			depth = std::max(0, depth - 1);
		}
		else if (depth > 0 && (c == ',' || std::isspace((unsigned char)c)))
			put();
		else if (depth > 0)
			word.push_back((char)std::tolower((unsigned char)c));
	}
	return out;
}

/// The titles to ask for, in order, once each (ignoring case), at most MostSearches: each name's
/// bare title, then the part before a ':' or " - " (a subtitle the list may not have).
inline std::vector<std::string> searches(const std::vector<std::string>& names)
{
	std::vector<std::string> all;
	auto add = [&all](const std::string& t) {
		if (t.empty())
			return;
		for (const std::string& a : all)
			if (detail::lower(a) == detail::lower(t))
				return;
		all.push_back(t);
	};
	for (const std::string& n : names)
		add(searchTitle(n));
	for (const std::string& n : names)
	{
		const std::string t = searchTitle(n);
		size_t cut = std::min(t.find(':'), t.find(" - "));
		if (cut != std::string::npos)
			add(detail::trim(t.substr(0, cut)));
	}
	if (all.size() > MostSearches)
		all.resize(MostSearches);
	return all;
}

/// A piece of a path or a form value, percent-encoded.
inline std::string encode(std::string_view s)
{
	static const char hex[] = "0123456789ABCDEF";
	std::string out;
	for (unsigned char c : s)
	{
		if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~')
			out.push_back((char)c);
		else
		{
			out.push_back('%');
			out.push_back(hex[c >> 4]);
			out.push_back(hex[c & 15]);
		}
	}
	return out;
}

inline std::string searchUrl(std::string_view title)
{
	return std::string(Base) + "/system/dc/" + encode(title);
}

/// A game's page, its codes as Action Replay codes (the page's Device filter).
inline std::string gameUrl(std::string_view id)
{
	return std::string(Base) + "/game/" + std::string(id) + "/?name=&format=ar";
}

inline std::string groupUrl()
{
	return std::string(Base) + "/modules/game.php";
}

/// The form that asks a page for one group of its codes, as its heading's script sends it
/// (jQuery's way of writing the filter), as Action Replay codes.
inline std::string groupForm(std::string_view gameId, std::string_view groupId)
{
	return "gamID=" + encode(gameId) + "&grpID=" + encode(groupId) +
			"&filter%5Bname%5D=&filter%5Bformat%5D=ar&filter%5Benc%5D=&filter%5Bhacker%5D=";
}

/// A game page a list links to.
struct Link
{
	std::string id;		// "51815" (gamehacking.org/game/51815)
	std::string title;	// "A Game (USA)": its group's title and the link's own text
	int codes = -1;		// what the list says it has; -1 when the list does not say
};

/// The game pages a list links to (href="/game/ID" or "https://gamehacking.org/game/ID"), in order,
/// once each, at most `most`. The Dreamcast list puts a game's versions under a heading row
/// (<th class="active">A Game v1.001</th>), each linked by what tells it apart ("(USA)",
/// "(1999)(Maker)(PAL)[!]") with its number of codes in the row's last cell: a link's title is the
/// heading's and its own text, unless its text already names the game.
inline std::vector<Link> links(std::string_view html, size_t most = 100)
{
	std::vector<Link> out;
	static const std::string_view heading = "<th class=\"active\"";
	static const std::string_view keys[] = { "href=\"/game/", "href=\"https://gamehacking.org/game/" };
	std::string group;
	size_t at = 0;
	while (out.size() < most)
	{
		size_t best = html.find(heading, at), len = 0;
		for (std::string_view key : keys)
		{
			const size_t f = html.find(key, at);
			if (f < best)
				best = f, len = key.size();
		}
		if (best == std::string_view::npos)
			break;
		if (len == 0)
		{
			const size_t gt = html.find('>', best);
			const size_t end = gt == std::string_view::npos ? gt : html.find("</th>", gt);
			if (end == std::string_view::npos)
				break;
			group = detail::text(std::string(html.substr(gt + 1, end - gt - 1)).c_str());
			at = end;
			continue;
		}
		size_t i = best + len;
		Link l;
		while (i < html.size() && std::isdigit((unsigned char)html[i]))
			l.id.push_back(html[i++]);
		at = i;
		if (l.id.empty() || i >= html.size() || (html[i] != '"' && html[i] != '/' && html[i] != '?' && html[i] != '#'))
			continue;
		const size_t gt = html.find('>', i);
		const size_t end = gt == std::string_view::npos ? gt : html.find("</a>", gt);
		if (end == std::string_view::npos)
			continue;
		std::string_view inside = html.substr(gt + 1, end - gt - 1);
		const size_t small = inside.find("<small");
		if (small != std::string_view::npos)
			inside = inside.substr(0, small);
		const std::string own = detail::text(std::string(inside).c_str());
		const std::string g = nameKey(group), o = nameKey(own);
		l.title = group.empty() || (!g.empty() && o.compare(0, g.size(), g) == 0) ? own
				: own.empty() ? group : group + " " + own;
		// The row's last cell, when it is a number: the codes the page has.
		const size_t row = html.find("</tr>", end);
		const std::string_view cells = html.substr(end, row == std::string_view::npos ? 0 : row - end);
		const size_t td = cells.rfind("<td");
		if (td != std::string_view::npos)
		{
			const size_t open = cells.find('>', td), close = cells.find("</td>", td);
			if (open != std::string_view::npos && close != std::string_view::npos && open < close)
			{
				const std::string n = detail::trim(cells.substr(open + 1, close - open - 1));
				if (!n.empty() && n.size() < 7 && std::all_of(n.begin(), n.end(), [](char c) { return std::isdigit((unsigned char)c) != 0; }))
					l.codes = std::stoi(n);
			}
		}
		at = end;
		if (std::none_of(out.begin(), out.end(), [&l](const Link& o) { return o.id == l.id; }))
			out.push_back(std::move(l));
	}
	return out;
}

/// The game pages whose title is the game's, best first, at most MostPages: a title that is one of
/// `names` (nameKey: brackets, version and case aside), those sharing more of the game's own tags
/// ("usa", "europe", "japan", from `names`) before the others, then those with more codes, in the
/// list's order otherwise; none the list says has no codes. None when
/// no title is the game's: another game's codes are worse than none.
inline std::vector<std::string> pick(const std::vector<Link>& found, const std::vector<std::string>& names)
{
	std::vector<std::string> keys, want;
	for (const std::string& n : names)
	{
		const std::string k = nameKey(n);
		if (!k.empty() && std::find(keys.begin(), keys.end(), k) == keys.end())
			keys.push_back(k);
		for (const std::string& t : tags(n))
			if (std::find(want.begin(), want.end(), t) == want.end())
				want.push_back(t);
	}
	std::vector<std::pair<int, size_t>> scored;	// (shared tags, place in the list)
	for (size_t i = 0; i < found.size(); i++)
	{
		if (found[i].codes == 0 || std::find(keys.begin(), keys.end(), nameKey(found[i].title)) == keys.end())
			continue;
		int shared = 0;
		for (const std::string& t : tags(found[i].title))
			shared += std::find(want.begin(), want.end(), t) != want.end();
		scored.emplace_back(shared, i);
	}
	std::stable_sort(scored.begin(), scored.end(), [&found](const auto& a, const auto& b) {
		if (a.first != b.first)
			return a.first > b.first;
		return found[a.second].codes > found[b.second].codes;
	});
	std::vector<std::string> out;
	for (const auto& s : scored)
		if (out.size() < MostPages)
			out.push_back(found[s.second].id);
	return out;
}

/// A code on a page.
struct Code
{
	std::string id;		// "610797"
	std::string name;	// "Infinite Tries P1"
	std::string device;	// "Action Replay/Gameshark"
	std::string code;	// "3401263E 00000003", a line each
};

/// Whether a code is what Flycast reads: pairs of 8 hexadecimal digits, spaces or not between them,
/// nothing else (a code with a value to choose has letters or '?' where it goes).
inline bool usable(const std::string& code)
{
	size_t digits = 0, run = 0;
	for (char c : code)
	{
		if (std::isxdigit((unsigned char)c))
		{
			digits++;
			run++;
		}
		else if (std::isspace((unsigned char)c))
		{
			if (run % 8 != 0)
				return false;
			run = 0;
		}
		else
			return false;
	}
	return digits > 0 && run % 8 == 0 && digits % 16 == 0;
}

/// The codes written on a page (or a group of it): each checkbox named codID[] with its label, the
/// device after it and the first <pre> before the next code. Once each, by id.
inline std::vector<Code> codes(std::string_view html)
{
	std::vector<Code> out;
	static const std::string_view key = "name=\"codID[]\"";
	size_t at = html.find(key);
	while (at != std::string_view::npos)
	{
		const size_t next = html.find(key, at + key.size());
		const size_t open = html.rfind('<', at);
		const size_t close = html.find('>', at);
		const size_t start = at;
		const std::string_view part = html.substr(start, (next == std::string_view::npos ? html.size() : next) - start);
		at = next;
		if (open == std::string_view::npos || close == std::string_view::npos)
			continue;
		Code c;
		const std::string_view tag = html.substr(open, close - open);
		for (const std::string_view v : { std::string_view("value=\""), std::string_view("value='") })
		{
			const size_t f = tag.find(v);
			if (f == std::string_view::npos)
				continue;
			for (size_t i = f + v.size(); i < tag.size() && std::isdigit((unsigned char)tag[i]); i++)
				c.id.push_back(tag[i]);
			break;
		}
		if (c.id.empty())
			continue;
		// The label: what follows the checkbox up to </label>.
		const size_t afterTag = close - start + 1;
		const size_t labelEnd = part.find("</label>", afterTag);
		if (labelEnd != std::string_view::npos)
			c.name = detail::text(part.substr(afterTag, labelEnd - afterTag));
		// The device: the <small> of the column after the name's ("by <hacker>" is the name's own).
		const size_t column = part.find("col-sm-3", labelEnd == std::string_view::npos ? afterTag : labelEnd);
		if (column != std::string_view::npos)
			c.device = detail::text(detail::between(part, column, "<small>", "</small>"));
		const std::string_view pre = detail::between(part, 0, "<pre", "</pre>");
		if (!pre.empty())
		{
			const size_t gt = pre.find('>');
			c.code = gt == std::string_view::npos ? std::string() : detail::text(pre.substr(gt + 1), true);
		}
		if (c.name.empty())
			c.name = "Code " + c.id;
		if (std::none_of(out.begin(), out.end(), [&c](const Code& o) { return o.id == c.id; }))
			out.push_back(std::move(c));
	}
	return out;
}

/// The groups of codes a page loads apart (fillGroup({ gamID: 1, grpID: 2, ... })): their ids, in
/// order, once each, at most MostGroups.
inline std::vector<std::string> groups(std::string_view html)
{
	std::vector<std::string> out;
	size_t at = 0;
	for (;;)
	{
		const size_t f = html.find("fillGroup(", at);
		if (f == std::string_view::npos || out.size() >= MostGroups)
			break;
		at = f + 10;
		const size_t g = html.find("grpID", at);
		if (g == std::string_view::npos || g - at > 80)
			continue;
		size_t i = g + 5;
		while (i < html.size() && (html[i] == ':' || html[i] == ' ' || html[i] == '"' || html[i] == '\''))
			i++;
		std::string id;
		while (i < html.size() && std::isdigit((unsigned char)html[i]))
			id.push_back(html[i++]);
		if (!id.empty() && std::find(out.begin(), out.end(), id) == out.end())
			out.push_back(id);
	}
	return out;
}

/// The page's title: its <h1>, else its <title> without the site's name.
inline std::string pageTitle(std::string_view html)
{
	std::string t = detail::text(detail::between(html, 0, "<title>", "</title>"));
	static const std::string_view site = "GameHacking.org | ";
	if (t.rfind(site, 0) == 0)
		t = t.substr(site.size());
	return t;
}

/// Whether an answer is Cloudflare's browser check or block page instead of the site's.
inline bool isBlocked(int status, std::string_view body)
{
	const std::string head = detail::lower(body.substr(0, 4096));
	const bool page = head.find("<title>just a moment") != std::string::npos ||
			head.find("<title>attention required") != std::string::npos ||
			head.find("/cdn-cgi/challenge-platform/") != std::string::npos ||
			head.find("cf-error-details") != std::string::npos || head.find("_cf_chl_opt") != std::string::npos;
	return page || ((status == 403 || status == 429 || status == 503) && head.find("cloudflare") != std::string::npos);
}

/// A file name for a game's downloaded codes: "GameHacking - <title>.cht", the title's characters
/// kept where a file name can have them.
inline std::string fileName(std::string_view title)
{
	std::string safe;
	for (char c : title)
		safe += (detail::alnum(c) || c == ' ' || c == '-' || c == '_' || c == '(' || c == ')') ? c : '_';
	safe = detail::trim(safe);
	if (safe.size() > 60)
		safe.resize(60);
	if (safe.empty())
		safe = "game";
	return "GameHacking - " + safe + ".cht";
}
} // namespace ps5::gamehacking
