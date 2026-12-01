#pragma once
// Portable EV3 Studio display API. Coordinates start at the upper-left pixel.
#include <cstdio>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>

enum class ScreenFont { Normal = 0, Small = 1, Large = 2, Tiny = 3 };
enum class ScreenIcon {
    Info,
    Warning,
    Error,
    Check,
    Cross,
    ArrowUp,
    ArrowDown,
    ArrowLeft,
    ArrowRight,
    Question,
    Heart,
    Robot
};

struct ScreenSize {
    int width = 178, height = 128;
};

ScreenSize GetScreenSize();
void SelectFont(ScreenFont font);
ScreenFont GetScreenFont();
void SetScreenAutoUpdate(bool enabled);
void UpdateScreen();
void BeginScreenUpdate();
void EndScreenUpdate();
void ClearScreen();
void ClearScreenLine(int line);
void ScreenText(int x, int y, const std::string &text);
void ScreenInverseText(int x, int y, const std::string &text);
void ScreenTextLine(int line, const std::string &text);
void ScreenCenteredTextLine(int line, const std::string &text);
void ScreenBigTextLine(int line, const std::string &text);
void ScreenCenteredBigTextLine(int line, const std::string &text);
void ScreenInverseTextLine(int line, const std::string &text);
void ScrollScreen(int pixels); // Positive values scroll up; negative values scroll down.
void SetPixel(int x, int y, bool black = true);
void ClearPixel(int x, int y);
void InvertPixel(int x, int y);
bool GetPixel(int x, int y);
void DrawLine(int x1, int y1, int x2, int y2);
void EraseLine(int x1, int y1, int x2, int y2);
void InvertLine(int x1, int y1, int x2, int y2);
void DrawRect(int x, int y, int width, int height);
void FillRect(int x, int y, int width, int height);
void EraseRect(int x, int y, int width, int height);
void InvertRect(int x, int y, int width, int height);
void DrawEllipse(int x, int y, int width, int height);
void FillEllipse(int x, int y, int width, int height);
void EraseEllipse(int x, int y, int width, int height);
void InvertEllipse(int x, int y, int width, int height);
void DrawCircle(int x, int y, int radius);
void FillCircle(int x, int y, int radius);
void EraseCircle(int x, int y, int radius);
void InvertCircle(int x, int y, int radius);
// Loads uncompressed Windows BMP (1/8/24/32-bit), PBM or .ev3img project assets.
// A PNG project asset can have a converted "<original>.ev3img" sidecar.
void DrawImage(int x, int y, const std::string &path, bool inverted = false);
void DrawIcon(int x, int y, ScreenIcon icon, int size = 16);
// Left/right selects a choice; Enter confirms; Back returns false.
bool ScreenQuestion(const std::string &question, const std::string &left = "Нет",
                    const std::string &right = "Да");

namespace ev3studio {
namespace display_detail {
inline const char *FormatArgument(const std::string &value) {
    return value.c_str();
}

template <class T> inline const T &FormatArgument(const T &value) {
    return value;
}

template <class... Args> std::string Format(const char *format, const Args &...args) {
    if (!format)
        throw std::invalid_argument("Screen format must not be null");
    const int length = std::snprintf(nullptr, 0, format, FormatArgument(args)...);
    if (length < 0 || length > 8192)
        throw std::invalid_argument("Invalid or oversized screen format");
    std::vector<char> buffer(static_cast<std::size_t>(length) + 1);
    std::snprintf(buffer.data(), buffer.size(), format, FormatArgument(args)...);
    return std::string(buffer.data(), static_cast<std::size_t>(length));
}
} // namespace display_detail
} // namespace ev3studio

#define EV3STUDIO_SCREEN_FORMAT_OVERLOAD(name, signature, call)                                              \
    template <class... Args, typename std::enable_if<(sizeof...(Args) > 0), int>::type = 0>                  \
    inline void name signature {                                                                             \
        name call;                                                                                           \
    }
EV3STUDIO_SCREEN_FORMAT_OVERLOAD(ScreenText, (int x, int y, const char *format, const Args &...args),
                                 (x, y, ev3studio::display_detail::Format(format, args...)))
EV3STUDIO_SCREEN_FORMAT_OVERLOAD(ScreenInverseText, (int x, int y, const char *format, const Args &...args),
                                 (x, y, ev3studio::display_detail::Format(format, args...)))
EV3STUDIO_SCREEN_FORMAT_OVERLOAD(ScreenTextLine, (int line, const char *format, const Args &...args),
                                 (line, ev3studio::display_detail::Format(format, args...)))
EV3STUDIO_SCREEN_FORMAT_OVERLOAD(ScreenCenteredTextLine, (int line, const char *format, const Args &...args),
                                 (line, ev3studio::display_detail::Format(format, args...)))
EV3STUDIO_SCREEN_FORMAT_OVERLOAD(ScreenBigTextLine, (int line, const char *format, const Args &...args),
                                 (line, ev3studio::display_detail::Format(format, args...)))
EV3STUDIO_SCREEN_FORMAT_OVERLOAD(ScreenCenteredBigTextLine,
                                 (int line, const char *format, const Args &...args),
                                 (line, ev3studio::display_detail::Format(format, args...)))
EV3STUDIO_SCREEN_FORMAT_OVERLOAD(ScreenInverseTextLine, (int line, const char *format, const Args &...args),
                                 (line, ev3studio::display_detail::Format(format, args...)))
#undef EV3STUDIO_SCREEN_FORMAT_OVERLOAD
