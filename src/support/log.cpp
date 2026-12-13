#include "support/log.hpp"

#include <cstdarg>

namespace {

FILE* gLog;

} // namespace

// Opened here, not by a global constructor: the DLL has no CRT start-up to run one.
void OpenLog() {
    CreateDirectoryA("logs", nullptr);
    gLog = fopen("logs\\SinglePassLighting.log", "w");
}

// wvsprintfA, not vfprintf: MinGW's printf family needs CRT start-up this DLL lacks.
void Log(const char* format, ...) {
    if (!gLog)
        return;
    char line[1024]; // the wvsprintfA maximum
    va_list args;
    va_start(args, format);
    wvsprintfA(line, format, args);
    va_end(args);
    fputs(line, gLog);
    fflush(gLog);
}
