/*
	PSFlyCast - RetroAchievements' unlocks as the console's own trophy notifications.

	Copyright 2026 Press5elect and the PSFlyCast contributors
	SPDX-License-Identifier: GPL-3.0-or-later
	Additional terms (GPL-3.0 section 7(b)): keep the attribution "Crux2 by Press5elect" (from
	Crux2's frontend/ps5_notify.{h,cpp}, as PSSwanStation 6016b73 carries it; Crux2's is from
	Porpoise, after PS5SX2's ProsperoNotify.cpp, all GPL-3.0-or-later).

	Callers only queue: a thread of its own sends, one at a time, spaced so the system shows each
	picture. A notification is posted through libSceNotification's sceNotificationSend, loaded
	while the title runs (never imported: a title that imports what the console does not give it
	does not start); when the title may not use it, a copy of the small relay payload
	(notify-relay.elf in the title folder, shell/ps5/notify-relay) carries it to the payload loader
	on 127.0.0.1:9021; without either, Flycast's own notice over the game is used, as before.
*/
#pragma once
#include "cfg/option.h"

#include <string>

namespace ps5
{
// Settings > Network > Achievements, "Use System Trophy Notifications": on, as in PSSwanStation.
extern config::Option<bool> TrophyNotifications;
}

namespace ps5::notify
{
enum class Sound
{
	Trophy,		// "psfx_trophy_toast"
	Platinum,	// "psfx_platinum_trophy_toast"
};

// RetroAchievements: true when the console's notification was queued, in place of Flycast's own
// notice; false when the setting is off or the console has shown it cannot take one (then the
// caller shows its own). Never waits: safe from the emulator's thread.
bool achievementUnlocked(const std::string& title, const std::string& sub, const std::string& badgeUrl);
bool gameCompleted(const std::string& title, const std::string& sub, const std::string& iconUrl, bool mastered);
// A game with achievements started: the first notification waits a moment (one in a game's first
// seconds loses its picture), and the way to the console is looked for now, on the sending thread.
void gameLoaded();

// -1: not known yet; 1: notifications reach the console; 0: they cannot (Flycast's own notices).
int state();

// For the PC tests: the notification's JSON, and the relay with it written into its room (empty
// when the relay has no room or the JSON does not fit).
std::string payload(const std::string& message, const std::string& sub, const std::string& icon, Sound sound,
		const char *created, const char *id);
std::string relayImage(const std::string& relay, const std::string& json);
}
