#include "screen.h"
#include "screen_cyrillic.h"
#include "file_path.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <memory>
#include <limits>
#include <stdexcept>

// These ASCII rasters are the exact fonts used by the bundled EV3 library.
// Its GPL-2.0-or-later notices are preserved in runtime/vendor/c4ev3.
#include "vendor/c4ev3/API/normal_font.xbm"
#include "vendor/c4ev3/API/small_font.xbm"
#include "vendor/c4ev3/API/large_font.xbm"
#include "vendor/c4ev3/API/tiny_font.xbm"

namespace ev3studio {
namespace display {
namespace {
int nibble(char c) {
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

std::vector<std::uint32_t> decode(const std::string &text) {
    std::vector<std::uint32_t> result;
    result.reserve(text.size());
    for (std::size_t i = 0; i < text.size();) {
        const unsigned char first = static_cast<unsigned char>(text[i++]);
        if (first < 0x80) {
            result.push_back(first);
            continue;
        }
        int count = first >= 0xc2 && first <= 0xdf   ? 1
                    : first >= 0xe0 && first <= 0xef ? 2
                    : first >= 0xf0 && first <= 0xf4 ? 3
                                                     : 0;
        std::uint32_t cp = count ? first & ((1u << (6 - count)) - 1) : '?';
        const auto start = i;
        bool valid = count > 0 && i + static_cast<std::size_t>(count) <= text.size();
        for (int n = 0; valid && n < count; ++n) {
            const unsigned char byte = static_cast<unsigned char>(text[i + n]);
            if ((byte & 0xc0) != 0x80)
                valid = false;
            else
                cp = (cp << 6) | (byte & 0x3f);
        }
        if (valid && ((count == 1 && cp < 0x80) || (count == 2 && cp < 0x800) ||
                      (count == 3 && cp < 0x10000) || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff)))
            valid = false;
        if (valid)
            i += static_cast<std::size_t>(count);
        else {
            cp = '?';
            i = start;
        }
        result.push_back(cp);
    }
    return result;
}

bool glyphPixel(std::uint32_t cp, ScreenFont font, int x, int y) {
    const auto size = fontSize(font);
    int cyr = cp == 0x401 ? 0 : cp >= 0x410 && cp <= 0x44f ? int(cp - 0x410 + 1) : cp == 0x451 ? 65 : -1;
    if (cyr >= 0) {
        const std::uint8_t *raster = font == ScreenFont::Small   ? glyphs::CyrillicSmall[cyr]
                                     : font == ScreenFont::Large ? glyphs::CyrillicLarge[cyr]
                                     : font == ScreenFont::Tiny  ? glyphs::CyrillicTiny[cyr]
                                                                 : glyphs::CyrillicNormal[cyr];
        return (raster[y * ((size.width + 7) / 8) + x / 8] >> (x % 8)) & 1;
    }
    if (cp < 0x20 || cp > 0x7f)
        cp = '?';
    const auto *raster = font == ScreenFont::Small   ? small_font_bits
                         : font == ScreenFont::Large ? large_font_bits
                         : font == ScreenFont::Tiny  ? tiny_font_bits
                                                     : normal_font_bits;
    const int index = int(cp - 0x20), column = index % 16, row = index / 16;
    const int charBytes = (size.width + 7) / 8;
    const int address = ((row * size.height + y) * 16 + column) * charBytes + x / 8;
    return (raster[address] >> (x % 8)) & 1;
}

void dimensions(int w, int h) {
    if (w < 0 || h < 0 || w > 2000000 || h > 2000000)
        throw std::invalid_argument("Screen shape dimensions must be between 0 and 2000000");
}

// Clip before Bresenham so even a line between distant coordinates is bounded.
bool clipLine(int &x1, int &y1, int &x2, int &y2) {
    double ax = x1, ay = y1, bx = x2, by = y2;
    auto code = [](double x, double y) {
        return (x < 0 ? 1 : 0) | (x > Width - 1 ? 2 : 0) | (y < 0 ? 4 : 0) | (y > Height - 1 ? 8 : 0);
    };
    for (int n = 0; n < 12; ++n) {
        int a = code(ax, ay), b = code(bx, by);
        if (!(a | b)) {
            x1 = int(::lround(ax));
            y1 = int(::lround(ay));
            x2 = int(::lround(bx));
            y2 = int(::lround(by));
            return true;
        }
        if (a & b)
            return false;
        int out = a ? a : b;
        double x = 0, y = 0;
        if (out & 8) {
            y = Height - 1;
            x = ax + (bx - ax) * (y - ay) / (by - ay);
        } else if (out & 4) {
            y = 0;
            x = ax + (bx - ax) * (y - ay) / (by - ay);
        } else if (out & 2) {
            x = Width - 1;
            y = ay + (by - ay) * (x - ax) / (bx - ax);
        } else {
            x = 0;
            y = ay + (by - ay) * (x - ax) / (bx - ax);
        }
        if (out == a) {
            ax = x;
            ay = y;
        } else {
            bx = x;
            by = y;
        }
    }
    return false;
}

std::uint16_t u16(const std::vector<std::uint8_t> &v, std::size_t p) {
    return std::uint16_t(v.at(p)) | (std::uint16_t(v.at(p + 1)) << 8);
}

std::uint32_t u32(const std::vector<std::uint8_t> &v, std::size_t p) {
    return std::uint32_t(u16(v, p)) | (std::uint32_t(u16(v, p + 2)) << 16);
}

Bitmap bitmapFrom(const std::vector<std::uint8_t> &data) {
    if (data.size() < 2)
        throw std::runtime_error("Image file is empty or truncated");
    Bitmap image;
    if (data.size() >= 8 && std::string(reinterpret_cast<const char *>(data.data()), 4) == "EV3I") {
        image.width = u16(data, 4);
        image.height = u16(data, 6);
        if (image.width < 1 || image.height < 1 || image.width > 4096 || image.height > 4096)
            throw std::runtime_error("Invalid EV3 image dimensions");
        const std::size_t length = std::size_t((image.width + 7) / 8) * image.height;
        if (data.size() != 8 + length)
            throw std::runtime_error("Truncated EV3 image data");
        image.bytes.assign(data.begin() + 8, data.end());
        return image;
    }
    if (data[0] == 'B' && data[1] == 'M') {
        if (data.size() < 54 || u32(data, 14) < 40)
            throw std::runtime_error("Unsupported BMP header");
        const auto width = static_cast<std::int32_t>(u32(data, 18)),
                   signedHeight = static_cast<std::int32_t>(u32(data, 22));
        if (width < 1 || width > 4096 || signedHeight == 0 || signedHeight < -4096 || signedHeight > 4096 ||
            u16(data, 26) != 1)
            throw std::runtime_error("Invalid BMP dimensions");
        const int bpp = u16(data, 28);
        if ((bpp != 1 && bpp != 8 && bpp != 24 && bpp != 32) || u32(data, 30) != 0)
            throw std::runtime_error("BMP must use uncompressed 1, 8, 24 or 32-bit pixels");
        image.width = width;
        image.height = std::abs(signedHeight);
        const std::size_t offset = u32(data, 10), row = std::size_t((width * bpp + 31) / 32) * 4;
        if (offset > data.size() || row * image.height > data.size() - offset)
            throw std::runtime_error("Truncated BMP pixel data");
        image.bytes.assign(std::size_t((width + 7) / 8) * image.height, 0);
        const std::size_t palette = 14 + u32(data, 14);
        auto dark = [&](std::size_t p) {
            if (p + 2 >= data.size())
                throw std::runtime_error("Truncated BMP palette");
            return 77 * data[p + 2] + 150 * data[p + 1] + 29 * data[p] < 128 * 256;
        };
        for (int y = 0; y < image.height; ++y)
            for (int x = 0; x < image.width; ++x) {
                const std::size_t p = offset + row * (signedHeight > 0 ? image.height - 1 - y : y);
                bool black = false;
                if (bpp == 1)
                    black = dark(palette + 4 * ((data[p + x / 8] >> (7 - x % 8)) & 1));
                else if (bpp == 8)
                    black = dark(palette + 4 * data[p + x]);
                else
                    black = dark(p + std::size_t(x) * (bpp / 8));
                if (black)
                    image.bytes[std::size_t(y) * ((width + 7) / 8) + x / 8] |= std::uint8_t(1u << (x % 8));
            }
        return image;
    }
    if (data[0] == 'P' && (data[1] == '1' || data[1] == '4')) {
        std::size_t pos = 2;
        auto token = [&]() {
            std::string value;
            for (;;) {
                while (pos < data.size() &&
                       (data[pos] == ' ' || data[pos] == '\r' || data[pos] == '\n' || data[pos] == '\t'))
                    ++pos;
                if (pos < data.size() && data[pos] == '#') {
                    while (pos < data.size() && data[pos] != '\n')
                        ++pos;
                    continue;
                }
                break;
            }
            while (pos < data.size() && data[pos] != ' ' && data[pos] != '\r' && data[pos] != '\n' &&
                   data[pos] != '\t' && data[pos] != '#')
                value += char(data[pos++]);
            return value;
        };
        const auto ws = token(), hs = token();
        try {
            image.width = std::stoi(ws);
            image.height = std::stoi(hs);
        } catch (...) {
            throw std::runtime_error("Invalid PBM header");
        }
        if (image.width < 1 || image.height < 1 || image.width > 4096 || image.height > 4096)
            throw std::runtime_error("Invalid PBM dimensions");
        const int stride = (image.width + 7) / 8;
        image.bytes.assign(std::size_t(stride) * image.height, 0);
        if (data[1] == '1')
            for (int y = 0; y < image.height; ++y)
                for (int x = 0; x < image.width; ++x) {
                    const auto v = token();
                    if (v != "0" && v != "1")
                        throw std::runtime_error("Truncated PBM pixels");
                    if (v == "1")
                        image.bytes[std::size_t(y) * stride + x / 8] |= std::uint8_t(1u << (x % 8));
                }
        else {
            if (pos >= data.size())
                throw std::runtime_error("Truncated PBM pixels");
            if (data[pos] == '\r' && pos + 1 < data.size() && data[pos + 1] == '\n')
                pos += 2;
            else
                ++pos;
            if (data.size() - pos < std::size_t(stride) * image.height)
                throw std::runtime_error("Truncated PBM pixels");
            for (int y = 0; y < image.height; ++y)
                for (int x = 0; x < image.width; ++x)
                    if ((data[pos + std::size_t(y) * stride + x / 8] >> (7 - x % 8)) & 1)
                        image.bytes[std::size_t(y) * stride + x / 8] |= std::uint8_t(1u << (x % 8));
        }
        return image;
    }
    throw std::runtime_error(
        "Unsupported image format; add PNG/JPEG as a project asset or use uncompressed BMP/PBM");
}
} // namespace

FontSize fontSize(ScreenFont font) {
    switch (font) {
    case ScreenFont::Normal:
        return {8, 9};
    case ScreenFont::Small:
        return {8, 8};
    case ScreenFont::Large:
        return {16, 16};
    case ScreenFont::Tiny:
        return {5, 7};
    }
    throw std::invalid_argument("Unknown screen font");
}

bool Bitmap::pixel(int x, int y) const {
    if (x < 0 || y < 0 || x >= width || y >= height || width < 0)
        return false;
    const auto index = std::size_t(y) * ((width + 7) / 8) + x / 8;
    return index < bytes.size() && ((bytes[index] >> (x % 8)) & 1);
}

Bitmap Bitmap::load(const std::string &path) {
    if (path.empty() || path.find('\0') != std::string::npos)
        throw std::invalid_argument("Image path must be nonempty and contain no null bytes");
    std::vector<std::string> paths{path, path + ".ev3img"};
    const auto assets = ev3studio::detail::EnvironmentUtf8("EV3STUDIO_ASSET_DIR");
    if (!assets.empty()) {
        paths.push_back(assets + "/" + path + ".ev3img");
        paths.push_back(assets + "/" + path);
    }
    std::string error = "Image not found: " + path;
    for (const auto &file : paths) {
        std::unique_ptr<std::FILE, decltype(&std::fclose)> in(ev3studio::detail::OpenFileUtf8(file, "rb"),
                                                              &std::fclose);
        if (!in)
            continue;
        if (std::fseek(in.get(), 0, SEEK_END) != 0) {
            error = "Cannot seek image: " + file;
            continue;
        }
        const long length = std::ftell(in.get());
        if (length < 0 || length > 16 * 1024 * 1024) {
            error = "Image file exceeds 16 MiB";
            continue;
        }
        std::rewind(in.get());
        std::vector<std::uint8_t> data(static_cast<std::size_t>(length));
        if (!data.empty() && std::fread(data.data(), 1, data.size(), in.get()) != data.size()) {
            error = "Cannot read image: " + file;
            continue;
        }
        try {
            return bitmapFrom(data);
        } catch (const std::exception &e) {
            error = e.what();
        }
    }
    throw std::runtime_error(error);
}

std::string Framebuffer::hex() const {
    static const char digits[] = "0123456789abcdef";
    std::string result;
    result.reserve(ByteCount * 2);
    for (auto p : pixels_) {
        result += digits[p >> 4];
        result += digits[p & 15];
    }
    return result;
}

bool Framebuffer::fromHex(const std::string &value) {
    if (value.size() != ByteCount * 2)
        return false;
    auto next = pixels_;
    for (int i = 0; i < ByteCount; ++i) {
        int a = nibble(value[std::size_t(i) * 2]), b = nibble(value[std::size_t(i) * 2 + 1]);
        if (a < 0 || b < 0)
            return false;
        next[i] = std::uint8_t(a * 16 + b);
    }
    for (int y = 0; y < Height; ++y)
        next[y * Stride + Stride - 1] &= 3;
    pixels_ = next;
    return true;
}

void Framebuffer::clear(bool black) {
    pixels_.fill(black ? 255 : 0);
    if (black)
        for (int y = 0; y < Height; ++y)
            pixels_[y * Stride + Stride - 1] = 3;
}

bool Framebuffer::pixel(int x, int y) const {
    return x >= 0 && y >= 0 && x < Width && y < Height && (pixels_[y * Stride + x / 8] >> (x % 8) & 1);
}

void Framebuffer::pixel(int x, int y, Ink ink) {
    if (x < 0 || y < 0 || x >= Width || y >= Height)
        return;
    auto &b = pixels_[y * Stride + x / 8];
    const auto mask = std::uint8_t(1u << (x % 8));
    if (ink == Ink::Black)
        b |= mask;
    else if (ink == Ink::White)
        b &= std::uint8_t(~mask);
    else
        b ^= mask;
}

void Framebuffer::line(int x1, int y1, int x2, int y2, Ink ink) {
    if (!clipLine(x1, y1, x2, y2))
        return;
    int dx = std::abs(x2 - x1), sx = x1 < x2 ? 1 : -1, dy = -std::abs(y2 - y1), sy = y1 < y2 ? 1 : -1,
        err = dx + dy;
    for (;;) {
        pixel(x1, y1, ink);
        if (x1 == x2 && y1 == y2)
            break;
        int twice = 2 * err;
        if (twice >= dy) {
            err += dy;
            x1 += sx;
        }
        if (twice <= dx) {
            err += dx;
            y1 += sy;
        }
    }
}

void Framebuffer::rectangle(int x, int y, int width, int height, bool filled, Ink ink) {
    dimensions(width, height);
    if (!width || !height)
        return;
    const long long right = static_cast<long long>(x) + width - 1,
                    bottom = static_cast<long long>(y) + height - 1;
    int left = int(std::max<long long>(0, x)), top = int(std::max<long long>(0, y)),
        r = int(std::min<long long>(Width - 1, right)), b = int(std::min<long long>(Height - 1, bottom));
    for (int py = top; py <= b; ++py)
        for (int px = left; px <= r; ++px)
            if (filled || px == x || px == right || py == y || py == bottom)
                pixel(px, py, ink);
}

void Framebuffer::ellipse(int x, int y, int width, int height, bool filled, Ink ink) {
    dimensions(width, height);
    if (!width || !height)
        return;
    if (width <= 2 || height <= 2) {
        rectangle(x, y, width, height, true, ink);
        return;
    }
    const double rx = (width - 1) / 2., ry = (height - 1) / 2., cx = x + rx, cy = y + ry;
    auto inside = [&](double px, double py) {
        const double a = (px - cx) / rx, b = (py - cy) / ry;
        return a * a + b * b <= 1.00000001;
    };
    const int left = int(std::max<long long>(0, x)), top = int(std::max<long long>(0, y)),
              right = int(std::min<long long>(Width - 1, static_cast<long long>(x) + width - 1)),
              bottom = int(std::min<long long>(Height - 1, static_cast<long long>(y) + height - 1));
    for (int py = top; py <= bottom; ++py)
        for (int px = left; px <= right; ++px)
            if (inside(px, py) && (filled || !inside(px - 1, py) || !inside(px + 1, py) ||
                                   !inside(px, py - 1) || !inside(px, py + 1)))
                pixel(px, py, ink);
}

void Framebuffer::text(int x, int y, const std::string &utf8, ScreenFont font, bool inverse) {
    if (x < -1000000 || x > 1000000 || y < -1000000 || y > 1000000)
        throw std::invalid_argument("Text coordinates are too large");
    const auto size = fontSize(font);
    const int advance = size.width + (font == ScreenFont::Tiny ? 1 : 0);
    const int start = x;
    for (auto cp : decode(utf8)) {
        if (cp == '\n') {
            x = start;
            y += size.height + (font == ScreenFont::Large ? 0 : 1);
            continue;
        }
        if (cp == '\r')
            continue;
        if (cp == '\t') {
            x += advance * 4;
            continue;
        }
        for (int py = 0; py < size.height; ++py)
            for (int px = 0; px < advance; ++px)
                pixel(x + px, y + py,
                      (px < size.width && glyphPixel(cp, font, px, py)) != inverse ? Ink::Black : Ink::White);
        if (x > std::numeric_limits<int>::max() - advance)
            break;
        x += advance;
    }
}

int Framebuffer::textWidth(const std::string &utf8, ScreenFont font) const {
    const auto size = fontSize(font);
    const int advance = size.width + (font == ScreenFont::Tiny ? 1 : 0);
    int longest = 0, current = 0;
    for (auto cp : decode(utf8)) {
        if (cp == '\n') {
            longest = std::max(longest, current);
            current = 0;
        } else if (cp != '\r')
            current += advance * (cp == '\t' ? 4 : 1);
        if (current > 1000000)
            break;
    }
    return std::max(longest, current);
}

void Framebuffer::scroll(int count) {
    if (count >= Height || count <= -Height) {
        clear();
        return;
    }
    const auto before = pixels_;
    clear();
    for (int y = 0; y < Height; ++y) {
        const int source = y + count;
        if (source >= 0 && source < Height)
            std::copy_n(before.begin() + source * Stride, Stride, pixels_.begin() + y * Stride);
    }
}

void Framebuffer::image(int x, int y, const Bitmap &bitmap, bool inverse) {
    if (x < -1000000 || x > 1000000 || y < -1000000 || y > 1000000)
        throw std::invalid_argument("Image coordinates are too large");
    for (int py = std::max(0, -y); py < bitmap.height && static_cast<long long>(y) + py < Height; ++py)
        for (int px = std::max(0, -x); px < bitmap.width && static_cast<long long>(x) + px < Width; ++px)
            pixel(x + px, y + py, bitmap.pixel(px, py) != inverse ? Ink::Black : Ink::White);
}

void Framebuffer::icon(int x, int y, ScreenIcon value, int size) {
    if (x < -1000000 || x > 1000000 || y < -1000000 || y > 1000000)
        throw std::invalid_argument("Icon coordinates are too large");
    if (size < 8 || size > 128)
        throw std::invalid_argument("Icon size must be 8..128");
    const int c = x + size / 2, d = y + size / 2, m = std::max(1, size / 8);
    switch (value) {
    case ScreenIcon::Check:
        line(x + m, d, c - m, y + size - m - 1);
        line(c - m, y + size - m - 1, x + size - m - 1, y + m);
        break;
    case ScreenIcon::Cross:
    case ScreenIcon::Error:
        line(x + m, y + m, x + size - m - 1, y + size - m - 1);
        line(x + size - m - 1, y + m, x + m, y + size - m - 1);
        if (value == ScreenIcon::Error)
            ellipse(x, y, size, size, false);
        break;
    case ScreenIcon::ArrowUp:
        line(c, y + m, c, y + size - m - 1);
        line(c, y + m, x + m, d);
        line(c, y + m, x + size - m - 1, d);
        break;
    case ScreenIcon::ArrowDown:
        line(c, y + m, c, y + size - m - 1);
        line(c, y + size - m - 1, x + m, d);
        line(c, y + size - m - 1, x + size - m - 1, d);
        break;
    case ScreenIcon::ArrowLeft:
        line(x + m, d, x + size - m - 1, d);
        line(x + m, d, c, y + m);
        line(x + m, d, c, y + size - m - 1);
        break;
    case ScreenIcon::ArrowRight:
        line(x + m, d, x + size - m - 1, d);
        line(x + size - m - 1, d, c, y + m);
        line(x + size - m - 1, d, c, y + size - m - 1);
        break;
    case ScreenIcon::Heart:
        for (int py = 0; py < size; ++py)
            for (int px = 0; px < size; ++px) {
                double a = (px - size / 2.) / (size * .46), b = -(py - size * .43) / (size * .46);
                double q = a * a + b * b - 1;
                if (q * q * q - a * a * b * b * b <= 0)
                    pixel(x + px, y + py, Ink::Black);
            }
        break;
    case ScreenIcon::Robot:
        rectangle(x + m, y + size / 4, size - 2 * m, size * 5 / 8, false);
        rectangle(x + size / 4, y + size / 2, m, m, true);
        rectangle(x + size * 3 / 4 - m, y + size / 2, m, m, true);
        line(c, y, c, y + size / 4);
        line(x + size / 3, y + size * 3 / 4, x + size * 2 / 3, y + size * 3 / 4);
        break;
    case ScreenIcon::Warning:
        line(c, y, x, y + size - 1);
        line(x, y + size - 1, x + size - 1, y + size - 1);
        line(x + size - 1, y + size - 1, c, y);
        line(c, y + size / 3, c, y + size * 2 / 3);
        pixel(c, y + size * 4 / 5, Ink::Black);
        break;
    case ScreenIcon::Info:
        ellipse(x, y, size, size, false);
        line(c, y + size * 2 / 5, c, y + size * 3 / 4);
        pixel(c, y + size / 4, Ink::Black);
        break;
    case ScreenIcon::Question:
        ellipse(x + m, y, size - 2 * m, size * 2 / 3, false);
        rectangle(x + m, d, size / 2, size / 3, true, Ink::White);
        line(c, y + size / 2, c, y + size * 3 / 4);
        pixel(c, y + size - 1, Ink::Black);
        break;
    default:
        throw std::invalid_argument("Unknown screen icon");
    }
}
} // namespace display
} // namespace ev3studio
