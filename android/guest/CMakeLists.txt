# SPDX-FileCopyrightText: 2026 GR2port Android contributors
# SPDX-License-Identifier: GPL-2.0-or-later

include(../cmake/FexCore.cmake)

add_library(gr2_android_guest STATIC fex_runtime.cpp)
set_target_properties(gr2_android_guest PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(gr2_android_guest PUBLIC "${CMAKE_CURRENT_LIST_DIR}/../../src"
                                                   "${CMAKE_CURRENT_LIST_DIR}/..")
target_link_libraries(gr2_android_guest PRIVATE gr2_fexcore)
if (NOT ANDROID)
    # Linux AArch64: <android/log.h> is a stand-in that writes to stderr.
    target_include_directories(gr2_android_guest PUBLIC "${CMAKE_CURRENT_LIST_DIR}/../linux")
endif()
