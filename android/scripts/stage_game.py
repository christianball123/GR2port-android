#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 GR2port Android contributors
# SPDX-License-Identifier: GPL-2.0-or-later

import argparse
from pathlib import Path
import re
import subprocess
import tarfile


PACKAGE = "org.gr2port.android"
DEVICE_FILES = f"/sdcard/Android/data/{PACKAGE}/files"
DEVICE_DATA = f"{DEVICE_FILES}/game"


def main():
    parser = argparse.ArgumentParser(description="Stage an extracted PS4 dump for the debug APK")
    parser.add_argument("--adb", default="adb")
    parser.add_argument("--serial", required=True)
    parser.add_argument("--adb-shell", action="store_true",
                        help="Use ADB shell when run-as cannot access app external storage")
    parser.add_argument("--resume", action="store_true",
                        help="Reuse existing verified dump folders or completed staging copies")
    parser.add_argument("--title-id", required=True)
    parser.add_argument("--base", required=True, type=Path)
    parser.add_argument("--update", required=True, type=Path)
    args = parser.parse_args()
    if not re.fullmatch(r"CUSA[0-9]{5}", args.title_id):
        parser.error("--title-id must be CUSA followed by five digits")
    for path in (args.base, args.update):
        if not (path / "sce_sys" / "param.sfo").is_file():
            parser.error(f"Missing extracted sce_sys/param.sfo in {path}")

    adb = [args.adb, "-s", args.serial]
    identity = [] if args.adb_shell else ["run-as", PACKAGE]
    shell = [*adb, "shell", "-T", *identity]

    def regular_entry(entry):
        if not (entry.isfile() or entry.isdir()):
            raise ValueError(f"Unexpected entry in game dump: {entry.name}")
        return entry

    def device_sizes(work):
        listing = subprocess.check_output([*shell, "find", work, "-type", "f", "-exec",
                                           "stat", "-c", "'%s %n'", "{}", "+"], text=True)
        sizes = {}
        for line in listing.splitlines():
            size, _, name = line.partition(" ")
            if name.startswith(work + "/"):
                sizes[name[len(work) + 1:]] = int(size)
        return sizes

    def promote(work, target, expected):
        if args.adb_shell:
            subprocess.run([*shell, "chmod", "-R", "g+rX", work], check=True)
        subprocess.run([*shell, "mv", "-nT", work, target], check=True)
        if subprocess.run([*shell, "test", "-e", work], check=False).returncode == 0:
            raise RuntimeError(f"Destination appeared during the transfer: {target}")
        if device_sizes(target) != expected:
            raise RuntimeError(f"Could not verify promoted destination: {target}")

    def stage(source, folder):
        target = f"{DEVICE_DATA}/{folder}"
        expected = {item.relative_to(source).as_posix(): item.stat().st_size
                    for item in source.rglob("*") if item.is_file()}
        have_target = subprocess.run([*shell, "test", "-e", target], check=False)
        if have_target.returncode == 0:
            if args.resume and device_sizes(target) == expected:
                print(f"Already staged {folder}", flush=True)
                return
            raise RuntimeError(f"Destination already exists: {target}")
        if args.resume:
            candidates = subprocess.check_output([
                *shell, "find", DEVICE_FILES, "-maxdepth", "1", "-type", "d",
                "-name", f"'.staging-{folder}-??????'"], text=True).splitlines()
            for work in sorted(candidates):
                if not re.fullmatch(re.escape(f"{DEVICE_FILES}/.staging-{folder}-") +
                                    r"[A-Za-z0-9]{6}", work):
                    continue
                if device_sizes(work) == expected:
                    promote(work, target, expected)
                    print(f"Recovered {folder} from {work}", flush=True)
                    return
                print(f"Incomplete staging copy left in {work}", flush=True)
        work = subprocess.check_output([*shell, "mktemp", "-d",
                                        f"{DEVICE_FILES}/.staging-{folder}-XXXXXX"], text=True).strip()
        print(f"Copying {folder} to the device", flush=True)
        if args.adb_shell:
            # The sync service reports completion after the device writes the files.
            for item in source.rglob("*"):
                if item.is_symlink() or not (item.is_file() or item.is_dir()):
                    raise ValueError(f"Unexpected entry in game dump: {item}")
            subprocess.run([*adb, "push", "-q", "-Z",
                            *(str(item) for item in sorted(source.iterdir())), work + "/"],
                           check=True)
        else:
            # ADB's shell mode on Windows truncates binary stdin at Ctrl+Z.
            with subprocess.Popen([*adb, "exec-in", *identity, "tar", "-xf", "-", "-C", work],
                                  stdin=subprocess.PIPE) as extract:
                with tarfile.open(fileobj=extract.stdin, mode="w|", format=tarfile.GNU_FORMAT) as archive:
                    for item in sorted(source.iterdir()):
                        archive.add(item, arcname=item.name, filter=regular_entry)
                extract.stdin.close()
                if extract.wait() != 0:
                    raise RuntimeError(f"Device could not extract {folder}")
        if device_sizes(work) != expected:
            raise RuntimeError(f"Incomplete device copy; inspect {work}")
        promote(work, target, expected)
        print(f"Staged {folder}", flush=True)

    stage(args.update, f"{args.title_id}-patch-1.11")
    stage(args.base, args.title_id)


if __name__ == "__main__":
    main()
