#!/bin/sh
# SPDX-FileCopyrightText: 2026 GR2port Android contributors
# SPDX-License-Identifier: GPL-2.0-or-later
#
# One-time setup (runs as root): installs the clock helper where only root can change it, and lets
# USER run just that helper through sudo without a password. ArmadaOS keeps /usr (and /usr/local)
# read-only, so the helper lives under /etc, which stays writable.
set -e
SRC="$1"; U="$2"
case "$U" in ''|*[!A-Za-z0-9._-]*) echo "bad user name" >&2; exit 1 ;; esac
DEST_DIR=/etc/gr2port
install -d -m 755 -o root -g root "$DEST_DIR"
install -m 755 -o root -g root "$SRC" "$DEST_DIR/gr2port-maxclock"
T=/etc/sudoers.d/.gr2port-maxclock.tmp
printf '%s ALL=(root) NOPASSWD: %s\n' "$U" "$DEST_DIR/gr2port-maxclock" > "$T"
chmod 440 "$T"
if visudo -cf "$T" >/dev/null; then mv "$T" /etc/sudoers.d/gr2port-maxclock; else rm -f "$T"; exit 1; fi
