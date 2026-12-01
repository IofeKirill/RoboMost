#pragma once

// Keep a useful native failure record when CTest only reports "SegFault".
// This does not catch, suppress, or turn a failed test into a passing test.
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace studio { namespace test {
inline char lastCheckpoint[256] = "before application initialization";

inline void checkpoint(const char *description) {
    std::snprintf(lastCheckpoint, sizeof lastCheckpoint, "%s", description ? description : "unknown");
}

inline void checkCompleted(int count, const char *description) {
    std::snprintf(lastCheckpoint, sizeof lastCheckpoint, "check %d: %s", count,
                  description ? description : "unknown");
}

inline void writeDiagnostic(const char *text) {
    DWORD written = 0;
    WriteFile(GetStdHandle(STD_ERROR_HANDLE), text, DWORD(std::strlen(text)), &written, nullptr);
}

inline LONG CALLBACK nativeException(EXCEPTION_POINTERS *failure) {
    static thread_local bool reporting = false;
    if (reporting)
        return EXCEPTION_CONTINUE_SEARCH;
    if (!failure || !failure->ExceptionRecord)
        return EXCEPTION_CONTINUE_SEARCH;
    const DWORD code = failure->ExceptionRecord->ExceptionCode;
    if (code != EXCEPTION_ACCESS_VIOLATION && code != EXCEPTION_STACK_OVERFLOW &&
        code != EXCEPTION_ILLEGAL_INSTRUCTION && code != EXCEPTION_ARRAY_BOUNDS_EXCEEDED)
        return EXCEPTION_CONTINUE_SEARCH;
    reporting = true;
    char line[512];
    std::snprintf(line, sizeof line, "\nNative test exception 0x%08lX at %p\nLast completed: %s\n",
                  static_cast<unsigned long>(code), failure->ExceptionRecord->ExceptionAddress,
                  lastCheckpoint);
    writeDiagnostic(line);
    void *frames[16]{};
    const auto count = CaptureStackBackTrace(0, 16, frames, nullptr);
    for (USHORT i = 0; i < count; ++i) {
        HMODULE module = nullptr;
        char name[MAX_PATH] = "unknown module";
        if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                  GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                              reinterpret_cast<LPCSTR>(frames[i]), &module))
            GetModuleFileNameA(module, name, MAX_PATH);
        const char *base = std::strrchr(name, '\\');
        const auto offset = reinterpret_cast<std::uintptr_t>(frames[i]) -
                            reinterpret_cast<std::uintptr_t>(module);
        std::snprintf(line, sizeof line, "  %s + 0x%llX\n", base ? base + 1 : name,
                      static_cast<unsigned long long>(offset));
        writeDiagnostic(line);
    }
    reporting = false;
    return EXCEPTION_CONTINUE_SEARCH;
}

inline void installDiagnostics() {
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    ULONG emergencyStack = 64 * 1024;
    SetThreadStackGuarantee(&emergencyStack);
    AddVectoredExceptionHandler(0, &nativeException);
}
}} // namespace studio::test
#else
namespace studio { namespace test {
inline void installDiagnostics() {}
inline void checkpoint(const char *) {}
inline void checkCompleted(int, const char *) {}
}}
#endif
