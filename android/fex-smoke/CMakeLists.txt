# SPDX-FileCopyrightText: 2026 GR2port Android contributors
# SPDX-License-Identifier: GPL-2.0-or-later

cmake_minimum_required(VERSION 3.24)
project(gr2-fex-smoke LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(../cmake/FexCore.cmake)

set(GR2_FEX_SMOKE_SOURCE "" CACHE FILEPATH "Pinned shadPS4 ARM64 FEXCore smoke test source")
if (NOT EXISTS "${GR2_FEX_SMOKE_SOURCE}")
    message(FATAL_ERROR "Set GR2_FEX_SMOKE_SOURCE to runtime/probes/fexcore-smoke.cpp")
endif()

add_library(gr2_fex_smoke SHARED "${GR2_FEX_SMOKE_SOURCE}")
target_compile_definitions(gr2_fex_smoke PRIVATE main=RunFexSmoke)
target_link_libraries(gr2_fex_smoke PRIVATE gr2_fexcore)

add_executable(gr2-fex-smoke runner.cpp)
target_link_libraries(gr2-fex-smoke PRIVATE gr2_fex_smoke)

add_subdirectory(../guest guest)
add_executable(gr2-fex-bridge-smoke bridge.cpp)
target_link_libraries(gr2-fex-bridge-smoke PRIVATE gr2_android_guest)
