# SPDX-FileCopyrightText: 2026 GR2port Android contributors
# SPDX-License-Identifier: GPL-2.0-or-later

cmake_minimum_required(VERSION 3.24)
project(gr2_guest_probe LANGUAGES C ASM)

if(NOT ANDROID OR NOT ANDROID_ABI STREQUAL "arm64-v8a")
    message(FATAL_ERROR "Use the Android NDK toolchain with ANDROID_ABI=arm64-v8a")
endif()

set(BBCPU_DIR "" CACHE PATH "Path to the pinned bbcpu checkout")
set(BBCPU_SRC "${BBCPU_DIR}/src/cpu")
if(NOT EXISTS "${BBCPU_SRC}/bbcpu.h")
    message(FATAL_ERROR "Set BBCPU_DIR to the bbcpu checkout listed in README.md")
endif()

set(ZYDIS_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
set(ZYDIS_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(ZYDIS_BUILD_DOXYGEN OFF CACHE BOOL "" FORCE)
add_subdirectory(../../externals/zydis zydis)

add_library(gr2_guest_probe SHARED guest_probe.c
    "${BBCPU_SRC}/cpu.c"
    "${BBCPU_SRC}/decode.c"
    "${BBCPU_SRC}/interp.c"
    "${BBCPU_SRC}/interp_vec.c"
    "${BBCPU_SRC}/interp_x87.c"
    "${BBCPU_SRC}/jit_arm64.c"
    "${BBCPU_SRC}/native.c"
    "${BBCPU_SRC}/recomp.c"
    "${BBCPU_SRC}/record.c"
    "${BBCPU_SRC}/hostcall.S")
set_target_properties(gr2_guest_probe PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED TRUE)
target_include_directories(gr2_guest_probe PRIVATE "${BBCPU_SRC}")
# GR2port pins an older Zydis that indicates a displacement with a nonzero size.
target_compile_definitions(gr2_guest_probe PRIVATE BB_HAVE_BBCPU=1 _GNU_SOURCE has_displacement=size)
target_link_libraries(gr2_guest_probe PRIVATE Zydis android log vulkan dl m)
target_link_options(gr2_guest_probe PRIVATE "-Wl,--no-undefined")

set(ADRENOTOOLS_DIR "" CACHE PATH "Optional libadrenotools checkout with submodules")
if (ADRENOTOOLS_DIR)
    enable_language(CXX)
    add_subdirectory("${ADRENOTOOLS_DIR}" adrenotools)
    target_sources(gr2_guest_probe PRIVATE turnip_probe.c)
    target_compile_definitions(gr2_guest_probe PRIVATE GR2_PROBE_TURNIP=1)
    target_link_libraries(gr2_guest_probe PRIVATE adrenotools)
endif()
