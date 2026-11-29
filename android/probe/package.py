#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 GR2port Android contributors
# SPDX-License-Identifier: GPL-2.0-or-later

import argparse
import os
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
from xml.etree import ElementTree
from zipfile import ZIP_STORED, ZipFile


def main():
    parser = argparse.ArgumentParser(description="Build and verify a debug APK for the GR2 probe")
    parser.add_argument("--sdk", required=True, type=Path)
    parser.add_argument("--library", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--turnip-driver", type=Path)
    parser.add_argument("--hooks-dir", type=Path)
    args = parser.parse_args()

    build_tools = args.sdk / "build-tools" / "36.0.0"
    platform = args.sdk / "platforms" / "android-36" / "android.jar"
    manifest = Path(__file__).with_name("AndroidManifest.xml")
    driver_files = []
    if bool(args.turnip_driver) != bool(args.hooks_dir):
        parser.error("--turnip-driver and --hooks-dir must be provided together")
    if args.turnip_driver:
        if args.turnip_driver.name != "libvulkan_freedreno.so":
            parser.error("the Turnip driver file must be named libvulkan_freedreno.so")
        driver_files = [args.turnip_driver, *(args.hooks_dir / name for name in (
            "libmain_hook.so", "libfile_redirect_hook.so", "libgsl_alloc_hook.so",
            "libhook_impl.so"))]
    windows = os.name == "nt"
    aapt2 = build_tools / ("aapt2.exe" if windows else "aapt2")
    zipalign = build_tools / ("zipalign.exe" if windows else "zipalign")
    apksigner = build_tools / ("apksigner.bat" if windows else "apksigner")
    jdk = os.environ.get("JAVA_HOME")
    keytool = "keytool.exe" if windows else "keytool"
    if jdk:
        keytool = Path(jdk) / "bin" / keytool

    for path in (aapt2, zipalign, apksigner, platform, args.library, *driver_files):
        if not path.is_file():
            parser.error(f"Missing required file: {path}")
    args.output.parent.mkdir(parents=True, exist_ok=True)
    debug_key = args.output.parent / "gr2-probe-debug.keystore"
    if not debug_key.exists():
        subprocess.run([keytool, "-genkeypair", "-keystore", debug_key, "-storepass", "android",
                        "-keypass", "android", "-alias", "androiddebugkey", "-keyalg", "RSA",
                        "-keysize", "2048", "-validity", "3650", "-dname", "CN=GR2 Probe Debug"],
                       check=True)

    with TemporaryDirectory(dir=args.output.parent) as temporary:
        unaligned = Path(temporary) / "unaligned.apk"
        aligned = Path(temporary) / "aligned.apk"
        if driver_files:
            xmlns = "http://schemas.android.com/apk/res/android"
            ElementTree.register_namespace("android", xmlns)
            tree = ElementTree.parse(manifest)
            tree.getroot().set("package", "org.gr2port.probe.turnip")
            tree.getroot().find("uses-sdk").set(f"{{{xmlns}}}minSdkVersion", "33")
            app = tree.getroot().find("application")
            app.set(f"{{{xmlns}}}extractNativeLibs", "true")
            app.set(f"{{{xmlns}}}label", "GR2 Turnip Probe")
            manifest = Path(temporary) / "AndroidManifest.xml"
            tree.write(manifest, encoding="utf-8", xml_declaration=True)
        subprocess.run([aapt2, "link", "-I", platform, "--manifest", manifest, "-o", unaligned],
                       check=True)
        with ZipFile(unaligned, "a") as apk:
            apk.write(args.library, "lib/arm64-v8a/libgr2_guest_probe.so", compress_type=ZIP_STORED)
            for library in driver_files:
                apk.write(library, f"lib/arm64-v8a/{library.name}", compress_type=ZIP_STORED)
        subprocess.run([zipalign, "-P", "16", "-f", "4", unaligned, aligned], check=True)
        subprocess.run([apksigner, "sign", "--ks", debug_key, "--ks-key-alias", "androiddebugkey",
                        "--ks-pass", "pass:android", "--key-pass", "pass:android", "--out",
                        args.output, aligned], check=True)
    subprocess.run([zipalign, "-c", "-P", "16", "4", args.output], check=True)
    subprocess.run([apksigner, "verify", "--verbose", args.output], check=True)


if __name__ == "__main__":
    main()
