#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 GR2port Android contributors
# SPDX-License-Identifier: GPL-2.0-or-later

import argparse
import os
from pathlib import Path
from shutil import copytree
from struct import Struct
import subprocess
from tempfile import TemporaryDirectory
from zipfile import ZIP_STORED, ZipFile


ELF64_HEADER = Struct("<16sHHIQQQI6H")
ELF64_PROGRAM_HEADER = Struct("<II6Q")
PAGE_SIZE = 16 * 1024
ET_DYN = 3
EM_AARCH64 = 183
PT_LOAD = 1


def verify_native_library(path):
    with path.open("rb") as library:
        header = library.read(ELF64_HEADER.size)
        if len(header) != ELF64_HEADER.size:
            raise ValueError("truncated ELF header")
        ident, kind, machine, version, _, phoff, _, _, ehsize, phsize, phnum, _, _, _ = (
            ELF64_HEADER.unpack(header)
        )
        if (ident[:7] != b"\x7fELF\x02\x01\x01" or kind != ET_DYN or machine != EM_AARCH64
                or version != 1):
            raise ValueError("expected a 64-bit little-endian AArch64 shared library")
        size = os.fstat(library.fileno()).st_size
        if (ehsize != ELF64_HEADER.size or phsize != ELF64_PROGRAM_HEADER.size
                or phoff < ehsize or phoff + phsize * phnum > size):
            raise ValueError("invalid ELF program header table")

        library.seek(phoff)
        has_load_segment = False
        for index in range(phnum):
            segment = library.read(phsize)
            kind, _, offset, address, _, file_size, mem_size, alignment = (
                ELF64_PROGRAM_HEADER.unpack(segment)
            )
            if kind != PT_LOAD:
                continue
            has_load_segment = True
            if file_size > mem_size or offset + file_size > size:
                raise ValueError(f"invalid ELF load segment {index}")
            if (alignment < PAGE_SIZE or alignment & (alignment - 1)
                    or (address - offset) % alignment):
                raise ValueError(f"ELF load segment {index} lacks 16 KiB alignment")
        if not has_load_segment:
            raise ValueError("ELF has no loadable segments")


