#include "screen.h"
#include "platform.h"
#include <initializer_list>
#include <mutex>
#include <sstream>

namespace ev3studio {
namespace detail {
std::string Request(const std::string &, const std::initializer_list<std::string> &);
void CheckCancelled();
} // namespace detail
} // namespace ev3studio

namespace {
using namespace ev3studio::display;
ev3studio::platform::Mutex displayMutex;
Framebuffer frame;
ScreenFont currentFont = ScreenFont::Normal;
bool automaticUpdate = true;
bool dirty = false;
int updateDepth = 0;

void present() {
    ev3studio::detail::Request("screen_frame", {frame.hex()});
    dirty = false;
}

template <class F> void change(F operation) {
    ev3studio::detail::CheckCancelled();
    std::lock_guard<ev3studio::platform::Mutex> lock(displayMutex);
    operation();
    dirty = true;
    if (automaticUpdate && updateDepth == 0)
        present();
}

void textLine(int line, const std::string &text, bool centered, bool big, bool inverse) {
    if (text.size() > 8192)
        throw std::invalid_argument("Screen text is limited to 8192 UTF-8 bytes");
    change([&] {
        const auto font = big ? ScreenFont::Large : currentFont;
        const auto size = fontSize(font);
        const int spacing = size.height + (font == ScreenFont::Large ? 0 : 1);
        if (line < 0 || line > (Height - size.height) / spacing)
            throw std::out_of_range("Screen text line is outside the display");
        frame.rectangle(0, line * spacing, Width, spacing, true, inverse ? Ink::Black : Ink::White);
        const int x = centered ? (Width - frame.textWidth(text, font)) / 2 : 0;
        frame.text(x, line * spacing, text, font, inverse);
    });
}

void circle(int x, int y, int radius, bool filled, Ink ink) {
    if (radius < 0 || radius > 1000000 || x < -1000000 || x > 1000000 || y < -1000000 || y > 1000000)
        throw std::invalid_argument("Invalid screen circle coordinates or radius");
    change([&] { frame.ellipse(x - radius, y - radius, 2 * radius + 1, 2 * radius + 1, filled, ink); });
}
} // namespace

ScreenSize GetScreenSize() {
    return {};
}

void SelectFont(ScreenFont font) {
    (void)fontSize(font);
    std::lock_guard<ev3studio::platform::Mutex> lock(displayMutex);
    currentFont = font;
}

ScreenFont GetScreenFont() {
    std::lock_guard<ev3studio::platform::Mutex> lock(displayMutex);
    return currentFont;
}

void SetScreenAutoUpdate(bool enabled) {
    std::lock_guard<ev3studio::platform::Mutex> lock(displayMutex);
    automaticUpdate = enabled;
    if (enabled && updateDepth == 0 && dirty)
        present();
}

void UpdateScreen() {
    ev3studio::detail::CheckCancelled();
    std::lock_guard<ev3studio::platform::Mutex> lock(displayMutex);
    present();
}

void BeginScreenUpdate() {
    std::lock_guard<ev3studio::platform::Mutex> lock(displayMutex);
    if (updateDepth >= 1000000)
        throw std::overflow_error("Too many nested screen updates");
    ++updateDepth;
}

void EndScreenUpdate() {
    std::lock_guard<ev3studio::platform::Mutex> lock(displayMutex);
    if (updateDepth == 0)
        throw std::logic_error("EndScreenUpdate requires BeginScreenUpdate");
    --updateDepth;
    if (updateDepth == 0 && automaticUpdate && dirty)
        present();
}

void ClearScreen() {
    change([] { frame.clear(); });
}

void ClearScreenLine(int line) {
    textLine(line, "", false, false, false);
}

void ScreenText(int x, int y, const std::string &text) {
    if (text.size() > 8192)
        throw std::invalid_argument("Screen text is limited to 8192 UTF-8 bytes");
    change([&] { frame.text(x, y, text, currentFont); });
}

void ScreenInverseText(int x, int y, const std::string &text) {
    if (text.size() > 8192)
        throw std::invalid_argument("Screen text is limited to 8192 UTF-8 bytes");
    change([&] { frame.text(x, y, text, currentFont, true); });
}

void ScreenTextLine(int line, const std::string &text) {
    textLine(line, text, false, false, false);
}

void ScreenCenteredTextLine(int line, const std::string &text) {
    textLine(line, text, true, false, false);
}

void ScreenBigTextLine(int line, const std::string &text) {
    textLine(line, text, false, true, false);
}

void ScreenCenteredBigTextLine(int line, const std::string &text) {
    textLine(line, text, true, true, false);
}

void ScreenInverseTextLine(int line, const std::string &text) {
    textLine(line, text, false, false, true);
}

void ScrollScreen(int pixels) {
    change([&] { frame.scroll(pixels); });
}

