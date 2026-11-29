#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 GR2port Android contributors
# SPDX-License-Identifier: GPL-2.0-or-later

set -euo pipefail

if [[ $# != 4 ]]; then
    echo 'Usage: build-fexcore.sh FEX_SOURCE UNCHARTED_ANDROID_SOURCE NDK_ROOT BUILD_DIR' >&2
    exit 2
fi

source_dir=$(cd -- "$1" && pwd)
reference_dir=$(cd -- "$2" && pwd)
ndk=$(cd -- "$3" && pwd)
fex_revision=f2b679f6028ce1c38875233aecfcf5d3f8ebecec
reference_revision=aa151a51852be858e0a66e18a8c67c814c56fa97

if [[ $(git -C "$source_dir" rev-parse HEAD) != "$fex_revision" ||
      $(git -C "$reference_dir" rev-parse HEAD) != "$reference_revision" ]]; then
    echo "Use FEX at $fex_revision and Uncharted Android at $reference_revision" >&2
    exit 2
fi

if [[ $(< "$source_dir/CMakeLists.txt") != *BUILD_FEXCORE_ONLY* ]]; then
    echo 'Apply the pinned Uncharted Android FEX patches first' >&2
    exit 2
fi

cmake -S "$source_dir" -B "$4" -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE="$ndk/build/cmake/android.toolchain.cmake" \
    -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM="${ANDROID_API:-33}" \
    -DANDROID_STL=c++_shared -DCMAKE_BUILD_TYPE=Release -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
    -DBUILD_FEXCONFIG=OFF -DBUILD_TESTING=OFF -DBUILD_THUNKS=OFF \
    -DENABLE_JEMALLOC_GLIBC_ALLOC=OFF -DENABLE_LTO=OFF \
    -DENABLE_OFFLINE_TELEMETRY=OFF -DENABLE_CCACHE=OFF -DTUNE_CPU=cortex-a78 \
    -DBUILD_FEXCORE_ONLY=ON -DFEXCORE_SMOKE_SOURCE=
cmake --build "$4" --target FEXCore Common CommonTools JemallocLibs rpmalloc --parallel "${JOBS:-4}"
