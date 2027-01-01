// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

// sRGB -> CIE 1931 xy + Hue brightness.
// Direct port of rgb_to_target() in old/python-bridge/src/hue_openrgb/sync.py, which was
// validated against real hardware. Contains no OpenRGB and no Qt types.

struct HueTarget
{
    double x;           // CIE 1931 x, 0.0..1.0
    double y;           // CIE 1931 y, 0.0..1.0
    int    brightness;  // 0 means "off"; otherwise 1..254
    bool   off;         // true when the source colour is black
};

// r, g, b are 0..255. brightness_scale is normally 1.0.
HueTarget RGBToHueTarget(unsigned char r, unsigned char g, unsigned char b,
                         double brightness_scale = 1.0);
