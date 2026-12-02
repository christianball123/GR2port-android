#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 GR2port Android contributors
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Builds the pinned FEXCore for Linux AArch64 with the same Uncharted Android patches the APK uses.
# Usage: armada/build-fexcore-linux.sh WORK_DIR   (prints nothing else; FEX_SOURCE/FEX_BUILD below)
set -euo pipefail

work="$(mkdir -p "${1:?usage: $0 WORK_DIR}" && cd "$1" && pwd)"
fex_revision=f2b679f6028ce1c38875233aecfcf5d3f8ebecec
reference_revision=aa151a51852be858e0a66e18a8c67c814c56fa97
source_dir="$work/fex"
build_dir="$work/fex-build"
CC="${CC:-clang}"
CXX="${CXX:-clang++}"

if [ ! -d "$source_dir/.git" ]; then
	git init -q "$source_dir"
	git -C "$source_dir" remote add origin https://github.com/FEX-Emu/FEX.git
	git -C "$source_dir" fetch -q --depth 1 origin "$fex_revision"
	git -C "$source_dir" checkout -q FETCH_HEAD
	git -C "$source_dir" submodule update -q --init --recursive --depth 1 --jobs 8
	for patch in fex-0001-android.patch fex-0002-pause-wfe.patch fex-0003-smoke-optional.patch \
	             fex-0004-code-cache-pad-only-when-generating.patch; do
		curl -fsSL --retry 5 \
			"https://raw.githubusercontent.com/revvv991/uncharted-android/$reference_revision/android/scripts/port-arm64/patches/$patch" \
			| git -C "$source_dir" apply
	done
fi
test "$(git -C "$source_dir" rev-parse HEAD)" = "$fex_revision"
grep -q BUILD_FEXCORE_ONLY "$source_dir/CMakeLists.txt"

cmake -S "$source_dir" -B "$build_dir" -G Ninja \
	-DCMAKE_C_COMPILER="$CC" -DCMAKE_CXX_COMPILER="$CXX" \
	${CMAKE_C_COMPILER_LAUNCHER:+-DCMAKE_C_COMPILER_LAUNCHER=$CMAKE_C_COMPILER_LAUNCHER} \
	${CMAKE_CXX_COMPILER_LAUNCHER:+-DCMAKE_CXX_COMPILER_LAUNCHER=$CMAKE_CXX_COMPILER_LAUNCHER} \
	-DCMAKE_BUILD_TYPE=Release -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
	-DBUILD_FEXCONFIG=OFF -DBUILD_TESTING=OFF -DBUILD_THUNKS=OFF \
	-DENABLE_JEMALLOC_GLIBC_ALLOC=OFF -DENABLE_LTO=OFF \
	-DENABLE_OFFLINE_TELEMETRY=OFF -DENABLE_CCACHE=OFF -DTUNE_CPU=cortex-a78 \
	-DBUILD_FEXCORE_ONLY=ON -DFEXCORE_SMOKE_SOURCE=
cmake --build "$build_dir" --target FEXCore Common CommonTools JemallocLibs rpmalloc --parallel "${JOBS:-$(nproc)}"
echo "FEX_SOURCE=$source_dir"
echo "FEX_BUILD=$build_dir"
