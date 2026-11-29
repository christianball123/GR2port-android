#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 GR2port Android contributors
# SPDX-License-Identifier: GPL-2.0-or-later

import argparse
import hashlib
import json
import math
from pathlib import Path
import re
import struct
import subprocess
import time
import uuid

from make_story_seeds import read_save_fields
from thor_input import AXES, BUTTONS, send_input


PACKAGE = "org.gr2port.android"
LOG = "files/GR2port/log/log.txt"
SAVE_ROOT = "files/GR2port/savedata"
QUICK_MARKER = "files/GR2port/quick-benchmark"
QUICK_REPORT = "GR2port benchmark: 120-frame diagnostic windows"
TITLE_VIDEO = b"Opening mp4/hud/hud_title_menu.mp4"
RUN_METADATA = ("device", "android", "build", "apk_sha256", "renderer", "settings")
STEAM_DECK_16_9 = {
    "aspect": "16:9", "render_size": "720p", "width": 1280, "height": 720,
    "frame_rate": 30, "vsync": "off", "upscaler": "off", "pass_times": False,
    "shadow_quality": "low", "fog_quality": "low", "ambient_occlusion": "medium",
    "motion_blur": "off", "antialiasing": False, "bloom": True, "outlines": True,
    "decals": True, "glass_refraction": True, "fog_shadows": False,
    "half_resolution_particles": True, "anisotropic_filtering": 2,
    "smoke_and_dust": True, "distortion": True, "texture_streaming_mb": 4096,
    "near_environment_detail": 100, "far_environment_detail": 100,
    "character_detail": 100, "shadow_distance": 100,
}
REPORT = re.compile(
    r"GR2port renderer: (\d+\.\d+) game frames/s, (\d+) drawn in (\d+\.\d+) s, "
    r"(\d+) game frames skipped, (?:(\d+) failed presents, )?(?:(\d+) present intervals, )?"
    r"[^\r\n]*? (\d+\.\d+) ms on the GPU"
    r"|GR2port scene: per frame (\d+) draws(?:[^\r\n]*?, (\d+) indices)?"
    r"|GR2port pacing: presents median (\d+\.\d+) ms, 99% (\d+\.\d+), longest (\d+\.\d+)",
)


def shell_output(adb, *command):
    return subprocess.check_output([*adb, "shell", "-T", *command], timeout=15)


def installed_apk_sha256(adb):
    apk_path = shell_output(adb, "pm", "path", PACKAGE).decode().strip()
    if not re.fullmatch(r"package:/data/app/[-\w./~=]+\.apk", apk_path):
        raise ValueError("expected one installed GR2port APK")
    checksum = shell_output(adb, "sha256sum", apk_path.removeprefix("package:")).split()[0].decode("ascii")
    if not re.fullmatch(r"[0-9a-f]{64}", checksum):
        raise ValueError("invalid installed APK SHA-256")
    return checksum


def device_clocks(adb):
    paths = (
        "/sys/class/kgsl/kgsl-3d0/gpuclk",
        "/sys/class/kgsl/kgsl-3d0/max_gpuclk",
        "/sys/devices/system/cpu/cpufreq/policy7/scaling_cur_freq",
    )
    try:
        gpu, gpu_max, cpu = map(int, shell_output(adb, "cat", *paths).split())
    except (ValueError, subprocess.SubprocessError):
        return {}
    return {"gpu_hz": gpu, "gpu_max_hz": gpu_max, "prime_cpu_khz": cpu}


