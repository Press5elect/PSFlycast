// PSFlyCast - tests of ps5_gamehacking_logic.h (cheats from GameHacking.org): the list's links, a
// game page's codes and groups, a game found by its name, the requests, Cloudflare's pages told apart.
// SPDX-FileCopyrightText: 2026 Press5elect
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The pages here are made up in the shapes the site's have (a checkbox named codID[] in a label,
// the device in a column, the code in a <pre>; a group's heading calling fillGroup); no page of
// the site is copied, and no game is named.

#include "ps5_gamehacking_logic.h"

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

using namespace ps5::gamehacking;

static int run = 0, failed = 0;

#define CHECK(x) \
	do { \
		run++; \
		if (!(x)) { \
			failed++; \
			std::fprintf(stderr, "%s:%d: failed: %s\n", __FILE__, __LINE__, #x); \
		} \
	} while (0)

static void titles()
{
	CHECK(searchTitle("A Game (USA) [!]") == "A Game");
	CHECK(searchTitle("  Two   Words  ") == "Two Words");
	CHECK(searchTitle("(Only brackets)").empty());
	const std::vector<std::string> s = searches({ "A Game: The Sequel (Europe)", "a game: the sequel" });
	CHECK(s.size() == 2 && s[0] == "A Game: The Sequel" && s[1] == "A Game");
	const std::vector<std::string> dash = searches({ "Big Race - Second Lap" });
	CHECK(dash.size() == 2 && dash[1] == "Big Race");
	CHECK(searches({ "", "()" }).empty());
	CHECK(searchUrl("Race & Run: Up") == "https://gamehacking.org/system/dc/Race%20%26%20Run%3A%20Up");
	CHECK(gameUrl("42") == "https://gamehacking.org/game/42/?name=&format=ar");
	CHECK(groupForm("42", "7") ==
			"gamID=42&grpID=7&filter%5Bname%5D=&filter%5Bformat%5D=ar&filter%5Benc%5D=&filter%5Bhacker%5D=");
	CHECK(fileName("A Game (USA)") == "GameHacking - A Game (USA).cht");
	CHECK(fileName("What? / Why:") == "GameHacking - What_ _ Why_.cht");
	CHECK(fileName("").find("game") != std::string::npos);
}

static void names()
{
	CHECK(searchTitle("A Game v1.001 (1999)(Maker)(PAL)[!]") == "A Game");
	CHECK(searchTitle("Vee v2.0 Racer") == "Vee Racer");
	CHECK(searchTitle("Vee v2 Racer") == "Vee v2 Racer");
	CHECK(searchTitle("V8 Racer") == "V8 Racer");		// a word, not a version
	CHECK(nameKey("A Game: Second-Run (USA)") == "a game second run");
	CHECK(nameKey("A GAME - SECOND RUN") == "a game second run");
	CHECK(nameKey("Race & Run v1.000") == "race and run");
	CHECK(nameKey("(USA)").empty());
	const std::vector<std::string> t = tags("A Game (USA, Europe) [!]");
	CHECK(t.size() == 3 && t[0] == "usa" && t[1] == "europe" && t[2] == "!");
	const std::vector<std::string> tosec = tags("A Game v1.000 (1999)(Maker)(NTSC)(US)(PAL)(JP)");
	CHECK(std::find(tosec.begin(), tosec.end(), "usa") != tosec.end());
	CHECK(std::find(tosec.begin(), tosec.end(), "europe") != tosec.end());
	CHECK(std::find(tosec.begin(), tosec.end(), "japan") != tosec.end());
}

static void lists()
{
	const std::string html =
			"<tr><th><a href=\"https://gamehacking.org/game/52\">A Game (PAL)</a></th></tr>\n"
			"<li><a href=\"/game/43\">A Game (USA)</a></li>\n"
			"<a href=\"/game/43/\">again</a> <a href=\"/game/44x\">not a game link</a>"
			"<a href=\"/game/45?x=1\">more</a> <a href=\"/games/46\">another page</a>";
	const std::vector<Link> l = links(html);
	CHECK(l.size() == 3 && l[0].id == "52" && l[1].id == "43" && l[2].id == "45");
	CHECK(l.size() == 3 && l[0].title == "A Game (PAL)" && l[1].title == "A Game (USA)" && l[0].codes == -1);
	CHECK(links(html, 1).size() == 1);
	CHECK(links("").empty());

	// The Dreamcast list: a heading row for each game and version, its discs linked under it by
	// what tells them apart, the number of codes in the last cell.
	const std::string list =
			"<table><thead><tr><th>Version</th><th>Serial</th><th>Codes</th></tr></thead><tbody>"
			"<tr><th class=\"active\" colspan=\"8\">Big Race </th></tr>"
			"<tr><td><a href=\"https://gamehacking.org/game/10\">(USA)</a></td><td class=\"text-center\"></td>"
			"<td class=\"text-center\">2M</td><td class=\"text-center\">4</td></tr>"
			"<tr><th class=\"active\" colspan=\"8\">Big Race v1.001 </th></tr>"
			"<tr><td><a href=\"https://gamehacking.org/game/11\">(1999)(Maker)(PAL)(M5)[!]</a></td>"
			"<td class=\"text-center\">1133M</td><td class=\"text-center\">10</td></tr>"
			"<tr><td><a href=\"https://gamehacking.org/game/12\">(1999)(Maker)(NTSC)(US)[!]</a></td>"
			"<td class=\"text-center\">1133M</td><td class=\"text-center\">25</td></tr>"
			"<tr><th class=\"active\" colspan=\"8\">Big Race 2</th></tr>"
			"<tr><td><a href=\"https://gamehacking.org/game/13\">(USA)</a></td><td class=\"text-center\">40</td></tr>"
			"<tr><th class=\"active\" colspan=\"8\">Big Race - Night Edition</th></tr>"
			"<tr><td><a href=\"https://gamehacking.org/game/14\">Big Race - Night Edition</a></td>"
			"<td class=\"text-center\">7</td></tr>"
			"<tr><th class=\"active\" colspan=\"8\">Big Race Empty</th></tr>"
			"<tr><td><a href=\"https://gamehacking.org/game/15\">(Japan)</a></td><td class=\"text-center\">0</td></tr>"
			"</tbody></table>";
	const std::vector<Link> d = links(list);
	CHECK(d.size() == 6);
	if (d.size() == 6)
	{
		CHECK(d[0].title == "Big Race (USA)" && d[0].codes == 4);
		CHECK(d[1].title == "Big Race v1.001 (1999)(Maker)(PAL)(M5)[!]" && d[1].codes == 10);
		CHECK(d[2].codes == 25);
		CHECK(d[3].title == "Big Race 2 (USA)" && d[3].codes == 40);
		CHECK(d[4].title == "Big Race - Night Edition");		// the link names the game itself
		CHECK(d[5].codes == 0);
	}

	// Found by name: the game's own versions only, its region first, then the one with more codes.
	std::vector<std::string> p = pick(d, { "Big Race (USA)" });
	CHECK(p.size() == 3 && p[0] == "12" && p[1] == "10" && p[2] == "11");
	p = pick(d, { "Big Race v1.001 (1999)(Maker)(PAL)(M5)[!]" });
	CHECK(!p.empty() && p[0] == "11");
	p = pick(d, { "BIG RACE", "Big Race (Europe)" });		// the disc's title, the file's region
	CHECK(!p.empty() && p[0] == "11");
	p = pick(d, { "Big Race 2 (USA)" });
	CHECK(p.size() == 1 && p[0] == "13");
	p = pick(d, { "Big Race: Night Edition" });
	CHECK(p.size() == 1 && p[0] == "14");
	CHECK(pick(d, { "Big Race Empty (Japan)" }).empty());	// the list says it has no codes
	CHECK(pick(d, { "Big" }).empty());						// another game's codes are worse than none
	CHECK(pick(d, { "disc", "" }).empty());
}

static void codesOnAPage()
{
	const std::string page =
			"<title>GameHacking.org | A Game (USA)</title>"
			"<a onclick=\"fillGroup({ gamID: 42, grpID: 900, filter: { name: '', format: 'original' } })\">A group</a>"
			"<a onclick=\"fillGroup({ gamID: 42, grpID: 901, filter: {} })\">Another</a>"
			"<a onclick=\"fillGroup({ gamID: 42, grpID: 900 })\">The first again</a>"
			"<div class=\"codID col-sm-5\"><label for=\"code1\"> <input id=\"code1\" type=\"checkbox\" value=\"1001\" "
			"name=\"codID[]\" autocomplete=\"off\"> Infinite Lives &amp; More </label> <small>by <a href=\"x\">Someone</a></small>"
			"</div><div class=\"col-sm-3\"><small> Action Replay/Gameshark </small></div>"
			"<div class=\"col-sm-4\"><pre>3401263E 00000003</pre></div>"
			"<div class=\"codID\"><label><input type=\"checkbox\" value=\"1002\" name=\"codID[]\"> Two Lines </label>"
			"</div><div class=\"col-sm-3\"><small>Codebreaker/Xploder</small></div><pre>0C123456 00000001<br>"
			"0C123458 00000002</pre>"
			"<div class=\"codID\"><label><input type=\"checkbox\" value=\"1003\" name=\"codID[]\"> Pick A Value </label>"
			"</div><div class=\"col-sm-3\"><small>Action Replay/Gameshark</small></div><pre>0C123456 000000XX</pre>"
			"<input type=\"checkbox\" value=\"1001\" name=\"codID[]\">"
			"<input type=\"checkbox\" name=\"codID[]\">";
	const std::vector<Code> c = codes(page);
	CHECK(c.size() == 3);
	if (c.size() == 3)
	{
		CHECK(c[0].id == "1001" && c[0].name == "Infinite Lives & More" && c[0].device == "Action Replay/Gameshark");
		CHECK(c[0].code == "3401263E 00000003" && usable(c[0].code));
		CHECK(c[1].name == "Two Lines" && c[1].device == "Codebreaker/Xploder");
		CHECK(c[1].code == "0C123456 00000001\n0C123458 00000002" && usable(c[1].code));
		CHECK(c[2].name == "Pick A Value" && !usable(c[2].code));
	}
	const std::vector<std::string> g = groups(page);
	CHECK(g.size() == 2 && g[0] == "900" && g[1] == "901");
	CHECK(pageTitle(page) == "A Game (USA)");
	CHECK(codes("<p>no codes</p>").empty());
	CHECK(groups("<p>none</p>").empty());
}

static void usableCodes()
{
	CHECK(usable("3401263E 00000003"));
	CHECK(usable("3401263E00000003"));
	CHECK(!usable("3401263E"));				// half a code
	CHECK(!usable("3401263 E00000003"));
	CHECK(!usable("ZZZZZZZZ 00000000"));
	CHECK(!usable(""));
}

static void cloudflare()
{
	const std::string challenge = "<!DOCTYPE html><html><head><title>Just a moment...</title></head><body>"
			"<script src=\"/cdn-cgi/challenge-platform/h/b/orchestrate/chl_page/v1\"></script></body></html>";
	const std::string block = "<html><head><title>Attention Required! | Cloudflare</title></head>"
			"<body><div id=\"cf-error-details\"></div></body></html>";
	CHECK(isBlocked(403, challenge));
	CHECK(isBlocked(200, challenge));
	CHECK(isBlocked(403, block));
	CHECK(isBlocked(503, "<html>error from cloudflare</html>"));
	CHECK(!isBlocked(200, "<html><title>GameHacking.org | A Game</title></html>"));
	CHECK(!isBlocked(404, "<html>not found</html>"));
	CHECK(!isBlocked(403, "<html>forbidden</html>"));
}

int main()
{
	titles();
	names();
	lists();
	codesOnAPage();
	usableCodes();
	cloudflare();
	std::printf("gamehacking: %d of %d checks passed\n", run - failed, run);
	return failed == 0 ? 0 : 1;
}