void SetPixel(int x, int y, bool black) {
    change([&] { frame.pixel(x, y, black ? Ink::Black : Ink::White); });
}

void ClearPixel(int x, int y) {
    SetPixel(x, y, false);
}

void InvertPixel(int x, int y) {
    change([&] { frame.pixel(x, y, Ink::Invert); });
}

bool GetPixel(int x, int y) {
    ev3studio::detail::CheckCancelled();
    std::lock_guard<ev3studio::platform::Mutex> lock(displayMutex);
    return frame.pixel(x, y);
}

void DrawLine(int x1, int y1, int x2, int y2) {
    change([&] { frame.line(x1, y1, x2, y2); });
}

void EraseLine(int x1, int y1, int x2, int y2) {
    change([&] { frame.line(x1, y1, x2, y2, Ink::White); });
}

void InvertLine(int x1, int y1, int x2, int y2) {
    change([&] { frame.line(x1, y1, x2, y2, Ink::Invert); });
}

void DrawRect(int x, int y, int width, int height) {
    change([&] { frame.rectangle(x, y, width, height, false); });
}

void FillRect(int x, int y, int width, int height) {
    change([&] { frame.rectangle(x, y, width, height, true); });
}

void EraseRect(int x, int y, int width, int height) {
    change([&] { frame.rectangle(x, y, width, height, true, Ink::White); });
}

void InvertRect(int x, int y, int width, int height) {
    change([&] { frame.rectangle(x, y, width, height, true, Ink::Invert); });
}

void DrawEllipse(int x, int y, int width, int height) {
    change([&] { frame.ellipse(x, y, width, height, false); });
}

void FillEllipse(int x, int y, int width, int height) {
    change([&] { frame.ellipse(x, y, width, height, true); });
}

void EraseEllipse(int x, int y, int width, int height) {
    change([&] { frame.ellipse(x, y, width, height, true, Ink::White); });
}

void InvertEllipse(int x, int y, int width, int height) {
    change([&] { frame.ellipse(x, y, width, height, true, Ink::Invert); });
}

void DrawCircle(int x, int y, int radius) {
    circle(x, y, radius, false, Ink::Black);
}

void FillCircle(int x, int y, int radius) {
    circle(x, y, radius, true, Ink::Black);
}

void EraseCircle(int x, int y, int radius) {
    circle(x, y, radius, true, Ink::White);
}

void InvertCircle(int x, int y, int radius) {
    circle(x, y, radius, true, Ink::Invert);
}

void DrawImage(int x, int y, const std::string &path, bool inverted) {
    const auto image = Bitmap::load(path);
    change([&] { frame.image(x, y, image, inverted); });
}

void DrawIcon(int x, int y, ScreenIcon icon, int size) {
    change([&] { frame.icon(x, y, icon, size); });
}

bool ScreenQuestion(const std::string &question, const std::string &left, const std::string &right) {
    if (question.size() > 8192 || left.size() > 256 || right.size() > 256)
        throw std::invalid_argument("Question text is too long");
    bool selected = false;
    auto draw = [&] {
        ev3studio::detail::CheckCancelled();
        std::lock_guard<ev3studio::platform::Mutex> lock(displayMutex);
        {
            frame.clear();
            frame.icon(2, 2, ScreenIcon::Question, 16);
            frame.text(24, 3, "Вопрос", ScreenFont::Normal);
            std::istringstream words(question);
            std::string word, line;
            int y = 24;
            while (words >> word) {
                const auto candidate = line.empty() ? word : line + " " + word;
                if (!line.empty() && frame.textWidth(candidate, ScreenFont::Normal) > Width - 8) {
                    frame.text(4, y, line, ScreenFont::Normal);
                    y += 11;
                    line = word;
                } else
                    line = candidate;
                if (y > 90)
                    break;
            }
            if (y <= 90)
                frame.text(4, y, line, ScreenFont::Normal);
            frame.line(0, 103, Width - 1, 103);
            frame.rectangle(selected ? 94 : 1, 107, 82, 19, false);
            frame.text(8, 112, left, ScreenFont::Normal);
            frame.text(101, 112, right, ScreenFont::Normal);
        }
        // A modal question is visible even when drawing is batched.
        dirty = true;
        present();
    };
    draw();
    int previous = 0;
    bool released = false;
    for (;;) {
        ev3studio::detail::CheckCancelled();
        const int current = std::stoi(ev3studio::detail::Request("buttons", {}));
        if (current == 0)
            released = true;
        const int pressed = released ? current & ~previous : 0;
        if (pressed & 32)
            return false;
        if ((pressed & 16) && selected) {
            selected = false;
            draw();
        }
        if ((pressed & 8) && !selected) {
            selected = true;
            draw();
        }
        if (pressed & 2)
            return selected;
        previous = current;
        ev3studio::platform::SleepMs(5);
    }
}