def stage_story_seed(adb, path, expected_mission=None):
    if shell_output(adb, "getprop", "ro.product.model").strip() != b"AYN Thor":
        raise ValueError("the selected device did not report the AYN Thor model")
    save = path.read_bytes()
    _, kind, size = read_save_fields(save)["CurrentMissionName"]
    start = kind >> 4
    expected_mission = expected_mission or f"ep{path.stem[-2:]}_a"
    if kind & 15 != 11 or save[start:start + size] != expected_mission.encode("ascii") + b"\0":
        raise ValueError(f"mission in {path} does not match {expected_mission}")
    slot = f"{SAVE_ROOT}/CUSA03694/data0001/data0001.bin"
    auto = f"{SAVE_ROOT}/CUSA03694/data0000/data0000.bin"
    for required in (f"{SAVE_ROOT}/.CUSA03694-before-apollo",
                     f"{SAVE_ROOT}/.apollo-completed-data0001.bin",
                     f"{SAVE_ROOT}/.apollo-auto-before-benchmark.bin", slot, auto):
        shell_output(adb, "run-as", PACKAGE, "test", "-e", required)
    shell_output(adb, "am", "force-stop", PACKAGE)
    transfer = f"/data/local/tmp/gr2-benchmark-{uuid.uuid4().hex}.bin"
    try:
        subprocess.run([*adb, "push", str(path), transfer], check=True, timeout=30)
        command = (f"cp {transfer} {slot}.benchmark && cp {slot}.benchmark {auto}.benchmark && "
                   f"mv {slot}.benchmark {slot} && mv {auto}.benchmark {auto}")
        shell_output(adb, f"run-as {PACKAGE} sh -c '{command}'")
    finally:
        shell_output(adb, "rm", "-f", transfer)
    checksums = shell_output(adb, "run-as", PACKAGE, "sha256sum", slot, auto).splitlines()
    expected = hashlib.sha256(save).hexdigest().encode("ascii")
    if len(checksums) != 2 or any(line.split()[0] != expected for line in checksums):
        raise ValueError(f"staged save differs from {path}")


def stage_worksite(adb):
    if shell_output(adb, "getprop", "ro.product.model").strip() != b"AYN Thor":
        raise ValueError("the selected device did not report the AYN Thor model")
    original = f"{SAVE_ROOT}/.CUSA03694-before-apollo/data0001/data0001.bin"
    auto = f"{SAVE_ROOT}/CUSA03694/data0000/data0000.bin"
    for required in (original, auto, f"{SAVE_ROOT}/.apollo-completed-data0001.bin",
                     f"{SAVE_ROOT}/.apollo-auto-before-benchmark.bin"):
        shell_output(adb, "run-as", PACKAGE, "test", "-f", required)
    shell_output(adb, "am", "force-stop", PACKAGE)
    expected = shell_output(adb, "run-as", PACKAGE, "sha256sum", original).split()[0]
    command = f"cp {original} {auto}.benchmark && mv {auto}.benchmark {auto}"
    shell_output(adb, f"run-as {PACKAGE} sh -c '{command}'")
    checksums = shell_output(adb, "run-as", PACKAGE, "sha256sum", original, auto).splitlines()
    if len(checksums) != 2 or any(line.split()[0] != expected for line in checksums):
        raise ValueError("worksite save copy does not match the original")


def open_story_title(adb, probe_route=False):
    if probe_route:
        shell_output(adb, "run-as", PACKAGE, "touch", QUICK_MARKER)
    try:
        shell_output(adb, "am", "start", "-W", "-n", f"{PACKAGE}/.GameActivity")
        deadline = time.monotonic() + 90
        while time.monotonic() < deadline:
            try:
                log = shell_output(adb, "run-as", PACKAGE, "cat", LOG)
            except subprocess.CalledProcessError:
                log = b""
            _, build_marker, startup = log.rpartition(b"GR2port build ")
            if build_marker and TITLE_VIDEO in startup:
                time.sleep(3)
                return
            time.sleep(1)
        raise ValueError("GR2port did not reach the title screen after staging a story save")
    finally:
        if probe_route:
            shell_output(adb, "run-as", PACKAGE, "rm", "-f", QUICK_MARKER)


def renderer_samples(log, gameplay_only=True, retain_incomplete=False):
    pending = None
    for guest_fps, drawn, seconds, skipped, failed_presents, intervals, gpu_ms, scene, indices, median, p99, longest in REPORT.findall(log):
        if drawn:
            if pending is not None and (retain_incomplete or "scene_draws" in pending):
                yield pending
            pending = {
                "guest_fps": float(guest_fps), "drawn": int(drawn), "seconds": float(seconds),
                "skipped": int(skipped), "gpu_ms": float(gpu_ms),
            }
            if failed_presents:
                pending["failed_presents"] = int(failed_presents)
                pending["seconds_precision"] = len(seconds.split(".")[1])
            if intervals:
                pending["present_intervals"] = int(intervals)
        elif pending is not None and scene:
            if int(scene) > 0 or not gameplay_only or retain_incomplete:
                pending["scene_draws"] = int(scene)
                if indices:
                    pending["scene_indices"] = int(indices)
            else:
                pending = None
        elif pending is not None and median:
            pending.update(present_median_ms=float(median), present_p99_ms=float(p99),
                           present_longest_ms=float(longest))
    if pending is not None and (retain_incomplete or "scene_draws" in pending):
        yield pending


