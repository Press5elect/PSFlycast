/*
	PSFlyCast - what is drawn over a running game (ui_osd.h).

	Copyright 2026 Press5elect and the PSFlyCast contributors
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "ui/ui_osd.h"
#include "ui/IconsFontAwesome6.h"

#include <algorithm>
#include <cmath>

namespace pui::osd
{
namespace
{
constexpr float Margin = 32, Gap = 14, Round = 16;

// The screen's height in the kit's units.
float height() { return kit::width() * ImGui::GetIO().DisplaySize.y / ImGui::GetIO().DisplaySize.x; }

// A card for something over a game's picture: darker than the menus' cards, as anything may be
// behind it, and faded as a whole.
void card(float x, float y, float w, float h, float a, bool lit = false)
{
	const Palette& p = kit::palette();
	if (lit)
		kit::shadow(x, y, w, h, Round, kit::alpha(p.warm, 0.7f * a), 26);
	else
		kit::shadow(x, y + 5, w, h, Round, IM_COL32(0, 0, 0, (int)(80 * a)), 12);
	kit::fill(x, y, w, h, kit::alpha(p.text, 0.16f * a), Round);
	kit::fill(x + 1.5f, y + 1.5f, w - 3, h - 3, kit::alpha(p.card, a), Round - 1.5f);
}

void picture(ImTextureID id, float x, float y, float size, float a)
{
	const float s = ImGui::GetIO().DisplaySize.x / kit::width();
	kit::list()->AddImageRounded(id, ImVec2(x * s, y * s), ImVec2((x + size) * s, (y + size) * s), ImVec2(0, 0), ImVec2(1, 1),
			IM_COL32(255, 255, 255, (int)(255 * a)), 10 * s);
}

// The numbers stand in columns, so that the line does not move as they change.
float statsLine(const Stats& st, float bottom, const Frame& f)
{
	const Palette& p = kit::palette();
	constexpr float H = 62, Size = 35, Small = 25, Pad = 22, Between = 28;
	const float digits = kit::measure(true, Size, "00").x;
	struct Part { std::string value, name; ImU32 colour; float valueW, w; };
	std::vector<Part> parts;
	const auto add = [&](const std::string& value, const std::string& name, ImU32 colour, float least) {
		Part part{ value, name, colour, std::max(least, kit::measure(true, Size, value).x), 0 };
		part.w = part.valueW + (name.empty() ? 0 : 8 + kit::measure(false, Small, name).x);
		parts.push_back(part);
	};
	if (st.on)
	{
		if (st.counted)
		{
			const int percent = (int)std::lround(st.speed);
			add(std::to_string(percent) + "%", "", percent >= 95 ? f.good : percent >= 80 ? p.warm : f.bad,
					kit::measure(true, Size, "100%").x);
		}
		// What limits a slow game: near all of it is used.
		const auto load = [&](int percent, const char *name) {
			if (st.counted && percent >= 0)
				add(std::to_string(percent) + "%", name, percent >= 95 ? f.bad : percent >= 80 ? p.warm : p.text, kit::measure(true, Size, "00%").x);
		};
		load(st.cpu, "CPU");
		load(st.gpu, "GPU");
		if (st.game >= 0)
			add(std::to_string(st.game), st.counted ? "game" : "fps", p.text, digits);
		if (st.counted)
			add(std::to_string(st.shown), "shown", p.text, digits);
		if (st.counted && st.made > 0)
			add(std::to_string(st.made), "made", p.text, digits);
	}
	if (st.fast)
		add(ICON_FA_FORWARD, "", p.warm, 0);
	if (parts.empty())
		return bottom;
	float w = Pad * 2 + Between * (float)(parts.size() - 1);
	for (const Part& part : parts)
		w += part.w;
	const float y = bottom - H;
	card(Margin, y, w, H, 0.82f);
	float x = Margin + Pad;
	const float valueY = y + (H - kit::measure(true, Size, "0").y) / 2;
	const float nameY = valueY + (kit::measure(true, Size, "0").y - kit::measure(false, Small, "0").y) * 0.78f;
	for (size_t i = 0; i < parts.size(); i++)
	{
		const Part& part = parts[i];
		if (i > 0)
			kit::fill(x - Between / 2 - 1, y + 14, 2, H - 28, kit::alpha(p.text, 0.18f));
		kit::text(true, Size, x + part.valueW - kit::measure(true, Size, part.value).x, valueY, part.colour, part.value);
		if (!part.name.empty())
			kit::text(false, Small, x + part.valueW + 8, nameY, p.sub, part.name);
		x += part.w + Between;
	}
	return y - Gap;
}

float note(const Note& n, float bottom)
{
	const Palette& p = kit::palette();
	constexpr float Title = 33, Text = 27, Pad = 22, Image = 108;
	const bool image = n.image != ImTextureID();
	const float imageW = image ? Image + 20 : 0;
	// A long text (an error's) gets a wider card, so that it stays on the screen.
	float wrap = std::min(860.f, kit::width() - Margin * 2) - Pad * 2 - imageW;
	const float wide = std::min(1700.f, kit::width() - Margin * 2) - Pad * 2 - imageW;
	if (kit::measure(false, Text, n.text, wrap).y > 300)
		wrap = wide;
	const auto size = [&](bool bold, float s, const std::string& t) { return t.empty() ? ImVec2(0, 0) : kit::measure(bold, s, t, wrap); };
	const ImVec2 title = size(true, Title, n.title), text = size(false, Text, n.text), extra = size(false, Text, n.extra);
	constexpr float Heading = 30, Head = 22;
	const float headingW = n.heading.empty() ? 0 : kit::measure(true, Head, n.heading).x;
	const float textH = (n.heading.empty() ? 0 : Heading) + title.y + (text.y > 0 ? 4 + text.y : 0) + (extra.y > 0 ? 4 + extra.y : 0);
	const float w = Pad * 2 + imageW + std::max({ title.x, text.x, extra.x, headingW });
	const float h = std::max(textH, image ? Image : 0.f) + Pad * 1.6f;
	const float a = n.alpha * std::clamp(n.in * 1.5f, 0.f, 1.f);
	const float x = Margin - (1 - n.in) * (w * 0.35f + Margin), y = bottom - h;
	card(x, y, w, h, 0.9f * a, n.special);
	if (image)
		picture(n.image, x + Pad, y + (h - Image) / 2, Image, a);
	else
		kit::fill(x + 7, y + 14, 4, h - 28, kit::alpha(p.accent, a), 2);
	const float tx = x + Pad + imageW;
	float ty = y + (h - textH) / 2;
	if (!n.heading.empty())
	{
		kit::text(true, Head, tx, ty, kit::alpha(p.warm, a), n.heading);
		ty += Heading;
	}
	if (title.y > 0)
	{
		kit::text(true, Title, tx, ty, kit::alpha(p.text, a), n.title, wrap);
		ty += title.y + 4;
	}
	if (text.y > 0)
	{
		kit::text(false, Text, tx, ty, kit::alpha(p.sub, a), n.text, wrap);
		ty += text.y + 4;
	}
	if (extra.y > 0)
		kit::text(false, Text, tx, ty, kit::alpha(p.warm, a), n.extra, wrap);
	// What is above it follows it out.
	return y - Gap + (1 - n.in) * (h + Gap);
}

// At the bottom right, upwards: challenges, leaderboards' values, an achievement's progress.
void trackers(const Frame& f, float bottom)
{
	const Palette& p = kit::palette();
	const float right = kit::width() - Margin;
	if (!f.challenges.empty())
	{
		constexpr float Image = 76, Pad = 10;
		// As many as fit half the width.
		const size_t n = std::min(f.challenges.size(), (size_t)std::max(1.f, (kit::width() / 2 - Pad) / (Image + Pad)));
		const float w = Pad + (Image + Pad) * (float)n, h = Image + Pad * 2;
		card(right - w, bottom - h, w, h, 0.82f);
		for (size_t i = 0; i < n; i++)
			picture(f.challenges[i], right - w + Pad + (Image + Pad) * (float)i, bottom - h + Pad, Image, 1);
		bottom -= h + Gap;
	}
	const auto value = [&](const char *icon, ImTextureID image, const std::string& s) {
		constexpr float Size = 36, Pad = 20;
		const bool pic = image != ImTextureID();
		const float h = pic ? 86.f : 64.f, lead = pic ? 66.f : kit::measure(true, 29, icon).x;
		const ImVec2 t = kit::measure(true, Size, s);
		const float w = Pad * 2 + lead + 14 + t.x, x = right - w, y = bottom - h;
		card(x, y, w, h, 0.82f);
		if (pic)
			picture(image, x + Pad - 4, y + 10, 66, 1);
		else
			kit::text(true, 29, x + Pad, y + (h - kit::measure(true, 29, icon).y) / 2, p.warm, icon);
		kit::text(true, Size, x + Pad + lead + 14, y + (h - t.y) / 2, p.text, s);
		bottom -= h + Gap;
	};
	for (const std::string& s : f.trackers)
		value(ICON_FA_STOPWATCH, ImTextureID(), s);
	if (!f.progress.empty())
		value(ICON_FA_TROPHY, f.progressImage, f.progress);
}

void timer(const Timer& t, const Frame& f)
{
	const Palette& p = kit::palette();
	const ImVec2 a = kit::measure(true, 40, t.time);
	const std::string line = kit::fit(false, 25, t.line, 620);
	const ImVec2 b = kit::measure(false, 25, line);
	const float w = std::max({ a.x, b.x, 190.f }) + 40, h = a.y + b.y + 20, x = kit::width() - Margin - w;
	card(x, Margin, w, h, 0.82f);
	kit::text(true, 40, x + w - 20 - a.x, Margin + 8, p.text, t.time);
	kit::text(false, 25, x + w - 20 - b.x, Margin + 10 + a.y, t.tone > 0 ? f.good : t.tone < 0 ? f.bad : p.sub, line);
}
}

void draw(Host& host, const Frame& frame, ImDrawList *target)
{
	if (frame.empty())
		return;
	kit::begin(host, target);
	ImDrawList *dl = kit::list();
	const int from = dl->VtxBuffer.Size;
	const float bottom = height() - Margin;
	float y = statsLine(frame.stats, bottom, frame);
	for (const Note& n : frame.notes)
		y = note(n, y);
	trackers(frame, bottom);
	if (frame.timer.on)
		timer(frame.timer, frame);
	if (frame.shiftX != 0 || frame.shiftY != 0)
		for (int i = from; i < dl->VtxBuffer.Size; i++)
		{
			dl->VtxBuffer[i].pos.x += (float)frame.shiftX;
			dl->VtxBuffer[i].pos.y += (float)frame.shiftY;
		}
}
}
