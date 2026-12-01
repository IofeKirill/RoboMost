#pragma once
#include <algorithm>
#include <array>
#include <cmath>

namespace ev3studio {
// Normalized RGB channels (0..1) to hue in degrees, saturation/value in percent.
inline std::array<double, 3> ColorHSV(double red, double green, double blue) {
    red = std::max(0.0, std::min(1.0, red));
    green = std::max(0.0, std::min(1.0, green));
    blue = std::max(0.0, std::min(1.0, blue));
    const double high = std::max(red, std::max(green, blue));
    const double low = std::min(red, std::min(green, blue));
    const double delta = high - low;
    double hue = 0;
    if (delta > 0) {
        if (high == red)
            hue = 60 * std::fmod((green - blue) / delta, 6.0);
        else if (high == green)
            hue = 60 * ((blue - red) / delta + 2);
        else
            hue = 60 * ((red - green) / delta + 4);
        if (hue < 0)
            hue += 360;
    }
    return {{hue, high > 0 ? delta / high * 100 : 0, high * 100}};
}
} // namespace ev3studio