def play(adb, steps):
    for step in steps:
        if "wait" in step:
            time.sleep(step["wait"])
        else:
            send_input(adb, step["action"], step.get("hold", 0.2))


def capture_evidence(adb, scenario, directory):
    directory.mkdir(parents=True, exist_ok=True)
    checkpoint = scenario["id"]
    evidence = {}

    def screenshot(label):
        path = directory / f"{checkpoint}-{label}.png"
        png = subprocess.check_output([*adb, "exec-out", "screencap", "-p"], timeout=15)
        if not png.startswith(b"\x89PNG\r\n\x1a\n"):
            raise ValueError(f"invalid screenshot for {checkpoint}")
        path.write_bytes(png)
        evidence[label] = str(path)

    log = directory / f"{checkpoint}.log"
    log.write_bytes(shell_output(adb, "run-as", PACKAGE, "cat", LOG))
    evidence["log"] = str(log)
    screenshot("gameplay" if scenario.get("workload", "gameplay") == "gameplay" else "presentation")
    if "seed_setup" in scenario and scenario.get("workload", "gameplay") == "gameplay":
        send_input(adb, "start")
        try:
            time.sleep(1)
            screenshot("mission")
        finally:
            send_input(adb, "start")
    return evidence


def collect(adb, scenario, pid, require_pacing=False, retain_incomplete=False, probe_route=False):
    def log_size():
        return int(shell_output(adb, "run-as", PACKAGE, "wc", "-c", LOG).split()[0])

    def log_since(offset):
        if shell_output(adb, "pidof", PACKAGE).strip() != pid:
            raise ValueError("GR2port restarted during the benchmark")
        return shell_output(adb, "run-as", PACKAGE, "tail", "-c", f"+{offset + 1}", LOG)

    setup_offset = log_size()
    play(adb, scenario.get("setup", []))
    time.sleep(scenario.get("warmup", 8))
    if marker := scenario.get("setup_log_marker"):
        if marker.encode() not in log_since(setup_offset):
            raise ValueError(f"setup did not reach {scenario['id']}: missing log marker {marker!r}")

    offset = log_size()
    deadline = time.monotonic() + (25 if probe_route else scenario.get("timeout", 180))
    count = 1 if probe_route else scenario.get("samples", 2)
    setup_only = probe_route and "seed_setup" in scenario
    boundary = -1
    route_marker = b"" if setup_only else scenario.get("route_log_marker", "").encode()
    while time.monotonic() < deadline:
        tail = log_since(offset)
        if boundary == -1:
            # Start controller input just after the first reporting window closes.
            boundary = tail.find(b"GR2port renderer:")
            if boundary != -1 and not setup_only:
                play(adb, scenario.get("route", []))
        else:
            window = tail[boundary + 1:tail.rfind(b"\n") + 1]
            samples = list(renderer_samples(
                window.decode("utf-8", errors="replace"),
                gameplay_only=scenario.get("workload", "gameplay") == "gameplay",
                retain_incomplete=retain_incomplete,
            ))
            # The final log block may still be getting written. Preserve earlier
            # samples with missing pacing data so the gate can reject them.
            if require_pacing and samples and "present_p99_ms" not in samples[-1]:
                samples.pop()
            if len(samples) >= count and route_marker in window:
                return samples
        time.sleep(0.5 if probe_route else 2)
    raise ValueError(f"timed out waiting for renderer samples or route marker in {scenario['id']}")


def seed_episode(scenario):
    if scenario["id"] == "credits" and "seed_setup" in scenario:
        if "seed_episode" in scenario or scenario.get("workload") != "presentation":
            raise ValueError("credits seed_setup requires the presentation workload without seed_episode")
        return None
    episode = scenario.get("seed_episode")
    if "seed_episode" not in scenario and "seed_setup" in scenario:
        match = re.fullmatch(r"episode-(\d{2})", scenario["id"])
        if match:
            episode = int(match[1])
    if "seed_setup" in scenario:
        if type(episode) is not int or not 0 <= episode < 28:
            raise ValueError("seed_setup requires a valid seed_episode or episode-NN scenario id")
    elif "seed_episode" in scenario:
        raise ValueError("seed_episode requires seed_setup")
    return episode