def main():
    parser = argparse.ArgumentParser(description="Package the Android GR2port debug app")
    parser.add_argument("--sdk", required=True, type=Path)
    parser.add_argument("--jdk", required=True, type=Path)
    parser.add_argument("--library", required=True, type=Path)
    parser.add_argument("--pkg-tool", required=True, type=Path,
                        help="Standalone Android ARM64 ps4-pkg-tool executable")
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--turnip-driver", type=Path)
    parser.add_argument("--hooks-dir", type=Path)
    parser.add_argument("--libcxx", type=Path, help="NDK libc++_shared.so if the game links it")
    args = parser.parse_args()

    source = Path(__file__).resolve().parents[2]
    app = source / "android" / "app"
    sdl = source / "externals" / "sdl3" / "android-project" / "app" / "src" / "main" / "java"
    controller_patch = source / "android" / "patches" / "sdl-android-joystick-lock.patch"
    tools = args.sdk.resolve() / "build-tools" / "36.0.0"
    platform = args.sdk.resolve() / "platforms" / "android-36" / "android.jar"
    jdk = args.jdk.resolve()
    exe = ".exe" if os.name == "nt" else ""
    bat = ".bat" if os.name == "nt" else ""
    aapt = tools / f"aapt2{exe}"
    d8 = tools / f"d8{bat}"
    align = tools / f"zipalign{exe}"
    signer = tools / f"apksigner{bat}"
    javac = jdk / "bin" / f"javac{exe}"
    keytool = jdk / "bin" / f"keytool{exe}"
    env = os.environ | {"JAVA_HOME": str(jdk)}

    libraries = {"libgr2port.so": args.library, "libgr2_pkg_tool.so": args.pkg_tool}
    if args.libcxx:
        libraries["libc++_shared.so"] = args.libcxx
    if bool(args.turnip_driver) != bool(args.hooks_dir):
        parser.error("--turnip-driver and --hooks-dir must be provided together")
    if args.turnip_driver:
        libraries["libvulkan_freedreno.so"] = args.turnip_driver
        for name in ("libmain_hook.so", "libfile_redirect_hook.so", "libgsl_alloc_hook.so",
                     "libhook_impl.so"):
            libraries[name] = args.hooks_dir / name
    controller_path = Path("org/libsdl/app/SDLControllerManager.java")
    if not (sdl / controller_path).is_file():
        parser.error(f"Initialize the SDL submodule: missing {sdl / controller_path}")
    for path in (aapt, d8, align, signer, javac, keytool, platform, *libraries.values()):
        if not path.is_file():
            parser.error(f"Missing required file: {path}")
    for path in libraries.values():
        try:
            verify_native_library(path)
        except (OSError, ValueError) as error:
            parser.error(f"{path}: {error}")

    def run(*command):
        subprocess.run(command, env=env, check=True)

    args.output.parent.mkdir(parents=True, exist_ok=True)
    debug_key = args.output.parent / "gr2-game-debug.keystore"
    password = "pass:android"
    if not debug_key.exists():
        run(keytool, "-genkeypair", "-keystore", debug_key, "-storepass", "android",
            "-keypass", "android", "-alias", "androiddebugkey", "-keyalg", "RSA", "-keysize",
            "2048", "-validity", "3650", "-dname", "CN=GR2port Debug")

    with TemporaryDirectory(dir=args.output.parent) as temp:
        work = Path(temp)
        sdl_sources = copytree(sdl, work / "sdl")
        controller = sdl_sources / controller_path
        controller.write_bytes(controller.read_bytes().replace(b"\r\n", b"\n"))
        # Keep git apply from filtering patch paths against the enclosing worktree.
        patch_env = env | {"GIT_CEILING_DIRECTORIES": str(work.resolve())}
        subprocess.run(("git", "apply", "--no-index", controller_patch), cwd=sdl_sources,
                       env=patch_env, check=True)
        java = sorted(sdl_sources.rglob("*.java")) + sorted((app / "java").rglob("*.java"))
        classes = work / "classes"
        classes.mkdir()
        run(javac, "-encoding", "UTF-8", "-source", "11", "-target", "11", "-classpath",
            platform, "-d", classes, *java)
        jar = work / "app.jar"
        with ZipFile(jar, "w") as archive:
            for entry in sorted(classes.rglob("*.class")):
                archive.write(entry, entry.relative_to(classes).as_posix())
        run(d8, "--min-api", "33", "--lib", platform, "--output", work, jar)

        unaligned = work / "unaligned.apk"
        aligned = work / "aligned.apk"
        resources = work / "resources.zip"
        run(aapt, "compile", "--dir", app / "res", "-o", resources)
        run(aapt, "link", "-I", platform, "--manifest", app / "AndroidManifest.xml", "-o", unaligned,
            resources)
        with ZipFile(unaligned, "a", compression=ZIP_STORED) as apk:
            apk.write(work / "classes.dex", "classes.dex")
            apk.write(app / "ps4-pkg-tool-license.txt", "assets/licenses/ps4-pkg-tool.txt")
            apk.write(source / "LICENSE", "assets/licenses/GPL-2.0.txt")
            apk.write(app / "gsr2-license.txt", "assets/licenses/gsr2.txt")
            for name, path in libraries.items():
                apk.write(path, f"lib/arm64-v8a/{name}")
        run(align, "-P", "16", "-f", "4", unaligned, aligned)
        run(signer, "sign", "--ks", debug_key, "--ks-key-alias", "androiddebugkey", "--ks-pass",
            password, "--key-pass", password, "--out", args.output, aligned)

    run(align, "-c", "-P", "16", "4", args.output)
    run(signer, "verify", "--verbose", args.output)


if __name__ == "__main__":
    main()
