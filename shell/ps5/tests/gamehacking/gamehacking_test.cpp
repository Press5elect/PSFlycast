// PSFlyCast - tests of ps5_gamehacking_logic.h (cheats from GameHacking.org): the list's links, a
// game page's codes and groups, a game found by its name, the requests, Cloudflare's pages told apart.
// SPDX-FileCopyrightText: 2026 Press5elect
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The pages here are made up in the shapes the site's have (a checkbox named codID[] in a label,
// the device in a column, the code in a <pre>; a group's heading calling fillGroup); no page of
// the site is copied, and no game is named.

#include "ps5_gamehacking_logic.h"
#include "ps5_cheat_rows.h"

#include <algorithm>
#include <cstdio>
#include <map>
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
	// "Ja" in a list of languages is Japanese, not Japan: a USA disc's page is not a Japanese one.
	const std::vector<std::string> langs = tags("A Game (USA) (En,Ja,Fr)");
	CHECK(std::find(langs.begin(), langs.end(), "japan") == langs.end());
	Says says;
	readTitle("A Game (USA) (En,Ja,Fr)", says);
	CHECK(says.regions == std::vector<std::string>{ "usa" });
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

// Which page is the disc's: what its header says against what the site writes of a page.
static void identity()
{
	const Disc d = discOf("T-1234N   ", "V1.010", "19991005", "U       ");
	CHECK(d.product == "T1234N" && d.version == "1.010" && d.year == "1999");
	CHECK(d.regions.size() == 1 && d.regions[0] == "usa");
	const Disc all = discOf("MK-51000", "V1.000", "19990909", "JUE     ");
	CHECK(all.regions.size() == 3);
	const Disc none = discOf("", "", "", "");
	CHECK(none.product.empty() && none.version.empty() && none.regions.empty());

	Says tosec;
	readTitle("Big Race v1.010 (1999)(Maker)(NTSC)(US)[!][1S T-1234N]", tosec);
	CHECK(tosec.versions.size() == 1 && tosec.versions[0] == "1.010");
	CHECK(tosec.years.size() == 1 && tosec.years[0] == "1999");
	CHECK(tosec.regions.size() == 1 && tosec.regions[0] == "usa");
	CHECK(tosec.products.size() == 1 && tosec.products[0] == "T1234N");
	Says redump;
	readTitle("Big Race (Europe) (En,Fr,De)", redump);
	CHECK(redump.versions.empty() && redump.products.empty() && redump.regions.size() == 1 && redump.regions[0] == "europe");
	Says pal;
	readTitle("Big Race v1.001 (1999)(Maker)(PAL)(M5)[!]", pal);
	CHECK(pal.regions.size() == 1 && pal.regions[0] == "europe" && pal.products.empty());	// "M5" is not a product

	// A game page's file names, in the shape of the site's export form.
	const std::string page =
			"<select id=\"filename\" class=\"form-control chosen-select\" name=\"filename\">"
			" <option value=\"Big Race (USA)\" selected=\"selected\">Big Race (USA)</option>"
			" <option value=\"Big Race (USA)\">Big Race (USA)</option> <option value=\"\"></option>"
			" <option value=\"Big Race v1.010 (1999)(Maker)(NTSC)(US)[!][1S T-1234N]\">x</option>"
			"</select><select id=\"other\"><option value=\"not this\"></option></select>";
	const std::vector<std::string> files = pageFiles(page);
	CHECK(files.size() == 2 && files[0] == "Big Race (USA)" && files[1].find("T-1234N") != std::string::npos);
	CHECK(pageFiles("<p>no form</p>").empty());

	// The page of the disc's own version, region and product number fits; another version or a
	// region the disc is not for tells it apart.
	Says onPage;
	readTitle("Big Race (USA)", onPage);
	for (const std::string& f : files)
		readTitle(f, onPage);
	Fit f = fit(d, onPage);
	CHECK(!f.other && f.score == 8 + 4 + 2 + 1);
	CHECK(fit(d, pal).other);								// version 1.001 for a 1.010 disc
	Says europe;
	readTitle("Big Race (Europe)", europe);
	CHECK(fit(d, europe).other);							// a USA disc
	CHECK(!fit(all, europe).other && fit(all, europe).score == 0);	// a disc for every region: no say
	Says nothingSaid;
	readTitle("Big Race", nothingSaid);
	CHECK(!fit(d, nothingSaid).other && fit(d, nothingSaid).score == 0);
	CHECK(!fit(none, pal).other);							// a header that says nothing tells nothing apart

	// Deciding: the only one that fits; the one that fits better; two as good, or only others:
	// the player chooses.
	auto cand = [&](const char *title, const Disc& disc) {
		Candidate c;
		c.link.title = title;
		readTitle(title, c.says);
		c.fit = fit(disc, c.says);
		return c;
	};
	Decision one = decide({ cand("Big Race v1.001 (1999)(Maker)(PAL)[!]", d), cand("Big Race (USA)", d) });
	CHECK(one.take == 1 && !one.choose);
	Decision better = decide({ cand("Big Race (USA)", d), cand("Big Race v1.010 (1999)(Maker)(NTSC)(US)[!]", d) });
	CHECK(better.take == 1);
	Decision two = decide({ cand("Big Race (USA)", d), cand("Big Race (USA) (RE)", d) });
	CHECK(two.take < 0 && two.choose && !two.onlyOthers);
	Decision others = decide({ cand("Big Race (Europe)", d), cand("Big Race (Japan)", d) });
	CHECK(others.take < 0 && others.choose && others.onlyOthers);
	Decision titleOnly = decide({ cand("Big Race", none) });
	CHECK(titleOnly.take == 0);
	CHECK(decide({}).take < 0 && !decide({}).choose);
}