def read_manifest(path):
    manifest = json.loads(path.read_text(encoding="utf-8"))
    expected = manifest["expected_checkpoints"]
    scenarios = list(manifest.get("scenarios", []))
    for filename in manifest.get("scenario_files", []):
        included = json.loads((path.parent / filename).read_text(encoding="utf-8"))
        scenarios.extend(included["scenarios"])
    ids = [scenario["id"] for scenario in scenarios]
    if not expected or len(set(expected)) != len(expected):
        raise ValueError("expected_checkpoints must contain distinct checkpoint IDs")
    if not ids or len(set(ids)) != len(ids) or not set(ids) <= set(expected):
        raise ValueError("scenario IDs must be distinct and listed in expected_checkpoints")
    for scenario in scenarios:
        seed_episode(scenario)
        if scenario.get("workload", "gameplay") not in ("gameplay", "presentation"):
            raise ValueError("workload must be gameplay or presentation")
        if "worksite_save" in scenario and (scenario["worksite_save"] is not True
                                            or scenario["id"] != "episode-00-worksite"
                                            or "seed_setup" in scenario):
            raise ValueError("worksite_save is for the standalone Episode 00 worksite route")
        if type(scenario.get("samples", 2)) is not int or not 1 <= scenario.get("samples", 2) <= 60:
            raise ValueError("samples must be an integer from 1 to 60")
        if not 0 <= scenario.get("warmup", 8) <= 300 or not 1 <= scenario.get("timeout", 180) <= 3600:
            raise ValueError("warmup or timeout is out of range")
        for step in [*scenario.get("setup", []), *scenario.get("seed_setup", []),
                     *scenario.get("route", [])]:
            if "wait" in step:
                if set(step) != {"wait"} or not 0 <= step["wait"] <= 300:
                    raise ValueError("a wait step must contain only a duration from 0 to 300 seconds")
            elif (step.get("action") not in (*BUTTONS, *AXES)
                  or not 0.05 <= step.get("hold", 0.2) <= 10):
                raise ValueError("invalid controller action or hold duration")
    return expected, scenarios


def merge_reports(paths, expected):
    inputs = [json.loads(path.read_text(encoding="utf-8")) for path in paths]
    for path, run in zip(paths, inputs):
        if run.get("probe_route"):
            raise ValueError(f"route probes cannot be merged into the benchmark: {path}")
        if not isinstance(run.get("apk_sha256"), str) or not re.fullmatch(r"[0-9a-f]{64}", run["apk_sha256"]):
            raise ValueError(f"missing or invalid installed APK SHA-256 in {path}")
    metadata = {key: inputs[0][key] for key in RUN_METADATA}
    checkpoints = {}
    for path, run in zip(paths, inputs):
        if any(run.get(key) != value for key, value in metadata.items()):
            raise ValueError(f"incompatible device, installed APK, build, renderer or settings in {path}")
        for checkpoint in run["checkpoints"]:
            key = checkpoint["id"]
            if key not in expected:
                raise ValueError(f"unexpected checkpoint {key} in {path}")
            if key in checkpoints:
                raise ValueError(f"multiple results supplied for {key}; select one")
            if not checkpoint.get("samples"):
                raise ValueError(f"no samples for {key} in {path}")
            checkpoints[key] = checkpoint
    return {
        **metadata,
        "checkpoints": [checkpoints[key] for key in expected if key in checkpoints],
        "missing_checkpoints": [key for key in expected if key not in checkpoints],
    }


def steam_deck_errors(report):
    errors = []
    if report.get("device") != "AYN Thor":
        errors.append("Steam Deck acceptance requires an AYN Thor")
    settings = report["settings"]
    for key, expected in STEAM_DECK_16_9.items():
        actual = settings.get(key)
        if type(actual) is not type(expected) or actual != expected:
            errors.append(f"setting {key}: expected {expected!r}, got {actual!r}")
    return errors


