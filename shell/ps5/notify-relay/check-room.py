#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Press5elect
# SPDX-License-Identifier: GPL-3.0-or-later
"""PSFlyCast - checks that the built relay has its room for the notification's JSON: the marker
followed by the whole room, empty, as shell/ps5/ps5_notify.cpp looks for it (from Crux2's
build-notify-relay.sh, Crux2 by Press5elect).

  check-room.py notify-relay.elf
"""
import sys

MARKER = b"PSFLYCAST-NOTIFY-RELAY-JSON-V1"
ROOM = 16384

data = open(sys.argv[1], "rb").read()
at = data.find(MARKER)
if at < 0 or data[at + len(MARKER):at + ROOM] != bytes(ROOM - len(MARKER)):
    sys.exit("notify relay: the room for the notification is not in " + sys.argv[1])
print("notify relay: room for the notification found at %#x" % at)
