#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 GR2port Android contributors
# SPDX-License-Identifier: GPL-2.0-or-later

import argparse
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import uuid

from thor_benchmark import PACKAGE, open_story_title, renderer_samples, shell_output, stage_worksite


CONFIG = "files/GR2port/config.json"
BACKUP = CONFIG + ".thor-profile-backup"
PROFILE = CONFIG + ".thor-profile-new"
PASS_REPORT = re.compile(r"GR2port passes: (\d+) frames, ms mean/shortest/longest: (.+)")
PASS_ENTRY = re.compile(r"(.+) (\d+\.\d+)/(\d+\.\d+)/(\d+\.\d+)")


def app_command(adb, command):
    return shell_output(adb, f"run-as {PACKAGE} sh -c '{command}'")


def app_bytes(adb, path):
    return subprocess.check_output([*adb, "exec-out", "run-as", PACKAGE, "cat", path], timeout=15)


def restore_config(adb):
    shell_output(adb, "am", "force-stop", PACKAGE)
    original = app_bytes(adb, BACKUP)
    app_command(adb, f"cp {BACKUP} {PROFILE} && mv {PROFILE} {CONFIG}")
    if app_bytes(adb, CONFIG) != original:
        raise ValueError("restored config differs from backup; backup retained")
    app_command(adb, f"rm {BACKUP}")


def enable_profile(adb, original):
    settings = json.loads(original)
    if settings["GR2port"]["pass_times"] is not False:
        raise ValueError("expected GR2port.pass_times=false before profiling")
    settings["GR2port"]["pass_times"] = True
    modified = (json.dumps(settings, indent=2) + "\n").encode("utf-8")
    transfer = f"/data/local/tmp/gr2-profile-{uuid.uuid4().hex}.json"
    try:
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "config.json"
            path.write_bytes(modified)
            subprocess.run([*adb, "push", str(path), transfer], check=True, timeout=30)
        app_command(adb, f"cp {transfer} {PROFILE} && mv {PROFILE} {CONFIG}")
        if json.loads(app_bytes(adb, CONFIG)) != settings:
            raise ValueError("profile config differs from requested settings")
    finally:
        shell_output(adb, "rm", "-f", transfer)


def read_passes(log):
    reports = []
    matches = list(PASS_REPORT.finditer(log))
    for index, match in enumerate(matches):
        frames, entries = match.groups()
        passes = {}
        for entry in entries.split(", "):
            parsed = PASS_ENTRY.fullmatch(entry)
            if parsed is None:
                raise ValueError(f"invalid pass timestamp entry: {entry}")
            name, mean, shortest, longest = parsed.groups()
            passes[name] = {"mean_ms": float(mean), "shortest_ms": float(shortest),
                            "longest_ms": float(longest)}
        if "total" not in passes:
            raise ValueError("pass report has no total")
        end = matches[index + 1].start() if index + 1 < len(matches) else len(log)
        samples = list(renderer_samples(log[match.end():end], gameplay_only=False))
        report = {"frames": int(frames), "passes": passes}
        if samples:
            report["renderer"] = samples[0]
        reports.append(report)
    if not reports:
        raise ValueError("no GPU pass timestamp reports found")
    return reports


def measure(adb, output, verify=False, probe_route=False):
    stage_worksite(adb)
    open_story_title(adb, probe_route=probe_route)
    script = Path(__file__).with_name("thor_benchmark.py")
    manifest = script.parent.parent / "benchmarks" / "thor-episode-00-continue.json"
    report = output / "benchmark.json"
    evidence = output / "evidence"
    command = [
        sys.executable, str(script), str(manifest), "--adb", adb[0], "--port", adb[2],
        "--serial", adb[4], "--output", str(report), "--evidence-dir", str(evidence),
    ]
    if verify:
        command.extend(["--steam-deck-16-9", "--require-precise-timing", "--min-fps", "30",
                        "--no-skips", "--max-present-p99-ms", "36", "--max-present-gap-ms", "50"])
    if probe_route:
        command.extend(["--probe-route", "--steam-deck-16-9"])
    profile = not verify and not probe_route
    result = subprocess.run(command, check=profile)
    if not profile:
        return result.returncode
    if json.loads(report.read_text(encoding="utf-8"))["settings"]["pass_times"] is not True:
        raise ValueError("benchmark did not report pass_times=true")
    log = (evidence / "episode-00-worksite.log").read_text(encoding="utf-8", errors="replace")
    (output / "pass-times.json").write_text(json.dumps(read_passes(log), indent=2) + "\n",
                                           encoding="utf-8")


def main():
    parser = argparse.ArgumentParser(
        description="Profile or verify the isolated Episode 00 worksite on the Thor")
    parser.add_argument("--serial", required=True)
    parser.add_argument("--adb", default="adb")
    parser.add_argument("--port", type=int, default=5037)
    parser.add_argument("--output-dir", type=Path)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--restore-config", action="store_true",
                      help="Restore the exact pre-profile configuration after an interrupted run")
    mode.add_argument("--verify", action="store_true",
                      help="Run the strict Steam Deck worksite gate without GPU pass timestamps")
    mode.add_argument("--probe-route", action="store_true",
                      help="Run a short Steam Deck worksite check without GPU pass timestamps")
    args = parser.parse_args()
    if not args.restore_config and args.output_dir is None:
        parser.error("--output-dir is required for a benchmark run")
    adb = [args.adb, "-P", str(args.port), "-s", args.serial]
    if shell_output(adb, "getprop", "ro.product.model").strip() != b"AYN Thor":
        parser.error("selected device is not an AYN Thor")
    if args.restore_config:
        restore_config(adb)
        return

    output = args.output_dir
    output.mkdir(parents=True, exist_ok=False)
    shell_output(adb, "am", "force-stop", PACKAGE)
    original = app_bytes(adb, CONFIG)
    if json.loads(original)["GR2port"]["pass_times"] is not False:
        raise ValueError("expected GR2port.pass_times=false before benchmarking")
    if args.verify or args.probe_route:
        shell_output(adb, "run-as", PACKAGE, "test", "!", "-e", BACKUP)
        return measure(adb, output, verify=args.verify, probe_route=args.probe_route)
    app_command(adb, f"test ! -e {BACKUP} && cp {CONFIG} {BACKUP}")
    if app_bytes(adb, BACKUP) != original:
        raise ValueError("configuration backup does not match the original")
    try:
        enable_profile(adb, original)
        measure(adb, output)
    finally:
        restore_config(adb)


if __name__ == "__main__":
    sys.exit(main())
