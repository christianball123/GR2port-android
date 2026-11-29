# SPDX-FileCopyrightText: 2026 GR2port Android contributors
# SPDX-License-Identifier: GPL-2.0-or-later

cmake_minimum_required(VERSION 3.24)
project(gr2_android_host_tools LANGUAGES C CXX)

if (CMAKE_CROSSCOMPILING)
    message(FATAL_ERROR "Build these generators with the host compiler, without an Android toolchain")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(externals "${CMAKE_CURRENT_SOURCE_DIR}/../../externals")

set(ABSL_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
set(protobuf_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(protobuf_INSTALL OFF CACHE BOOL "" FORCE)
set(protobuf_WITH_ZLIB OFF CACHE BOOL "" FORCE)
set(protobuf_LOCAL_DEPENDENCIES_ONLY ON CACHE BOOL "" FORCE)
set(protobuf_MSVC_STATIC_RUNTIME OFF CACHE BOOL "" FORCE)
add_subdirectory("${externals}/abseil-cpp" abseil EXCLUDE_FROM_ALL)
add_subdirectory("${externals}/protobuf" protobuf EXCLUDE_FROM_ALL)

set(ENABLE_GLSLANG_BINARIES ON CACHE BOOL "" FORCE)
set(ENABLE_OPT OFF CACHE BOOL "" FORCE)
set(ENABLE_CTEST OFF CACHE BOOL "" FORCE)
set(ENABLE_HLSL OFF CACHE BOOL "" FORCE)
add_subdirectory("${externals}/glslang" glslang EXCLUDE_FROM_ALL)

set(SPIRV-Headers_SOURCE_DIR "${externals}/spirv-headers")
set(SPIRV_SKIP_TESTS ON CACHE BOOL "" FORCE)
set(SPIRV_WERROR OFF CACHE BOOL "" FORCE)
set(SKIP_SPIRV_TOOLS_INSTALL ON CACHE BOOL "" FORCE)
add_subdirectory("${externals}/spirv-tools" spirv-tools EXCLUDE_FROM_ALL)

add_executable(gr2-font-embed "${externals}/imgui/misc/fonts/binary_to_compressed_c.cpp")
add_custom_target(gr2-android-host-tools DEPENDS protoc glslang-standalone spirv-opt gr2-font-embed)
