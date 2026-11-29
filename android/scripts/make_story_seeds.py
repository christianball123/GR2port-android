#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 GR2port Android contributors
# SPDX-License-Identifier: GPL-2.0-or-later

import argparse
from pathlib import Path
import re
import struct


EPISODES = range(28)
LOAD_STRING = re.compile(r'\bLOADK\s+\d+ -\d+\s*;\s*"([A-Za-z0-9_]+)"')


def read_mission_rows(listing):
    missions = {}
    for row in re.split(r"(?m)^.*\bSETLIST\b.*\n", listing):
        names = LOAD_STRING.findall(row)
        if len(names) < 3 or names[0] != "g_play":
            continue
        mission, background = names[1:3]
        if (match := re.fullmatch(r"ep(\d{2})_a", mission)) and background.startswith("bg_"):
            common = names[3] if len(names) == 4 else "None"
            if len(names) > 4 or (common != "None" and not common.startswith(mission[:4] + "_com_")):
                raise ValueError(f"unknown common sandbox layout for {mission}")
            episode = int(match[1])
            if episode in missions:
                raise ValueError(f"duplicate mission row for {mission}")
            missions[episode] = (mission, background, common)
    return missions


def read_save_fields(data):
    magic, version, size, count = struct.unpack_from("<4sIII", data)
    if magic != b"ggdL" or version != 20121225 or size != len(data) or count > 100_000:
        raise ValueError("expected a decrypted Gravity Rush 2 ggdL save")
    strings_start = 16 + count * 16
    if strings_start > size:
        raise ValueError("save record table is truncated")
    position = 16
    fields = {}

    def read(parent):
        nonlocal position
        if position >= strings_start:
            raise ValueError("save record table ended inside a group")
        entry = position
        position += 16
        name_offset, kind, value, _ = struct.unpack_from("<IIII", data, entry)
        if not strings_start <= name_offset < size:
            raise ValueError("save field name is outside the string table")
        name = data[name_offset:data.index(0, name_offset)].decode("utf-8")
        if kind == 8:
            for _ in range(value):
                read(name)
        elif parent == "EventManageFlags":
            if name in fields:
                raise ValueError(f"duplicate save field {name}")
            fields[name] = (entry, kind, value)

    while position < strings_start:
        read(None)
    return fields


def make_seed(original, fields, episode, mission_row, mission_type="g_play"):
    mission, background, common = mission_row
    changes = {
        "CurrentMissionName": mission,
        "CurrentBgSet": background,
        "CurrentCommonSb": common,
        "CurrentMissionType": mission_type,
        "CurrentEpisodeNum": float(episode),
        "EventCheckPoint": "locator2_pc_start_pos",
        "MissionReplay": f"ep{episode:02}",
    }
    data = bytearray(original)
    for field, value in changes.items():
        entry, kind, _ = fields[field]
        if isinstance(value, str) and kind & 15 == 11:
            encoded = value.encode("ascii") + b"\0"
            struct.pack_into("<II", data, entry + 4, (len(data) << 4) | 11, len(encoded))
            data.extend(encoded)
        elif isinstance(value, float) and kind == 9:
            struct.pack_into("<f", data, entry + 8, value)
        else:
            raise ValueError(f"unexpected type for {field}")
    struct.pack_into("<I", data, 8, len(data))
    return data


def main():
    parser = argparse.ArgumentParser(description="Create isolated chapter saves for GR2port benchmarks")
    parser.add_argument("--save", required=True, type=Path, help="Decrypted completed story save")
    parser.add_argument("--mission-table", required=True, type=Path,
                        help="Lua 5.2 luac -l listing of the v1.11 MissionTable.lua")
    parser.add_argument("--output", required=True, type=Path, help="Directory for generated save files")
    selection = parser.add_mutually_exclusive_group()
    selection.add_argument("--episode", type=int, choices=EPISODES, help="Generate only this episode")
    selection.add_argument("--credits-only", action="store_true", help="Generate only the credits seed")
    args = parser.parse_args()

    try:
        original = args.save.read_bytes()
        fields = read_save_fields(original)
        progress, kind, _ = fields["ClearEpisodeNum"]
        if kind != 9 or struct.unpack_from("<f", original, progress + 8)[0] != 28:
            raise ValueError("the source save must have a completed story (28 cleared episodes)")
        listing = args.mission_table.read_text(encoding="utf-8-sig")
        missions = read_mission_rows(listing)
        episodes = () if args.credits_only else EPISODES if args.episode is None else (args.episode,)
        output = {args.output / f"episode-{i:02}.bin": make_seed(original, fields, i, missions[i])
                  for i in episodes}
        if args.episode is None:
            credits_rows = [LOAD_STRING.findall(row) for row in re.split(r"(?m)^.*\bSETLIST\b.*\n", listing)]
            credits_rows = [row for row in credits_rows if row[:2] == ["staff", "ep27_00400s"]]
            if credits_rows != [["staff", "ep27_00400s", "bg_world_01"]]:
                raise ValueError("unexpected or missing Episode 27 staff credits mission row")
            output[args.output / "credits.bin"] = make_seed(
                original, fields, 27, ("ep27_00400s", "bg_world_01", "None"), mission_type="staff")
        if any(path.exists() for path in output):
            raise ValueError("an output save already exists; use a new output directory")
        args.output.mkdir(parents=True, exist_ok=True)
        for path, save in output.items():
            with path.open("xb") as file:
                file.write(save)
            print(path)
    except (KeyError, OSError, ValueError, struct.error, RecursionError) as error:
        parser.exit(1, f"story seeds: {error}\n")


if __name__ == "__main__":
    main()
