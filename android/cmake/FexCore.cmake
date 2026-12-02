# SPDX-FileCopyrightText: 2026 GR2port Android contributors
# SPDX-License-Identifier: GPL-2.0-or-later

include_guard(GLOBAL)

# arm64-v8a Android, or Linux on AArch64 (ArmadaOS and other desktop distributions).
if (ANDROID)
    if (NOT ANDROID_ABI STREQUAL "arm64-v8a")
        message(FATAL_ERROR "The GR2port FEXCore build requires arm64-v8a Android")
    endif()
elseif (NOT (CMAKE_SYSTEM_NAME STREQUAL "Linux" AND ARCHITECTURE STREQUAL "arm64"))
    message(FATAL_ERROR "The GR2port FEXCore build requires arm64-v8a Android or Linux on AArch64")
endif()

set(GR2_FEX_SOURCE_DIR "" CACHE PATH "Patched FEXCore source checkout")
set(GR2_FEX_BUILD_DIR "" CACHE PATH "FEXCore build directory (Android or Linux AArch64)")
if (NOT EXISTS "${GR2_FEX_SOURCE_DIR}/FEXCore/include/FEXCore/Core/Context.h" OR
    NOT EXISTS "${GR2_FEX_BUILD_DIR}/FEXCore/Source/libFEXCore.a")
    message(FATAL_ERROR "Set GR2_FEX_SOURCE_DIR and GR2_FEX_BUILD_DIR; see android/README.md")
endif()

add_library(gr2_fexcore INTERFACE)
target_include_directories(gr2_fexcore SYSTEM INTERFACE
    "${GR2_FEX_BUILD_DIR}"
    "${GR2_FEX_BUILD_DIR}/Source"
    "${GR2_FEX_BUILD_DIR}/generated"
    "${GR2_FEX_BUILD_DIR}/FEXCore/Source"
    "${GR2_FEX_BUILD_DIR}/include"
    "${GR2_FEX_SOURCE_DIR}"
    "${GR2_FEX_SOURCE_DIR}/Source"
    "${GR2_FEX_SOURCE_DIR}/Source/Tools/CommonTools"
    "${GR2_FEX_SOURCE_DIR}/FEXCore/include"
    "${GR2_FEX_SOURCE_DIR}/FEXHeaderUtils"
    "${GR2_FEX_SOURCE_DIR}/CodeEmitter"
    "${GR2_FEX_SOURCE_DIR}/External/fmt/include"
    "${GR2_FEX_SOURCE_DIR}/External/range-v3/include"
    "${GR2_FEX_SOURCE_DIR}/External/unordered_dense/include"
    "${GR2_FEX_SOURCE_DIR}/External/xxhash"
    "${GR2_FEX_SOURCE_DIR}/External/tiny-json"
)
target_compile_definitions(gr2_fexcore INTERFACE
    ARCHITECTURE_arm64=1 FEX_DISABLE_TELEMETRY=1
    FEXCORE_HAS_PRESERVE_ALL_ATTR=1 FEX_HAS_PRESERVE_ALL_ATTR=1
)
target_compile_options(gr2_fexcore INTERFACE
    "-DFEXCORE_PRESERVE_ALL_ATTR=__attribute__((preserve_all))"
    "-DFEX_PRESERVE_ALL_ATTR=__attribute__((preserve_all))"
)

set(fex_archives
    FEXCore/Source/libFEXCore.a
    FEXCore/Source/libFEXCore_Base.a
    FEXCore/Source/libJemallocLibs.a
    Source/Common/libCommon.a
    Source/Common/cpp-optparse/libcpp-optparse.a
    Source/Tools/CommonTools/libCommonTools.a
    External/tiny-json/libtiny-json.a
    External/fmt/libfmt.a
    External/xxhash/cmake_unofficial/libxxhash.a
    External/cephes/libcephes_128bit.a
    External/SoftFloat-3e/libsoftfloat_3e.a
    External/rpmalloc/librpmalloc.a
)
foreach(archive IN LISTS fex_archives)
    if (NOT EXISTS "${GR2_FEX_BUILD_DIR}/${archive}")
        message(FATAL_ERROR "Missing FEXCore archive: ${GR2_FEX_BUILD_DIR}/${archive}")
    endif()
    get_filename_component(archive_name "${archive}" NAME)
    target_link_options(gr2_fexcore INTERFACE "LINKER:--exclude-libs,${archive_name}")
endforeach()
list(TRANSFORM fex_archives PREPEND "${GR2_FEX_BUILD_DIR}/")
string(JOIN "," fex_group ${fex_archives})
if (ANDROID)
    target_link_libraries(gr2_fexcore INTERFACE "$<LINK_GROUP:RESCAN,${fex_group}>" atomic dl log m)
else()
    # Linux: the Android logging calls go to a small stand-in (android/linux/android/log.h).
    target_include_directories(gr2_fexcore INTERFACE "${CMAKE_CURRENT_LIST_DIR}/../linux")
    target_link_libraries(gr2_fexcore INTERFACE "$<LINK_GROUP:RESCAN,${fex_group}>" atomic dl m pthread)
endif()
