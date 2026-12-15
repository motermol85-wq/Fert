#pragma once
#include <cstdarg>
#include <cstdio>

#if defined(_WIN32)
#include <windows.h>
#elif defined(__ANDROID__)
#include <android/log.h>
#endif

namespace core {

// Writes a line to game.log (working directory, desktop only) and to the
// platform log (debugger output on Windows, logcat on Android).
inline void Log(const char* fmt, ...) {
    char buf[1024];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);

#if defined(__ANDROID__)
    __android_log_print(ANDROID_LOG_INFO, "TacticalFPS", "%s", buf);
#else
    static FILE* file = nullptr;
    static bool opened = false;
    if (!opened) {
        opened = true;
        file = std::fopen("game.log", "w");
    }
    if (file) {
        std::fputs(buf, file);
        std::fputc('\n', file);
        std::fflush(file);
    }
#if defined(_WIN32)
    OutputDebugStringA(buf);
    OutputDebugStringA("\n");
#endif
#endif
}

}  // namespace core