def check_report(report, args, scenarios=None):
    errors = steam_deck_errors(report) if args.steam_deck_16_9 else []
    if args.require_complete and report["missing_checkpoints"]:
        errors.append("benchmark coverage is incomplete")
    scenario_map = {scenario["id"]: scenario for scenario in scenarios or []}
    for checkpoint in report["checkpoints"]:
        scenario = scenario_map.get(checkpoint["id"])
        workload = scenario.get("workload", "gameplay") if scenario is not None else "gameplay"
        if args.require_precise_timing:
            if scenarios is not None and scenario is None:
                errors.append(f"no defined route for {checkpoint['id']}")
            if checkpoint.get("workload", "gameplay") != workload:
                errors.append(f"unexpected workload for {checkpoint['id']}")
            if len(checkpoint["samples"]) < (scenario or {}).get("samples", 2):
                errors.append(f"insufficient measured windows for {checkpoint['id']}")
        for index, sample in enumerate(checkpoint["samples"], 1):
            label = f"{checkpoint['id']} window {index}"
            drawn, seconds, skipped = sample["drawn"], sample["seconds"], sample["skipped"]
            if (type(drawn) is not int or drawn <= 0 or not math.isfinite(seconds)
                    or seconds <= 0 or type(skipped) is not int or skipped < 0):
                errors.append(f"invalid renderer counts or duration at {label}")
                continue
            failed_presents = sample.get("failed_presents")
            if args.require_precise_timing and (sample.get("seconds_precision", 0) < 6
                                                or failed_presents is None):
                errors.append(f"missing precise timing or presentation result at {label}")
            if args.require_precise_timing and sample.get("present_intervals") != drawn:
                errors.append(f"missing complete present interval coverage at {label}")
            if args.require_precise_timing and drawn != 600:
                errors.append(f"expected 600 submitted frames at {label}, got {drawn}")
            if args.require_precise_timing:
                scene = sample.get("scene_draws")
                if type(scene) is not int or scene < 0:
                    errors.append(f"missing or invalid scene count at {label}")
                elif scene == 0 and workload == "gameplay":
                    errors.append(f"no scene draws in gameplay window at {label}")
            if failed_presents is not None:
                if type(failed_presents) is not int or not 0 <= failed_presents <= drawn:
                    errors.append(f"invalid failed presentation count at {label}")
                    continue
                if failed_presents and (args.no_skips or args.require_precise_timing):
                    errors.append(f"renderer failed {failed_presents} presentation calls at {label}")
            fps = (drawn - (failed_presents or 0)) / seconds
            if args.min_fps is not None and fps < args.min_fps:
                errors.append(f"below {args.min_fps:g} FPS at {label} ({fps:.6f} FPS)")
            if args.no_skips and skipped:
                errors.append(f"renderer skipped {skipped} frames at {label}")
            for key, limit in (("present_p99_ms", args.max_present_p99_ms),
                               ("present_longest_ms", args.max_present_gap_ms)):
                if limit is None and not args.require_precise_timing:
                    continue
                if key not in sample or not math.isfinite(sample[key]) or sample[key] <= 0:
                    errors.append(f"missing or invalid {key} at {label}")
                elif limit is not None and sample[key] > limit:
                    errors.append(f"{key} exceeds {limit:g} ms at {label} ({sample[key]:g} ms)")
    if errors:
        report["gate_failures"] = errors
        raise ValueError("\n".join(errors))


def write_report(path, report):
    temp = path.with_name(path.name + ".new")
    temp.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    temp.replace(path)


def scenario_sha256(scenario):
    data = json.dumps(scenario, sort_keys=True, separators=(",", ":")).encode("utf-8")
    return hashlib.sha256(data).hexdigest()


