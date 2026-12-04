#include "screen.h"
#include "ui/BrickWidget.h"
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QTemporaryDir>
#include <algorithm>
#include <array>
#include <deque>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {
int checks = 0, failures = 0, framesSent = 0;
bool cancelled = false;
std::deque<int> buttonStates;
ev3studio::display::Framebuffer transmitted;

void check(bool condition, const char *description) {
    ++checks;
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << description << '\n';
    }
}

template <class F> bool throws(F f) {
    try {
        f();
        return false;
    } catch (const std::exception &) {
        return true;
    }
}

int count(const ev3studio::display::Framebuffer &f) {
    int n = 0;
    for (int y = 0; y < 128; ++y)
        for (int x = 0; x < 178; ++x)
            n += f.pixel(x, y);
    return n;
}

void write(const QString &path, const std::vector<std::uint8_t> &data) {
    QFile out(path);
    check(out.open(QIODevice::WriteOnly), "image fixture opens");
    check(out.write(reinterpret_cast<const char *>(data.data()), qint64(data.size())) == qint64(data.size()),
          "image fixture writes");
}

void put16(std::vector<std::uint8_t> &data, int pos, std::uint16_t value) {
    data[pos] = value & 255;
    data[pos + 1] = value >> 8;
}

void put32(std::vector<std::uint8_t> &data, int pos, std::uint32_t value) {
    put16(data, pos, std::uint16_t(value));
    put16(data, pos + 2, std::uint16_t(value >> 16));
}

std::vector<std::uint8_t> bmp(int bpp, bool topDown = false) {
    int palette = bpp == 1 ? 8 : bpp == 8 ? 1024 : 0;
    int row = ((2 * bpp + 31) / 32) * 4, offset = 54 + palette;
    std::vector<std::uint8_t> data(std::size_t(offset + 2 * row), 0);
    data[0] = 'B';
    data[1] = 'M';
    put32(data, 2, std::uint32_t(data.size()));
    put32(data, 10, offset);
    put32(data, 14, 40);
    put32(data, 18, 2);
    put32(data, 22, topDown ? std::uint32_t(-2) : 2);
    put16(data, 26, 1);
    put16(data, 28, std::uint16_t(bpp));
    if (palette) {
        for (int i = 0; i < (bpp == 1 ? 2 : 256); ++i) {
            auto color = bpp == 1 ? (i == 0 ? 0 : 255) : i;
            data[54 + 4 * i] = data[55 + 4 * i] = data[56 + 4 * i] = std::uint8_t(color);
        }
    }
    for (int y = 0; y < 2; ++y)
        for (int x = 0; x < 2; ++x) {
            int py = topDown ? y : 1 - y, p = offset + row * py;
            bool white = x != y;
            if (bpp == 1) {
                if (white)
                    data[p] |= std::uint8_t(1 << (7 - x));
            } else if (bpp == 8)
                data[p + x] = white ? 255 : 0;
            else {
                int k = p + x * (bpp / 8);
                data[k] = data[k + 1] = data[k + 2] = white ? 255 : 0;
                if (bpp == 32)
                    data[k + 3] = 255;
            }
        }
    return data;
}
} // namespace

