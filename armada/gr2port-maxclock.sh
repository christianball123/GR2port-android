#!/bin/sh
# SPDX-FileCopyrightText: 2026 GR2port Android contributors
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Runs as root. Holds the CPU and GPU at their maximum clocks while GR2port (PID $1) runs, then
# puts back the previous settings when it exits.
PID="$1"
[ "$PID" = "--check" ] && exit 0
case "$PID" in ''|*[!0-9]*) echo "usage: gr2port-maxclock PID" >&2; exit 1 ;; esac
mkdir -p /run/gr2port-maxclock && chmod 700 /run/gr2port-maxclock
STATE="/run/gr2port-maxclock/$PID"
: > "$STATE" || exit 1

save_set() { # file newvalue
	[ -w "$1" ] || return 0
	printf '%s\t%s\n' "$1" "$(cat "$1" 2>/dev/null)" >> "$STATE"
	echo "$2" > "$1" 2>/dev/null || :
}

# CPU: every core cluster -> performance governor, min freq = max freq
for p in /sys/devices/system/cpu/cpufreq/policy*; do
	[ -d "$p" ] || continue
	save_set "$p/scaling_governor" performance
	[ -r "$p/cpuinfo_max_freq" ] && save_set "$p/scaling_min_freq" "$(cat "$p/cpuinfo_max_freq")"
done

# GPU (Adreno through msm devfreq) -> performance, min freq = max freq
for g in /sys/class/devfreq/*gpu* /sys/class/devfreq/*kgsl*; do
	[ -d "$g" ] || continue
	save_set "$g/governor" performance
	[ -r "$g/max_freq" ] && save_set "$g/min_freq" "$(cat "$g/max_freq")"
done
# Older kgsl-style driver, if present
for k in /sys/class/kgsl/kgsl-3d0; do
	[ -d "$k" ] || continue
	save_set "$k/force_clk_on" 1
	save_set "$k/force_bus_on" 1
	save_set "$k/force_rail_on" 1
	save_set "$k/idle_timer" 10000000
done

# Wait for the game to close, then restore everything (in reverse order)
while kill -0 "$PID" 2>/dev/null; do sleep 3; done
tac "$STATE" 2>/dev/null | while IFS="$(printf '\t')" read -r f v; do
	[ -n "$f" ] && echo "$v" > "$f" 2>/dev/null || :
done
rm -f "$STATE"