def main():
    parser = argparse.ArgumentParser(description="Measure gameplay FPS at GR2port checkpoints")
    parser.add_argument("manifest", type=Path)
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument("--serial", help="ADB serial for a live run")
    source.add_argument("--merge", nargs="+", type=Path, metavar="REPORT",
                        help="Combine checkpoint reports from separate live runs")
    parser.add_argument("--adb", default="adb")
    parser.add_argument("--port", type=int, default=5037)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--only", help="Run one scenario from the manifest")
    parser.add_argument("--resume", action="store_true",
                        help="Continue unmeasured checkpoints in an existing output report")
    parser.add_argument("--story-seeds", type=Path,
                        help="Cold-load generated saves for scenarios with seed_setup")
    parser.add_argument("--evidence-dir", type=Path,
                        help="Save per-checkpoint gameplay, mission screenshots and logs for review")
    parser.add_argument("--probe-route", action="store_true",
                        help="Check route setup with short renderer windows and save evidence")
    parser.add_argument("--require-complete", action="store_true",
                        help="Fail if the run did not measure all expected checkpoints")
    parser.add_argument("--steam-deck-16-9", action="store_true",
                        help="Require the Thor and native 720p Steam Deck acceptance settings")
    parser.add_argument("--require-precise-timing", action="store_true",
                        help="Require precise duration, failed-present counts and uninterrupted gameplay windows")
    parser.add_argument("--min-fps", type=float, help="Fail if any reporting window falls below this FPS")
    parser.add_argument("--no-skips", action="store_true", help="Fail if the renderer skipped a frame")
    parser.add_argument("--max-present-p99-ms", type=float,
                        help="Fail if a window's p99 present interval exceeds this duration")
    parser.add_argument("--max-present-gap-ms", type=float,
                        help="Fail if any present interval exceeds this duration")
    args = parser.parse_args()
    if args.probe_route and (args.merge or args.require_complete or args.require_precise_timing
                             or args.min_fps is not None or args.no_skips
                             or args.max_present_p99_ms is not None
                             or args.max_present_gap_ms is not None):
        parser.error("--probe-route is for live diagnostics without acceptance gates")
    if args.probe_route and not args.evidence_dir:
        parser.error("--probe-route requires --evidence-dir")
    if args.min_fps is not None and not 0 < args.min_fps <= 240:
        parser.error("--min-fps must be greater than 0 and at most 240")
    if args.merge and (args.only or args.story_seeds or args.evidence_dir or args.resume):
        parser.error("--only, --story-seeds, --evidence-dir and --resume are for live runs")
    for flag, value in (("--max-present-p99-ms", args.max_present_p99_ms),
                        ("--max-present-gap-ms", args.max_present_gap_ms)):
        if value is not None and not 0 < value <= 60000:
            parser.error(f"{flag} must be greater than 0 and at most 60000")

    adb = [args.adb, "-P", str(args.port), "-s", args.serial]
    report = None
    try:
        expected, manifest_scenarios = read_manifest(args.manifest)
        if args.merge:
            report = merge_reports(args.merge, expected)
            print(f"Measured {len(report['checkpoints'])}/{len(expected)} checkpoints", flush=True)
            check_report(report, args, manifest_scenarios)
            return
        scenarios = [scenario for scenario in manifest_scenarios
                     if args.only in (None, scenario["id"])]
        if not scenarios:
            raise ValueError("selected scenario is missing from the manifest")
        if args.resume:
            previous = json.loads(args.output.read_text(encoding="utf-8"))
            completed = {checkpoint["id"] for checkpoint in previous["checkpoints"]}
            remaining = set(previous["missing_checkpoints"])
            if completed & remaining or completed | remaining != set(expected):
                raise ValueError("resume report has a different set of checkpoints")
            routes = {scenario["id"]: scenario_sha256(scenario) for scenario in manifest_scenarios}
            for checkpoint in previous["checkpoints"]:
                if checkpoint.get("scenario_sha256") != routes.get(checkpoint["id"]):
                    raise ValueError(f"cannot resume with an unverified route for {checkpoint['id']}")
            if bool(previous.get("probe_route")) != args.probe_route:
                raise ValueError("resume report uses a different measurement mode")
            if installed_apk_sha256(adb) != previous["apk_sha256"]:
                raise ValueError("installed APK differs from the resume report")
            device = shell_output(adb, "getprop", "ro.product.model").decode().strip()
            android = shell_output(adb, "getprop", "ro.build.version.release").decode().strip()
            if device != previous["device"] or android != previous["android"]:
                raise ValueError("device or Android version differs from the resume report")
            report = previous
            report.pop("gate_failures", None)
            report.pop("error", None)
            scenarios = [scenario for scenario in scenarios if scenario["id"] in remaining]
            print(f"Continuing with {len(scenarios)} unmeasured checkpoints", flush=True)
        for scenario in scenarios:
            started = time.monotonic()
            route_digest = scenario_sha256(scenario)
            print(f"Measuring {scenario['id']}", flush=True)
            if args.story_seeds and scenario.get("worksite_save"):
                stage_worksite(adb)
                open_story_title(adb, probe_route=args.probe_route)
            elif args.story_seeds and "seed_setup" in scenario:
                episode = seed_episode(scenario)
                if scenario["id"] == "credits":
                    stage_story_seed(adb, args.story_seeds / "credits.bin", "ep27_00400s")
                else:
                    stage_story_seed(adb, args.story_seeds / f"episode-{episode:02}.bin")
                open_story_title(adb, probe_route=args.probe_route)
                scenario = {**scenario, "setup": scenario["seed_setup"],
                            "setup_log_marker": "open: path = /savedata0/data0000.bin flags = 0x0"}
            pid = shell_output(adb, "pidof", PACKAGE).strip()
            log = shell_output(adb, "run-as", PACKAGE, "cat", LOG).decode("utf-8", errors="replace")
            settings_line = re.findall(r"settings GR2port: (\{[^\r\n]*\})", log)
            builds = re.findall(r"GR2port build ([^\r\n]+)", log)
            renderers = re.findall(r"GR2port: renderer device ([^\r\n]+)", log)
            if not pid or not settings_line or not builds or not renderers:
                raise ValueError("start GR2port and enable renderer info logging before benchmarking")
            quick_started = QUICK_REPORT in log.rpartition("GR2port build ")[2]
            if args.probe_route != quick_started:
                if args.probe_route:
                    raise ValueError("route probes require a launch with 120-frame diagnostic windows")
                raise ValueError("restart GR2port without diagnostic windows for a timed benchmark")
            metadata = {"build": builds[-1], "renderer": renderers[-1],
                        "apk_sha256": installed_apk_sha256(adb),
                        "settings": json.loads(settings_line[-1])}
            if report is None:
                report = {
                    "device": shell_output(adb, "getprop", "ro.product.model").decode().strip(),
                    "android": shell_output(adb, "getprop", "ro.build.version.release").decode().strip(),
                    **metadata, "checkpoints": [], "missing_checkpoints": list(expected),
                }
                if args.probe_route:
                    report["probe_route"] = True
            elif any(report[key] != value for key, value in metadata.items()):
                raise ValueError("installed APK, game build, renderer or settings changed between checkpoints")
            if args.steam_deck_16_9:
                errors = steam_deck_errors(report)
                if errors:
                    report["gate_failures"] = errors
                    raise ValueError("\n".join(errors))
            before = device_clocks(adb)
            samples = collect(adb, scenario, pid, require_pacing=(
                args.max_present_p99_ms is not None or args.max_present_gap_ms is not None
                or args.require_precise_timing or args.probe_route
            ), retain_incomplete=args.require_precise_timing or args.probe_route,
                probe_route=args.probe_route)
            after = device_clocks(adb)
            drawn_fps = sum(s["drawn"] - s.get("failed_presents", 0) for s in samples) / sum(s["seconds"] for s in samples)
            skipped = sum(s["skipped"] for s in samples)
            checkpoint = {
                "id": scenario["id"], "drawn_fps": round(drawn_fps, 2),
                "scenario_sha256": route_digest,
                "workload": scenario.get("workload", "gameplay"),
                "slowest_window_fps": round(min((s["drawn"] - s.get("failed_presents", 0)) / s["seconds"] for s in samples), 2),
                "skipped": skipped, "samples": samples,
                "clocks_before": before, "clocks_after": after,
            }
            if args.evidence_dir:
                checkpoint["evidence"] = capture_evidence(adb, scenario, args.evidence_dir)
            if args.probe_route:
                checkpoint["probe_seconds"] = round(time.monotonic() - started, 2)
                checkpoint["route_probe_passed"] = all(
                    sample["drawn"] == 120 and "scene_draws" in sample
                    and (checkpoint["workload"] != "gameplay" or sample["scene_draws"] > 0)
                    for sample in samples
                )
            report["checkpoints"].append(checkpoint)
            report["missing_checkpoints"].remove(scenario["id"])
            write_report(args.output, report)
            if args.probe_route:
                if "seed_setup" in scenario:
                    print(f"  {max(s.get('scene_draws', 0) for s in samples)} scene draws/frame",
                          flush=True)
                else:
                    print(f"  {drawn_fps:.2f} drawn FPS, {skipped} skips (short probe)", flush=True)
                print("  evidence captured for review" if checkpoint["route_probe_passed"]
                      else "  route did not verify", flush=True)
            else:
                print(f"  {drawn_fps:.2f} drawn FPS, {skipped} skips", flush=True)
        if args.probe_route:
            unverified = [c["id"] for c in report["checkpoints"] if not c["route_probe_passed"]]
            if unverified:
                raise ValueError(f"route probes did not verify: {', '.join(unverified)}")
        check_report(report, args, manifest_scenarios)
    except (KeyError, TypeError, ValueError, OSError, struct.error,
            subprocess.SubprocessError) as error:
        if report is not None:
            report["error"] = str(error)
        parser.exit(1, f"benchmark: {error}\n")
    finally:
        if report is not None:
            write_report(args.output, report)


if __name__ == "__main__":
    main()
