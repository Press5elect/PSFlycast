/*
	PSFlyCast - a Big Picture style, controller-only interface.

	Copyright 2026 Press5elect and the PSFlyCast contributors
	SPDX-License-Identifier: GPL-2.0-or-later

	Replaces Flycast's desktop screens on the console: the game library, the
	loading screen, the in-game quick menu, settings and disc selection. Everything is drawn for a
	TV at any resolution (one unit is 1/1080 of the screen height) and driven
	by the DualSense directly, not through the emulated controller.
*/
#pragma once
#include <string>

struct ImGuiIO;
namespace pui::osd { struct Frame; }
class GameScanner;
class Boxart;

namespace bigpicture
{

void library(bool selectDisk);	// GuiState::Main, GuiState::SelectDisk
// The library shows the start-up animation once, the first time it is on;
// this has it shown again.
void showSplash();
void quickMenu();				// GuiState::Commands
// Once a frame: back to the library when the game went back to the console's
// menu (the built-in BIOS has none to show).
void returnedToMenuCheck();
void settings();				// GuiState::Settings
// GuiState::Loading: the game, what the loader is doing (`label`, or for a
// network game what its share is doing) and how far it is, 0..1. True when the
// user asks to cancel; `cancelling` is true from then until the loader stops.
bool loading(const char *label, float progress, bool cancelling);
// GuiState::NetworkStart: the loaded game waits for the other player (netplay)
// or the other cabinets. `status` is the network code's last message. Returns
// 1 when the user cancels, 2 when they ask to start with who is there
// (canStartNow), else 0.
int networkStart(const std::string& status, bool canStartNow);
// The load was cancelled by the user; it ended (the game runs, or it failed,
// or the cancel is done); it failed: the message to show for `why`.
void loadCancelled();
void loadEnded();
std::string loadFailed(const char *why);
// What is drawn over a running game: the messages and achievements `frame` has, and the frame rate
// (`fps`: the presents a second, until the game's speed is known; under 0: not shown) and the
// speedrun timer, which this adds.
void osd(pui::osd::Frame& frame, float fps);
// Dark, rounded ImGui style for Flycast's own dialogs (errors, loading).
void applyTheme();
// Gives ImGui's keyboard-less navigation the DualSense, for those dialogs.
void feedNav(ImGuiIO& io);
// Called when a game starts, to keep the recently played list and to count
// the time it is played to it.
void gameStarted(const std::string& path);
// Reads what a new install has for each setting (once, at start, before any game), for the
// Settings' "changed from default".
void captureSettingDefaults();
// Pinned rows of the Settings that were renamed since.
void renamePins();

// Provided by core/ui/gui.cpp.
GameScanner& scanner();
Boxart& boxart();
void saveState();

}
