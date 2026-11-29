#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 GR2port Android contributors
# SPDX-License-Identifier: GPL-2.0-or-later

set -euo pipefail

if [[ $# != 3 ]]; then
    echo 'Usage: build-ffmpeg.sh FFMPEG_SOURCE NDK_ROOT WORK_DIR' >&2
    exit 2
fi

source_dir=$(cd -- "$1" && pwd)
ndk=$(cd -- "$2" && pwd)
mkdir -p -- "$3"
work=$(cd -- "$3" && pwd)
case $(uname -s):$(uname -m) in
    Linux:x86_64) host=linux-x86_64 ;;
    Darwin:*) host=darwin-x86_64 ;;
    *) echo 'Run this script on an x86-64 Linux host or macOS' >&2; exit 2 ;;
esac

toolchain="$ndk/toolchains/llvm/prebuilt/$host/bin"
api=${ANDROID_API:-33}
compiler="$toolchain/aarch64-linux-android${api}-clang"
if [[ ! -x "$source_dir/configure" || ! -x "$compiler" ]]; then
    echo 'Cannot find FFmpeg configure or the NDK ARM64 compiler' >&2
    exit 2
fi

mkdir -p -- "$work/build"
cd -- "$work/build"
"$source_dir/configure" --prefix="$work/install" --enable-cross-compile \
    --target-os=android --arch=aarch64 --cc="$compiler" --cxx="${compiler}++" \
    --ar="$toolchain/llvm-ar" --nm="$toolchain/llvm-nm" \
    --ranlib="$toolchain/llvm-ranlib" --strip="$toolchain/llvm-strip" \
    --enable-static --disable-shared --enable-pic --disable-autodetect \
    --disable-programs --disable-doc --disable-network --disable-avdevice --disable-postproc
make -j "${JOBS:-4}"
make install
printf 'GR2_ANDROID_FFMPEG_DIR=%s/install\n' "$work"
