// SPDX-FileCopyrightText: 2026 Press5elect
// SPDX-License-Identifier: GPL-3.0-or-later
// PSFlyCast - the Cheats page's rows, made from the cheats Flycast has loaded.
//
// Flycast makes one code of several lines into several cheats with the same name (each write, each
// condition; a group write's later values named "<name> (cont'd)": CheatManager::addGameSharkCheat).
// Shown as they are, one code takes several rows that each turn only part of it on. Here the parts
// of one code (next to each other, the same name once " (cont'd)" is taken off) are one row, and the
// rows are put in name order, numbers by their value ("Item 2" before "Item 10"), so the codes for
// one thing come together. Nothing here changes the cheats or their order: a row knows its parts.
#pragma once

#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>
#include <vector>

namespace ps5::cheatrows
{

struct Row
{
	std::string label;			// the code's name
	std::vector<size_t> parts;	// the cheats (CheatManager's indices) that make it, in order
};

/// A cheat's name without the " (cont'd)" Flycast adds to a group write's later values.
inline std::string_view base(std::string_view name)
{
	static constexpr std::string_view more = " (cont'd)";
	while (name.size() >= more.size() && name.substr(name.size() - more.size()) == more)
		name.remove_suffix(more.size());
	return name;
}

/// Name order: letters without case, runs of digits by their value.
inline bool before(std::string_view a, std::string_view b)
{
	size_t i = 0, j = 0;
	while (i < a.size() && j < b.size())
	{
		const unsigned char x = (unsigned char)a[i], y = (unsigned char)b[j];
		if (std::isdigit(x) && std::isdigit(y))
		{
			size_t ie = i, je = j;
			while (ie < a.size() && std::isdigit((unsigned char)a[ie])) ie++;
			while (je < b.size() && std::isdigit((unsigned char)b[je])) je++;
			// Leading zeros do not count; then the longer number is the larger.
			size_t is = i, js = j;
			while (is + 1 < ie && a[is] == '0') is++;
			while (js + 1 < je && b[js] == '0') js++;
			const std::string_view na = a.substr(is, ie - is), nb = b.substr(js, je - js);
			if (na.size() != nb.size())
				return na.size() < nb.size();
			if (na != nb)
				return na < nb;
			i = ie;
			j = je;
			continue;
		}
		const int lx = std::tolower(x), ly = std::tolower(y);
		if (lx != ly)
			return lx < ly;
		i++;
		j++;
	}
	return a.size() - i < b.size() - j;
}

/// The rows for cheats with these names (in CheatManager's order).
inline std::vector<Row> rows(const std::vector<std::string>& names)
{
	std::vector<Row> out;
	for (size_t i = 0; i < names.size(); i++)
	{
		const std::string_view name = base(names[i]);
		if (!out.empty() && out.back().label == name && out.back().parts.back() == i - 1)
			out.back().parts.push_back(i);
		else
			out.push_back(Row{ std::string(name), { i } });
	}
	// Same names keep the file's order between them.
	std::stable_sort(out.begin(), out.end(), [](const Row& a, const Row& b) { return before(a.label, b.label); });
	return out;
}

/// An Action Replay / GameShark code as typed: its 8-digit groups of hexadecimal digits, one
/// space apart, whatever was between them (spaces, line breaks, dashes, colons; none at all);
/// empty when anything else is in it or the digits are not whole groups of 8.
inline std::string normalCode(const std::string& typed)
{
	std::string digits;
	for (const char ch : typed)
	{
		const unsigned char c = (unsigned char)ch;
		if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))
			digits += (char)(c >= 'a' ? c - 'a' + 'A' : c);
		else if (c != ' ' && c != '\t' && c != '\r' && c != '\n' && c != '-' && c != ':')
			return "";
	}
	if (digits.empty() || digits.size() % 8 != 0)
		return "";
	std::string out;
	for (size_t i = 0; i < digits.size(); i += 8)
		out += (i == 0 ? "" : " ") + digits.substr(i, 8);
	return out;
}

}	// namespace ps5::cheatrows
