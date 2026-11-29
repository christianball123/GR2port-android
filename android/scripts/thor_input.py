#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 GR2port Android contributors
# SPDX-License-Identifier: GPL-2.0-or-later

import argparse
import re
import subprocess


BUTTONS = {
    "a": 304, "b": 305, "x": 307, "y": 308,
    "lb": 310, "rb": 311,
    "select": 314, "start": 315, "l3": 317, "r3": 318,
    "up": 544, "down": 545, "left": 546, "right": 547,
}
AXES = {
    "move-left": (0, -1), "move-right": (0, 1),
    "move-up": (1, -1), "move-down": (1, 1),
    "look-left": (2, -1), "look-right": (2, 1),
    "look-up": (5, -1), "look-down": (5, 1),
    "lt": (10, 1), "rt": (9, 1),
}


def main():
    parser = argparse.ArgumentParser(description="Send a gamepad input to GR2port on an AYN Thor")
    parser.add_argument("--adb", default="adb", help="Android Platform Tools adb executable")
    parser.add_argument("--port", type=int, default=5037, help="ADB server port")
    parser.add_argument("--serial", required=True)
    parser.add_argument("action", choices=[*BUTTONS, *AXES])
    parser.add_argument("--hold", type=float, default=0.2, help="Seconds to hold the input")
    args = parser.parse_args()
    try:
        send_input([args.adb, "-P", str(args.port), "-s", args.serial], args.action, args.hold)
    except ValueError as error:
        parser.error(str(error))


def send_input(adb, action, hold=0.2):
    if not 0.05 <= hold <= 10:
        raise ValueError("hold must be between 0.05 and 10 seconds")

    shell = [*adb, "shell", "-T"]
    model = subprocess.check_output([*shell, "getprop", "ro.product.model"], text=True)
    if model.strip() != "AYN Thor":
        raise ValueError("the selected device did not report the AYN Thor model")

    controllers = subprocess.check_output([*shell, "getevent", "-p"], text=True)
    devices = re.findall(
        r'^add device \d+: (/dev/input/event\d+)\s*\n\s*name:\s*"Xbox Wireless Controller"',
        controllers, re.MULTILINE,
    )
    if len(devices) != 1:
        raise ValueError("expected one Xbox Wireless Controller input device")
    device = devices[0]

    focus = subprocess.check_output([*shell, "dumpsys", "input"], text=True)
    display = re.search(r"(?m)^\s*FocusedDisplayId: (\d+)$", focus)
    windows = re.search(r"(?m)^\s*FocusedWindows:\s*\n((?:[ \t]+displayId=.*\n)*)", focus)
    if not display or not windows or not re.search(
        rf"(?m)^\s*displayId={display[1]}, name='[^'\n]* org\.gr2port\.android/", windows[1]
    ):
        raise ValueError("bring GR2port to the foreground on the Thor before sending input")
    if action in BUTTONS:
        event_type, code, value = 1, BUTTONS[action], 1
    else:
        code, direction = AXES[action]
        event_type, value = 3, direction * 32767

    sync = f"sendevent {device} 0 0 0"
    press = f"sendevent {device} {event_type} {code} {value} && {sync}"
    release = f"sendevent {device} {event_type} {code} 0 && {sync}"
    command = (f"trap '{release}; exit 1' HUP INT TERM; "
               f"{press} && sleep {hold:.3f}; result=$?; "
               f'{release} && exit "$result"')
    subprocess.run([*shell, command], check=True)


if __name__ == "__main__":
    main()
