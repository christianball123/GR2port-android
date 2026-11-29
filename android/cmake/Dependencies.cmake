# SPDX-FileCopyrightText: 2026 GR2port Android contributors
# SPDX-License-Identifier: GPL-2.0-or-later

set(GR2_ANDROID_FFMPEG_DIR "" CACHE PATH "Install prefix of FFmpeg for Android ARM64")
set(GR2_HOST_PROTOC "" CACHE FILEPATH "Host protoc from the pinned protobuf revision")
set(GR2_HOST_GLSLANG "" CACHE FILEPATH "Host glslang executable")
set(GR2_HOST_SPIRV_OPT "" CACHE FILEPATH "Host spirv-opt executable")
set(GR2_HOST_FONT_EMBED "" CACHE FILEPATH "Host ImGui font embedder")

foreach(tool IN ITEMS GR2_HOST_PROTOC GR2_HOST_GLSLANG GR2_HOST_SPIRV_OPT GR2_HOST_FONT_EMBED)
    if (NOT IS_ABSOLUTE "${${tool}}" OR NOT EXISTS "${${tool}}" OR IS_DIRECTORY "${${tool}}")
        message(FATAL_ERROR "${tool} must point to a build-host executable; see android/README.md")
    endif()
endforeach()

set(ffmpeg_include "${GR2_ANDROID_FFMPEG_DIR}/include")
if (NOT IS_ABSOLUTE "${GR2_ANDROID_FFMPEG_DIR}" OR
    NOT EXISTS "${ffmpeg_include}/libavcodec/avcodec.h")
    message(FATAL_ERROR "GR2_ANDROID_FFMPEG_DIR must point to an Android FFmpeg install prefix")
endif()

add_library(FFmpeg::ffmpeg INTERFACE IMPORTED GLOBAL)
target_include_directories(FFmpeg::ffmpeg INTERFACE "${ffmpeg_include}")
foreach(component IN ITEMS avformat avfilter avcodec swscale swresample avutil)
    set(library "${GR2_ANDROID_FFMPEG_DIR}/lib/lib${component}.a")
    if (NOT EXISTS "${library}")
        message(FATAL_ERROR "Missing Android FFmpeg static archive: ${library}")
    endif()
    target_link_libraries(FFmpeg::ffmpeg INTERFACE "${library}")
    # ARM64 assembly addresses some FFmpeg tables directly. Keep those symbols local to the JNI library.
    target_link_options(FFmpeg::ffmpeg INTERFACE "LINKER:--exclude-libs,lib${component}.a")
endforeach()

add_executable(glslang-standalone IMPORTED GLOBAL)
set_property(TARGET glslang-standalone PROPERTY IMPORTED_LOCATION "${GR2_HOST_GLSLANG}")

add_executable(spirv-opt IMPORTED GLOBAL)
set_property(TARGET spirv-opt PROPERTY IMPORTED_LOCATION "${GR2_HOST_SPIRV_OPT}")

add_executable(Dear_ImGui_FontEmbed IMPORTED GLOBAL)
set_property(TARGET Dear_ImGui_FontEmbed PROPERTY IMPORTED_LOCATION "${GR2_HOST_FONT_EMBED}")

set(WITH_PROTOC "${GR2_HOST_PROTOC}")
