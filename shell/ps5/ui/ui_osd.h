/*
	PSFlyCast - what is drawn over a running game: the frame rate and speed, messages,
	RetroAchievements (unlocked, progress, challenges, leaderboards) and the speedrun timer.

	Drawn with the interface's kit (ui.h), so it grows with the screen's height and with Settings >
	Interface > UI Scaling. As ui.h, nothing here touches Flycast or the console:
	shell/ps5/tests/ui draws it on a PC.

	Copyright 2026 Press5elect and the PSFlyCast contributors
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once
#include "ui/ui.h"

namespace pui::osd
{
// The frame rate line, at the bottom left.
struct Stats
{
	bool on = false;			// "Show frame rate"
	bool counted = false;		// speed, shown and made are known (a second was counted)
	double speed = 0;			// percent of the console's own
	int game = -1;				// pictures a second the game drew
	int shown = 0, made = 0;	// and those shown, and of them made by frame generation
	bool fast = false;			// fast forward
	int cpu = -1, gpu = -1;		// percent; -1: not known
};

// A message, over the frame rate line.
struct Note
{
	ImTextureID image = ImTextureID();
	std::string heading;		// small, over the title
	std::string title, text, extra;
	bool special = false;		// a game completed: lit
	float in = 1;				// 0..1, as it comes in
	float alpha = 1;			// 1..0, as it goes
};

// The speedrun timer, at the top right.
struct Timer
{
	bool on = false;
	std::string time, line;
	int tone = 0;				// 1 ahead, -1 behind
};

struct Frame
{
	Stats stats;
	std::vector<Note> notes;				// the first is the lowest
	std::vector<ImTextureID> challenges;	// the badges of the challenges that are on
	std::vector<std::string> trackers;		// leaderboards' values
	std::string progress;					// "12/50", with its badge
	ImTextureID progressImage = ImTextureID();
	Timer timer;
	ImU32 good = IM_COL32(92, 200, 120, 255), bad = IM_COL32(255, 96, 88, 255);
	int shiftX = 0, shiftY = 0;				// OLED care, in pixels

	bool empty() const {
		return !stats.on && !stats.fast && notes.empty() && challenges.empty() && trackers.empty() && progress.empty() && !timer.on;
	}
};

void draw(Host& host, const Frame& frame, ImDrawList *target = nullptr);
}
