#pragma once
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <string>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <filesystem>
#ifdef SendMessage
#undef SendMessage
#endif
#endif
namespace ev3studio {
namespace detail {
#ifdef _WIN32
inline std::wstring WideUtf8(const std::string &value) {
    if (value.empty())
        return {};
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), int(value.size()), nullptr, 0);
    if (n <= 0)
        throw std::invalid_argument("Invalid UTF-8 path or environment name");
    std::wstring out(std::size_t(n), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), int(value.size()), &out[0], n);
    return out;
}

inline std::string NarrowUtf8(const std::wstring &value) {
    if (value.empty())
        return {};
    int n = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), int(value.size()), nullptr, 0,
                                nullptr, nullptr);
    if (n <= 0)
        throw std::invalid_argument("Invalid Windows Unicode value");
    std::string out(std::size_t(n), '\0');
    WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), int(value.size()), &out[0], n, nullptr,
                        nullptr);
    return out;
}

inline std::filesystem::path NativePathUtf8(const std::string &value) {
    return std::filesystem::path(WideUtf8(value));
}

inline std::string EnvironmentUtf8(const std::string &name) {
    const auto wide = WideUtf8(name);
    DWORD n = GetEnvironmentVariableW(wide.c_str(), nullptr, 0);
    if (!n)
        return {};
    std::wstring out(n, L'\0');
    DWORD size = GetEnvironmentVariableW(wide.c_str(), &out[0], n);
    if (!size || size >= n)
        return {};
    out.resize(size);
    return NarrowUtf8(out);
}

inline std::FILE *OpenFileUtf8(const std::string &path, const char *mode) {
    return _wfopen(WideUtf8(path).c_str(), WideUtf8(mode).c_str());
}
#else
inline const std::string &NativePathUtf8(const std::string &value) {
    return value;
}

inline std::string EnvironmentUtf8(const std::string &name) {
    const char *value = std::getenv(name.c_str());
    return value ? value : "";
}

inline std::FILE *OpenFileUtf8(const std::string &path, const char *mode) {
    return std::fopen(path.c_str(), mode);
}
#endif
} // namespace detail
} // namespace ev3studio