// The files: the check of a cheat file before it replaces one, what is remembered, and the name a
// new file gets beside one someone changed.
static void files()
{
	const std::string flycast =
			"cheat0_address = 1234\ncheat0_cheat_type = 1\ncheat0_desc = Infinite Lives\ncheat0_value = 3\n"
			"cheat1_address = 1240\ncheat1_desc = Two\ncheats = 2\n";
	CHECK(chtCount(flycast) == 2);
	// A code named with a '<' of its own (its page wrote "&lt;") is still a cheat file.
	CHECK(chtCount("cheat0_address = 1\ncheat0_desc = Hold L <Moon Jump>\ncheats = 1\n") == 1);
	CHECK(chtCount("\n  <!DOCTYPE html><html></html>") == -1);
	CHECK(chtCount("cheats = \"1\"\ncheat0_desc = \"A\"\ncheat0_address = \"4194304\"\n") == 1);
	CHECK(chtCount(flycast.substr(0, 60) + "\ncheats = 2\n") == -1);	// cut short: a cheat missing
	CHECK(chtCount("<html><title>Error</title></html>") == -1);			// a page, not a cheat file
	CHECK(chtCount("") == -1);
	CHECK(chtCount("cheats = x\n") == -1);

	CHECK(fingerprint("abc") == fingerprint("abc"));
	CHECK(fingerprint("abc") != fingerprint("abd"));
	CHECK(fingerprint("").size() == 16);

	const Remembered r{ "51000", "Big Race (USA)", "GameHacking - Big Race (USA).cht" };
	Remembered back;
	CHECK(parseRemembered(rememberedText(r), back) && back.page == r.page && back.title == r.title && back.file == r.file);
	CHECK(!parseRemembered("x1\nT\nA.cht\n", back));					// not a page id
	CHECK(!parseRemembered("1\nT\n../A.cht\n", back));				// not a file of the folder
	CHECK(!parseRemembered("1\nT\n", back));
	CHECK(!parseRemembered("1\nT\nA.txt\n", back));

	const std::string ours = "cheats = 1\ncheat0_desc = A\ncheat0_address = 1\n";
	std::map<std::string, std::string> folder, made;
	auto there = [&folder](const std::string& n, std::string& t) {
		auto i = folder.find(n);
		return i != folder.end() ? (t = i->second, true) : false;
	};
	auto record = [&made](const std::string& n, std::string& t) {
		auto i = made.find(n);
		return i != made.end() ? (t = i->second, true) : false;
	};
	const std::string name = "GameHacking - Big Race (USA).cht";
	std::string kept;
	CHECK(placeFor(name, there, record, &kept) == name && kept.empty());	// nothing there
	folder[name] = ours;
	made[name] = fingerprint(ours) + "\n";
	CHECK(placeFor(name, there, record, &kept) == name && kept.empty());	// ours, unchanged: replaced
	folder[name] = ours + "cheat1_desc = mine\n";							// changed by its player
	CHECK(placeFor(name, there, record, &kept) == "GameHacking - Big Race (USA) (2).cht" && kept == name);
	kept.clear();
	made.erase(name);														// one of that name, not made here
	folder[name] = ours;
	CHECK(placeFor(name, there, record, &kept) == "GameHacking - Big Race (USA) (2).cht" && kept == name);
	kept.clear();
	folder["GameHacking - Big Race (USA) (2).cht"] = ours;					// the second name ours
	made["GameHacking - Big Race (USA) (2).cht"] = fingerprint(ours);
	CHECK(placeFor(name, there, record, &kept) == "GameHacking - Big Race (USA) (2).cht");
	// Every name to "(99)" taken by files not made here: none is given, none replaced.
	made.clear();
	for (int n = 2; n < 100; n++)
		folder["GameHacking - Big Race (USA) (" + std::to_string(n) + ").cht"] = "mine";
	CHECK(placeFor(name, there, record, &kept).empty());
	made["GameHacking - Big Race (USA) (99).cht"] = fingerprint("mine");	// "(99)" ours: it is given
	CHECK(placeFor(name, there, record, &kept) == "GameHacking - Big Race (USA) (99).cht");

	const Disc d = discOf("T-1234N", "V1.010", "19991005", "U");
	CHECK(discKey(d, "Big Race (USA)") == "T1234N_1.010_big_race");
	CHECK(discKey(d, "Big Race (USA)") != discKey(discOf("T-1234N", "V1.001", "", "E"), "Big Race (Europe)"));
	CHECK(discKey(discOf("", "", "", ""), "../x/y").find('/') == std::string::npos);
}