namespace ev3studio {
namespace detail {
std::string Request(const std::string &op, const std::initializer_list<std::string> &args) {
    if (op == "buttons") {
        int value = buttonStates.empty() ? 0 : buttonStates.front();
        if (!buttonStates.empty())
            buttonStates.pop_front();
        return std::to_string(value);
    }
    check(op == "screen_frame", "screen API uses its framebuffer protocol");
    check(args.size() == 1, "screen frame has exactly one payload");
    if (args.size() == 1)
        check(transmitted.fromHex(*args.begin()), "protocol payload is a valid complete native frame");
    ++framesSent;
    return {};
}

void CheckCancelled() {
    if (cancelled)
        throw std::runtime_error("cancelled");
}
} // namespace detail
} // namespace ev3studio

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    using namespace ev3studio::display;
    Framebuffer f;
    check(GetScreenSize().width == 178 && GetScreenSize().height == 128, "native display dimensions");
    check(f.bytes().size() == 2944 && count(f) == 0, "packed framebuffer starts blank");
    for (auto p : std::array<std::array<int, 2>, 4>{{{{0, 0}}, {{177, 0}}, {{0, 127}}, {{177, 127}}}})
        f.pixel(p[0], p[1], Ink::Black);
    check(f.bytes()[0] == 1 && f.bytes()[22] == 2 && f.bytes()[127 * 23] == 1 && f.bytes().back() == 2,
          "corner bits are LSB first and top down");
    Framebuffer round;
    check(round.fromHex(f.hex()) && round.hex() == f.hex(), "complete frame round trip");
    auto original = round.hex();
    check(!round.fromHex("bad") && round.hex() == original,
          "truncated frame never partially overwrites state");
    auto bad = original;
    bad[47] = 'x';
    check(!round.fromHex(bad) && round.hex() == original, "invalid hex never partially overwrites state");
    round.clear(true);
    check(count(round) == 178 * 128, "black fill covers only active pixels");
    for (int y = 0; y < 128; ++y)
        check(round.bytes()[y * 23 + 22] == 3, "padding bits stay white");
    f.clear();
    f.line(-1000000000, 64, 1000000000, 64);
    check(count(f) == 178 && f.pixel(0, 64) && f.pixel(177, 64), "distant line clips before rasterization");
    f.line(-20, -20, -10, -10);
    check(count(f) == 178, "outside line is discarded");
    f.line(0, 64, 177, 64, Ink::Invert);
    check(count(f) == 0, "line inversion erases the same pixels once");
    f.line(177, 127, 0, 0);
    check(f.pixel(0, 0) && f.pixel(177, 127), "reversed diagonal includes both endpoints");
    original = f.hex();
    f.line(177, 127, 0, 0, Ink::Invert);
    f.line(177, 127, 0, 0, Ink::Invert);
    check(f.hex() == original, "double XOR restores complete diagonal");
    f.clear();
    f.rectangle(3, 4, 10, 20, true);
    check(count(f) == 200, "filled rectangle uses width/height and exact area");
    f.rectangle(3, 4, 10, 20, true, Ink::Invert);
    check(count(f) == 0, "inverted rectangle does not double-toggle corners");
    f.rectangle(0, 0, 10, 10, false);
    check(count(f) == 36 && f.pixel(0, 0) && !f.pixel(4, 4),
          "outline rectangle includes corners without filling interior");
    check(throws([&] { f.rectangle(0, 0, -1, 1, true); }), "negative dimensions rejected");
    f.clear();
    f.ellipse(7, 5, 21, 15, true);
    check(f.pixel(17, 12) && !f.pixel(7, 5), "filled ellipse has curved corners");
    for (int y = 5; y < 20; ++y)
        for (int x = 7; x < 28; ++x)
            check(f.pixel(x, y) == f.pixel(34 - x, 24 - y), "ellipse reflection symmetry");
    original = f.hex();
    f.ellipse(7, 5, 21, 15, true, Ink::Invert);
    check(count(f) == 0, "filled ellipse inversion changes every interior pixel once");
    f.ellipse(7, 5, 21, 15, false);
    check(!f.pixel(17, 12) && count(f) > 20, "ellipse outline leaves centre clear");
    f.clear();
    f.ellipse(0, 0, 2, 2, true);
    check(count(f) == 4, "subpixel ellipse does not disappear on a two-pixel grid");
    f.clear();
    f.text(0, 0, "ABC", ScreenFont::Normal);
    check(count(f) > 25, "ASCII bitmap glyphs render at top left");
    check(f.textWidth("ABC", ScreenFont::Normal) == 24 && f.textWidth("Привет", ScreenFont::Normal) == 48,
          "UTF8 width counts characters instead of bytes");
    for (auto font : {ScreenFont::Normal, ScreenFont::Small, ScreenFont::Large, ScreenFont::Tiny}) {
        f.clear();
        f.text(0, 0, "ЁёПривет", font);
        check(count(f) > 15, "Cyrillic including Yo renders in every font");
        f.clear();
        f.text(0, 0, "A", font);
        check(count(f) > 5, "every bundled ASCII font has visible glyphs");
    }
    for (auto font : {ScreenFont::Normal, ScreenFont::Small, ScreenFont::Large, ScreenFont::Tiny}) {
        Framebuffer ge, ye;
        ge.text(0, 0, "Г", font);
        ye.text(0, 0, "Е", font);
        check(ge.hex() != ye.hex(), "Cyrillic E cannot lose its middle and bottom bars and become Ge");
        const int scale = font == ScreenFont::Large ? 2 : 1;
        const int ox = font == ScreenFont::Large ? 3 : font == ScreenFont::Tiny ? 0 : 1;
        const int oy = font == ScreenFont::Normal || font == ScreenFont::Large ? 1 : 0;
        check(ye.pixel(ox + 4 * scale, oy) && ye.pixel(ox + 3 * scale, oy + 3 * scale) &&
                  ye.pixel(ox + 4 * scale, oy + 6 * scale),
              "all three uppercase E bars survive in every raster size");
        check(!ge.pixel(ox + 3 * scale, oy + 3 * scale) && !ge.pixel(ox + 4 * scale, oy + 6 * scale),
              "Ge retains its distinct open lower shape");
    }
    f.clear();
    f.text(0, 0, "ПП", ScreenFont::Tiny);
    check(f.pixel(4, 0) && !f.pixel(5, 0) && f.pixel(6, 0),
          "tiny Cyrillic glyphs have a real one-pixel character gap");
    f.clear();
    f.text(0, 0, "A\nB", ScreenFont::Normal);
    check(f.pixel(2, 12) || f.pixel(3, 12) || f.pixel(4, 12),
          "new line changes row without losing Unicode state");
    f.clear();
    f.text(3, 4, "A", ScreenFont::Normal);
    original = f.hex();
    f.text(3, 4, "A", ScreenFont::Normal, true);
    check(count(f) == 8 * 9 - count([&] {
                          Framebuffer g;
                          g.fromHex(original);
                          return g;
                      }()),
          "inverse text complements its complete character cell");
    f.clear();
    f.pixel(0, 5, Ink::Black);
    f.pixel(177, 127, Ink::Black);
    f.scroll(5);
    check(f.pixel(0, 0) && f.pixel(177, 122) && count(f) == 2, "scroll up preserves exact rows");
    f.scroll(-5);
    check(f.pixel(0, 5) && f.pixel(177, 127), "scroll down preserves exact rows");
    f.scroll(128);
    check(count(f) == 0, "whole-screen scroll clears image");
    QTemporaryDir dir;
    check(dir.isValid(), "image fixture directory");
    auto path = dir.path() + "/sample.ev3img";
    write(path, {'E', 'V', '3', 'I', 2, 0, 2, 0, 1, 2});
    auto image = Bitmap::load(path.toStdString());
    check(image.width == 2 && image.height == 2 && image.pixel(0, 0) && image.pixel(1, 1) &&
              !image.pixel(1, 0),
          "EV3I bitmap byte order and orientation");
    f.clear();
    f.image(10, 12, image);
    check(count(f) == 2 && f.pixel(10, 12) && f.pixel(11, 13), "loaded image draws at requested origin");
    for (int bpp : {1, 8, 24, 32})
        for (bool topDown : {false, true}) {
            path = dir.path() + QString("/%1-%2.bmp").arg(bpp).arg(topDown);
            write(path, bmp(bpp, topDown));
            auto image = Bitmap::load(path.toStdString());
            check(image.pixel(0, 0) && image.pixel(1, 1) && !image.pixel(1, 0) && !image.pixel(0, 1),
                  "Windows BMP depth, palette and row orientation");
        }
    path = dir.path() + "/ascii.pbm";
    write(path, {'P', '1', '\n', '#', 'x', '\n', '2', ' ', '2', '\n', '1', ' ', '0', '\n', '0', ' ', '1'});
    image = Bitmap::load(path.toStdString());
    check(image.pixel(0, 0) && image.pixel(1, 1) && !image.pixel(1, 0), "PBM text comments and pixels");
    path = dir.path() + "/binary.pbm";
    write(path, {'P', '4', '\n', '2', ' ', '2', '\n', 0x80, 0x40});
    image = Bitmap::load(path.toStdString());
    check(image.pixel(0, 0) && image.pixel(1, 1) && !image.pixel(1, 0),
          "PBM binary high bits convert to shared low-bit packing");
    path = dir.path() + "/photo.png.ev3img";
    write(path, {'E', 'V', '3', 'I', 2, 0, 2, 0, 1, 2});
    image = Bitmap::load((dir.path() + "/photo.png").toStdString());
    check(image.pixel(1, 1), "converted PNG sidecar resolves without original image file");
    const auto oldEnv = qgetenv("EV3STUDIO_ASSET_DIR");
    qputenv("EV3STUDIO_ASSET_DIR", dir.path().toUtf8());
    image = Bitmap::load("photo.png");
    check(image.pixel(1, 1), "staged asset root resolves relative project image");
    if (oldEnv.isNull())
        qunsetenv("EV3STUDIO_ASSET_DIR");
    else
        qputenv("EV3STUDIO_ASSET_DIR", oldEnv);
    path = dir.path() + "/Проверка.ev3img";
    write(path, {'E', 'V', '3', 'I', 2, 0, 2, 0, 1, 2});
    image = Bitmap::load(path.toUtf8().constData());
    check(image.pixel(0, 0) && image.pixel(1, 1),
          "UTF-8 asset filenames resolve without locale-dependent file APIs");
    check(throws([&] { Bitmap::load((dir.path() + "/missing.bmp").toStdString()); }),
          "missing image is an explicit error");
    path = dir.path() + "/broken.ev3img";
    write(path, {'E', 'V', '3', 'I', 2, 0, 2, 0});
    check(throws([&] { Bitmap::load(path.toStdString()); }), "truncated asset rejected");
    for (int i = 0; i < 12; ++i) {
        f.clear();
        f.icon(4, 4, static_cast<ScreenIcon>(i), 24);
        check(count(f) > 5, "every built-in icon renders meaningful pixels");
    }
    check(throws([&] { f.icon(0, 0, ScreenIcon::Info, 1); }), "invalid icon size rejected");
    framesSent = 0;
    ClearScreen();
    check(framesSent == 1 && count(transmitted) == 0, "public clear sends complete blank frame");
    BeginScreenUpdate();
    BeginScreenUpdate();
    SetPixel(0, 0);
    SetPixel(177, 127);
    DrawLine(0, 127, 177, 0);
    check(framesSent == 1, "nested batch does not show partial drawing");
    EndScreenUpdate();
    check(framesSent == 1, "inner batch end keeps outer transaction");
    EndScreenUpdate();
    check(framesSent == 2 && transmitted.pixel(0, 0) && transmitted.pixel(177, 127),
          "outer batch publishes final native frame once");
    SetScreenAutoUpdate(false);
    ClearScreen();
    ScreenTextLine(0, "value=%d", 42);
    check(framesSent == 2, "automatic update can be disabled");
    UpdateScreen();
    Framebuffer expected;
    expected.text(0, 0, "value=42");
    check(transmitted.hex() == expected.hex(), "formatted line renders exact shared bitmap");
    ScreenTextLine(1, "%s", std::string("Привет"));
    UpdateScreen();
    check(count(transmitted) > count(expected), "formatted std::string uses UTF8 data correctly");
    ClearScreenLine(0);
    UpdateScreen();
    check(!transmitted.pixel(2, 2), "clear line removes previous text");
    SelectFont(ScreenFont::Normal);
    check(throws([] { ScreenTextLine(12, "clipped"); }),
          "line addressing rejects a partially clipped bottom row");
    ScreenTextLine(11, "last full line");
    check(throws([] { EndScreenUpdate(); }), "unbalanced screen batching is an error");
    cancelled = true;
    check(throws([] { GetPixel(0, 0); }), "local pixel operations honour cooperative cancellation");
    cancelled = false;
    SetScreenAutoUpdate(true);
    buttonStates = {0, 8, 0, 2};
    check(ScreenQuestion("Продолжить работу?"), "question supports Cyrillic and right-choice confirmation");
    buttonStates = {0, 32};
    check(!ScreenQuestion("Continue?"), "question can be cancelled with Back");
    // Real widget: every framebuffer corner must stay visible inside the green
    // artwork; this catches rounded-corner clipping and aspect-ratio stretching.
    studio::BrickWidget brick;
    brick.resize(480, 640);
    brick.show();
    QApplication::processEvents();
    QImage blank(brick.size(), QImage::Format_ARGB32_Premultiplied);
    blank.fill(Qt::transparent);
    brick.render(&blank);
    f.clear();
    f.rectangle(0, 0, 178, 128, false);
    f.text(8, 2, "Привет, EV3!", ScreenFont::Normal);
    brick.setSnapshot({{"screenFrame", QString::fromStdString(f.hex())}});
    QApplication::processEvents();
    QImage rendered(brick.size(), QImage::Format_ARGB32_Premultiplied);
    rendered.fill(Qt::transparent);
    brick.render(&rendered);
    int left = rendered.width(), top = rendered.height(), right = -1, bottom = -1, changed = 0;
    for (int y = 0; y < rendered.height(); ++y)
        for (int x = 0; x < rendered.width(); ++x)
            if (blank.pixel(x, y) != rendered.pixel(x, y)) {
                left = std::min(left, x);
                top = std::min(top, y);
                right = std::max(right, x);
                bottom = std::max(bottom, y);
                ++changed;
            }
    check(changed > 200 && left > 0 && top > 0 && right < rendered.width() - 1 &&
              bottom < rendered.height() - 1,
          "complete LCD drawing stays inside artwork");
    check(std::abs(double(right - left + 1) / double(bottom - top + 1) - 178. / 128.) < .03,
          "native screen aspect ratio is preserved");
    check(rendered.pixelColor(left, top).red() < 70 && rendered.pixelColor(right, top).red() < 70 &&
              rendered.pixelColor(left, bottom).red() < 70 && rendered.pixelColor(right, bottom).red() < 70,
          "all four native framebuffer corners survive clipping");
    brick.setSnapshot({{"led", 7}, {"time", 0}});
    QImage pulseLow(brick.size(), QImage::Format_ARGB32_Premultiplied);
    pulseLow.fill(Qt::transparent);
    brick.render(&pulseLow);
    brick.setSnapshot({{"led", 7}, {"time", 750}});
    QImage pulseHigh(brick.size(), QImage::Format_ARGB32_Premultiplied);
    pulseHigh.fill(Qt::transparent);
    brick.render(&pulseHigh);
    check(pulseLow != pulseHigh, "pulsing LED changes brightness smoothly in the brick preview");
    if (argc > 1)
        rendered.save(QString::fromLocal8Bit(argv[1]));
    if (argc > 2) {
        Framebuffer alphabet;
        alphabet.text(0, 0, "АБВГДЕЁЖЗИЙКЛМНОП", ScreenFont::Normal);
        alphabet.text(0, 10, "РСТУФХЦЧШЩЪЫЬЭЮЯ", ScreenFont::Normal);
        alphabet.text(0, 20, "абвгдеёжзийклмноп", ScreenFont::Normal);
        alphabet.text(0, 30, "рстуфхцчшщъыьэюя", ScreenFont::Normal);
        alphabet.text(0, 45, "Привет!", ScreenFont::Large);
        alphabet.text(0, 65, "Г Е г е Ё ё", ScreenFont::Normal);
        alphabet.text(0, 78, "АБВГДЕЁЖЗИЙКЛМНОП", ScreenFont::Tiny);
        alphabet.text(0, 86, "РСТУФХЦЧШЩЪЫЬЭЮЯ", ScreenFont::Tiny);
        alphabet.text(0, 94, "абвгдеёжзийклмноп", ScreenFont::Tiny);
        alphabet.text(0, 102, "рстуфхцчшщъыьэюя", ScreenFont::Tiny);
        alphabet.text(0, 118, "Проверка 123 EV3", ScreenFont::Normal);
        QImage image(178, 128, QImage::Format_RGB32);
        image.fill(Qt::white);
        for (int y = 0; y < 128; ++y)
            for (int x = 0; x < 178; ++x)
                if (alphabet.pixel(x, y))
                    image.setPixelColor(x, y, Qt::black);
        image.scaled(712, 512, Qt::IgnoreAspectRatio, Qt::FastTransformation)
            .save(QString::fromLocal8Bit(argv[2]));
    }
    std::cout << checks - failures << " / " << checks << " screen checks passed\n";
    return failures ? 1 : 0;
}
