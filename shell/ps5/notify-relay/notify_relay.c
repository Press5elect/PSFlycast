/*
 * PSFlyCast - the notification relay: a tiny payload that posts one PS5 notification.
 * SPDX-FileCopyrightText: 2026 Press5elect
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Additional term (GPL-3.0 section 7(b)): keep the attribution "Crux2 by Press5elect".
 *
 * As Crux2 has it (Crux2 by Press5elect: ps5/elevation/notify-relay/notify_relay.c,
 * GPL-3.0-or-later), and PSSwanStation after it (ps5/notify-relay), from Porpoise
 * (tools/notify-relay/notify_relay.c, GPL-3.0-or-later), whose approach and findings (only
 * notifications kept in the list show, the 3 s wait, _exit) are PS5SX2's
 * (ps5/coreorbis/notify-relay/notify_relay.c, GPL-3.0-or-later).
 *
 * A title may be refused libSceNotification on recent firmware, so the trophy-style notifications
 * of RetroAchievements' unlocks go through the payload loader instead: PSFlyCast
 * (shell/ps5/ps5_notify.cpp) writes the notification's JSON over g_payload's marker in a copy of
 * this program (notify-relay.elf in the title folder, built by shell/ps5/build.sh) and sends it to
 * 127.0.0.1:9021, where the loader runs it as a process of its own. The loader hands the payload
 * that same connection as its stdin and stdout (shell/ps5/elevation/elevation.cpp relies on it),
 * so the relay says there how sceNotificationSend answered: "notify-relay: ok" or
 * "notify-relay: failed 0x<code>", one line.
 */

#include <stdbool.h>
#include <unistd.h>

int sceNotificationSend(int userId, bool isLogged, const char *payload);

/* Initialized, so the whole array is in the file: the room PSFlyCast fills (RelayRoom in
 * shell/ps5/ps5_notify.cpp). volatile: what the title wrote is read, not the marker seen here. */
__attribute__((used)) volatile char g_payload[16384] = "PSFLYCAST-NOTIFY-RELAY-JSON-V1";

int main(void)
{
    if (g_payload[0] != '{')
        return 1;
    /* 0xFE: the system user. Only a notification kept in the list shows. */
    const int rc = sceNotificationSend(0xFE, true, (const char *)g_payload);
    /* The answer, for the title, before the wait. */
    char line[40] = "notify-relay: ok\n";
    unsigned length = 17;
    if (rc != 0)
    {
        static const char failed[] = "notify-relay: failed 0x";
        static const char hex[] = "0123456789abcdef";
        length = sizeof(failed) - 1;
        for (unsigned i = 0; i < length; i++)
            line[i] = failed[i];
        for (int shift = 28; shift >= 0; shift -= 4)
            line[length++] = hex[((unsigned)rc >> shift) & 15];
        line[length++] = '\n';
    }
    const ssize_t written = write(STDOUT_FILENO, line, length);
    (void)written;    /* nobody to tell: the title counts the relay as sent */
    /* The library posts from a thread of its own: give it time, then end without unloading
     * anything under it. */
    sleep(3);
    _exit(rc == 0 ? 0 : 2);
}