// The Cheats page's rows: a code's parts as one row, names in order, numbers by their value.
static void cheatRows()
{
	using ps5::cheatrows::before;
	using ps5::cheatrows::rows;
	CHECK(ps5::cheatrows::base("Lots (cont'd)") == "Lots");
	CHECK(ps5::cheatrows::base("Lots") == "Lots");
	CHECK(before("Item 2", "Item 10") && !before("Item 10", "Item 2"));
	CHECK(before("item 2", "Item 3") && before("Item 02", "Item 3"));
	CHECK(before("Item", "Item 1") && !before("Item 1", "Item"));
	CHECK(!before("Same", "same") && !before("same", "Same"));
	// A code of three parts (a condition, a write, a group write's next value), one of one part,
	// two codes of the same name apart: four rows, in name order.
	const std::vector<std::string> names = { "Item 10", "Item 10", "Item 10 (cont'd)", "Health",
			"Item 2", "Health", "Ammo" };
	const auto r = rows(names);
	CHECK(r.size() == 5);
	if (r.size() == 5)
	{
		CHECK(r[0].label == "Ammo" && r[0].parts == std::vector<size_t>{ 6 });
		CHECK(r[1].label == "Health" && r[1].parts == std::vector<size_t>{ 3 });
		CHECK(r[2].label == "Health" && r[2].parts == std::vector<size_t>{ 5 });
		CHECK(r[3].label == "Item 2" && r[3].parts == std::vector<size_t>{ 4 });
		CHECK(r[4].label == "Item 10" && (r[4].parts == std::vector<size_t>{ 0, 1, 2 }));
	}
	// Every cheat is in exactly one row.
	std::vector<int> seen(names.size(), 0);
	for (const auto& row : r)
		for (size_t i : row.parts)
			seen[i]++;
	CHECK(std::all_of(seen.begin(), seen.end(), [](int n) { return n == 1; }));
	// A code typed in (ps5::cheatrows::normalCode).
	using ps5::cheatrows::normalCode;
	CHECK(normalCode("0c123456 00000063") == "0C123456 00000063");
	CHECK(normalCode("0C12345600000063") == "0C123456 00000063");
	CHECK(normalCode(" 0C123456-00000063\n02ABCDEF:0000FFFF ") == "0C123456 00000063 02ABCDEF 0000FFFF");
	CHECK(normalCode("0C123456\r\n\t00000063") == "0C123456 00000063");
	CHECK(normalCode("0C12 3456 0000 0063") == "0C123456 00000063");	// digits whole groups however spaced
	CHECK(normalCode("0C123456 000063").empty());				// not whole groups
	CHECK(normalCode("0C123456 0000006G").empty());				// not hexadecimal
	CHECK(normalCode("0x0C123456").empty());
	CHECK(normalCode("").empty());
	CHECK(normalCode("   ").empty());
	CHECK(normalCode("0C123456 ????????").empty());				// a value to fill in
	CHECK(normalCode("\xc3\xa9" "0C123456").empty());

	CHECK(rows({}).empty());
	CHECK(rows({ "" }).size() == 1);
}

int main()
{
	titles();
	names();
	lists();
	codesOnAPage();
	usableCodes();
	cloudflare();
	identity();
	files();
	cheatRows();
	std::printf("gamehacking: %d of %d checks passed\n", run - failed, run);
	return failed == 0 ? 0 : 1;
}
