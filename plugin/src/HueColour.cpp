/*---------------------------------------------------------*\
| HueColour.cpp                                             |
|                                                           |
|   sRGB -> CIE 1931 xy conversion for Hue BLE bulbs,       |
|   a direct port of rgb_to_target() in sync.py             |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

#include "HueColour.h"

#include <algorithm>
#include <cmath>

namespace
{
    static double linearChannel(unsigned char value)
    {
        double normalized = value / 255.0;
        if(normalized <= 0.04045)
        {
            return normalized / 12.92;
        }
        return std::pow((normalized + 0.055) / 1.055, 2.4);
    }

    static double roundTo6(double value)
    {
        return std::round(value * 1000000.0) / 1000000.0;
    }
}

HueTarget RGBToHueTarget(unsigned char r, unsigned char g, unsigned char b,
                         double brightness_scale)
{
    // Load-bearing: black is the only input whose XYZ sum is zero, so
    // returning here is what makes the x / total division below unreachable
    // with total == 0, i.e. what prevents a 0/0 NaN. Do not delete.
    if(r == 0 && g == 0 && b == 0)
    {
        return HueTarget{0.0, 0.0, 0, true};
    }

    double red_linear   = linearChannel(r);
    double green_linear = linearChannel(g);
    double blue_linear  = linearChannel(b);

    double x = 0.4124564 * red_linear + 0.3575761 * green_linear + 0.1804375 * blue_linear;
    double y = 0.2126729 * red_linear + 0.7151522 * green_linear + 0.0721750 * blue_linear;
    double z = 0.0193339 * red_linear + 0.1191920 * green_linear + 0.9503041 * blue_linear;
    double total = x + y + z;

    int max_channel = std::max(static_cast<int>(r), std::max(static_cast<int>(g), static_cast<int>(b)));
    int brightness = std::max(1, std::min(254, static_cast<int>(max_channel * brightness_scale)));

    return HueTarget{roundTo6(x / total), roundTo6(y / total), brightness, false};
}
