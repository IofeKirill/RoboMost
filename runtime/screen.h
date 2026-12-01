#pragma once
#include "screen_api.h"
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace ev3studio {
namespace display {
constexpr int Width = 178;
constexpr int Height = 128;
constexpr int Stride = (Width + 7) / 8;
constexpr int ByteCount = Stride * Height;
enum class Ink { Black, White, Invert };

struct FontSize {
    int width, height;
};

FontSize fontSize(ScreenFont font);

struct Bitmap {
    int width = 0, height = 0;
    std::vector<std::uint8_t> bytes;
    bool pixel(int x, int y) const;
    static Bitmap load(const std::string &path);
};

class Framebuffer {
  public:
    const std::array<std::uint8_t, ByteCount> &bytes() const {
        return pixels_;
    }

    std::string hex() const;
    bool fromHex(const std::string &hex);
    void clear(bool black = false);
    bool pixel(int x, int y) const;
    void pixel(int x, int y, Ink ink);
    void line(int x1, int y1, int x2, int y2, Ink ink = Ink::Black);
    void rectangle(int x, int y, int width, int height, bool filled, Ink ink = Ink::Black);
    void ellipse(int x, int y, int width, int height, bool filled, Ink ink = Ink::Black);
    void text(int x, int y, const std::string &utf8, ScreenFont font = ScreenFont::Normal,
              bool inverse = false);
    int textWidth(const std::string &utf8, ScreenFont font) const;
    void scroll(int pixels);
    void image(int x, int y, const Bitmap &image, bool inverse = false);
    void icon(int x, int y, ScreenIcon icon, int size = 16);

  private:
    std::array<std::uint8_t, ByteCount> pixels_{};
};
} // namespace display
} // namespace ev3studio
