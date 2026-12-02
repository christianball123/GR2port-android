// SPDX-FileCopyrightText: 2026 GR2port Android contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// Linux AArch64 stand-in for Android's <android/log.h>: the FEX guest backend logs through these
// calls, which write to stderr here.

#pragma once

#include <cstdarg>
#include <cstdio>
#include <cstdlib>

enum android_LogPriority {
    ANDROID_LOG_UNKNOWN = 0,
    ANDROID_LOG_DEFAULT,
    ANDROID_LOG_VERBOSE,
    ANDROID_LOG_DEBUG,
    ANDROID_LOG_INFO,
    ANDROID_LOG_WARN,
    ANDROID_LOG_ERROR,
    ANDROID_LOG_FATAL,
    ANDROID_LOG_SILENT,
};

inline const char* Gr2LinuxLogLevel(int priority) {
    switch (priority) {
    case ANDROID_LOG_VERBOSE:
        return "V";
    case ANDROID_LOG_DEBUG:
        return "D";
    case ANDROID_LOG_INFO:
        return "I";
    case ANDROID_LOG_WARN:
        return "W";
    case ANDROID_LOG_ERROR:
        return "E";
    case ANDROID_LOG_FATAL:
        return "F";
    default:
        return "?";
    }
}

__attribute__((format(printf, 3, 4))) inline int __android_log_print(int priority, const char* tag,
                                                                       const char* format, ...) {
    std::fprintf(stderr, "%s/%s: ", Gr2LinuxLogLevel(priority), tag ? tag : "GR2port");
    va_list args;
    va_start(args, format);
    const int written = std::vfprintf(stderr, format, args);
    va_end(args);
    std::fputc('\n', stderr);
    std::fflush(stderr);
    return written;
}

inline int __android_log_write(int priority, const char* tag, const char* text) {
    return __android_log_print(priority, tag, "%s", text ? text : "");
}

__attribute__((noreturn, format(printf, 3, 4))) inline void
__android_log_assert(const char* condition, const char* tag, const char* format, ...) {
    std::fprintf(stderr, "F/%s: ", tag ? tag : "GR2port");
    if (format) {
        va_list args;
        va_start(args, format);
        std::vfprintf(stderr, format, args);
        va_end(args);
    } else if (condition) {
        std::fprintf(stderr, "assertion failed: %s", condition);
    }
    std::fputc('\n', stderr);
    std::fflush(stderr);
    std::abort();
}
