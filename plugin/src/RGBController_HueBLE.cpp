/*---------------------------------------------------------*\
| RGBController_HueBLE.cpp                                  |
|                                                           |
|   OpenRGB adapter for one Philips Hue BLE bulb            |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

#include "RGBController_HueBLE.h"
#include "HueBLEDevice.h"
#include "HueColour.h"

#include <algorithm>

RGBController_HueBLE::RGBController_HueBLE(HueBLEDevice* device)
    : m_device(device)
{
    name          = m_device->name().toStdString();
    if(name.empty())
    {
        name = m_device->redactedId().toStdString();
    }
    vendor        = "Philips";
    description   = "Philips Hue BLE light";
    version       = "";
    serial        = m_device->redactedId().toStdString();
    location      = "BLE";
    type          = DEVICE_TYPE_LIGHT;
    flags         = CONTROLLER_FLAG_VIRTUAL;

    mode new_mode;

    new_mode.name             = "Direct";
    new_mode.value            = 0;
    new_mode.flags            = MODE_FLAG_HAS_PER_LED_COLOR;
    new_mode.color_mode       = MODE_COLORS_PER_LED;

    modes.push_back(new_mode);

    // OpenRGB has no colour-temperature control; the speed slider's range is
    // the only controller-supplied numeric range available, and its label is
    // fixed in OpenRGB's .ui, so the slider is repurposed as warm/cool.
    // MODE_COLORS_NONE is what makes the colour picker inert for this mode.
    mode white_mode;

    white_mode.name             = "White (Speed = Temperature)";
    white_mode.value            = 1;
    white_mode.flags            = MODE_FLAG_HAS_SPEED | MODE_FLAG_HAS_BRIGHTNESS;
    white_mode.color_mode       = MODE_COLORS_NONE;
    white_mode.speed_min        = 153;   // coolest
    white_mode.speed_max        = 500;   // warmest
    white_mode.speed            = 307;   // a warm white, roughly mid-range
    white_mode.brightness_min   = 1;
    white_mode.brightness_max   = 254;
    white_mode.brightness       = 200;

    modes.push_back(white_mode);

    // The bulb animates these itself: one write and the firmware runs the
    // effect, so they cost no ongoing BLE traffic. The ids are the firmware's
    // own and are NOT contiguous. The effect frame carries an xy colour, so
    // each mode exposes one mode-specific colour as the effect's base tint;
    // whether a given effect honours it is the firmware's decision.
    static const struct { const char* name; int value; } effect_table[] =
    {
        { "Candle",     0x01 },
        { "Fireplace",  0x02 },
        { "Prism",      0x03 },
        { "Sparkle",    0x0A },
        { "Opal",       0x0B },
        { "Glisten",    0x0C },
        { "Underwater", 0x0E },
        { "Cosmos",     0x0F },
        { "Sunbeam",    0x10 },
        { "Enchant",    0x11 },
    };

    for(unsigned int i = 0; i < (sizeof(effect_table) / sizeof(effect_table[0])); i++)
    {
        mode effect_mode;

        effect_mode.name             = effect_table[i].name;
        effect_mode.value            = effect_table[i].value;
        effect_mode.flags            = MODE_FLAG_HAS_SPEED | MODE_FLAG_HAS_BRIGHTNESS | MODE_FLAG_HAS_MODE_SPECIFIC_COLOR;
        effect_mode.color_mode       = MODE_COLORS_MODE_SPECIFIC;
        effect_mode.colors_min       = 1;
        effect_mode.colors_max       = 1;
        effect_mode.speed_min        = 1;
        effect_mode.speed_max        = 254;
        effect_mode.speed            = 128;
        effect_mode.brightness_min   = 1;
        effect_mode.brightness_max   = 254;
        effect_mode.brightness       = 200;
        effect_mode.colors.resize(1);
        effect_mode.colors[0]        = ToRGBColor(255, 255, 255);

        modes.push_back(effect_mode);
    }

    active_mode = 0;

    SetupZones();
}

// The base ~RGBController() joins this controller's update thread, but it runs
// AFTER this body. So set the shutdown flag to stop new BLE work starting, then
// take the mutex, which blocks until any in-flight write has finished. Do NOT
// delete m_device — ownership belongs to the plugin.
RGBController_HueBLE::~RGBController_HueBLE()
{
    m_shutdown = true;

    std::lock_guard<std::mutex> lock(m_device_mutex);

    if(m_device != nullptr)
    {
        m_device->disconnectFromBulb();
        m_device = nullptr;
    }
}

void RGBController_HueBLE::SetupZones()
{
    zone new_zone;

    new_zone.name         = "Hue Bulb";
    new_zone.type         = ZONE_TYPE_SINGLE;
    new_zone.leds_min     = 1;
    new_zone.leds_max     = 1;
    new_zone.leds_count   = 1;
    new_zone.matrix_map   = NULL;

    zones.push_back(new_zone);

    led new_led;

    new_led.name = "Hue Bulb";

    leds.push_back(new_led);

    SetupColors();
}

void RGBController_HueBLE::ResizeZone(int /*zone*/, int /*new_size*/)
{
}

// Runs on this controller's own update thread; the blocking BLE write stalls
// only this bulb.
void RGBController_HueBLE::DeviceUpdateLEDs()
{
    if(m_shutdown)
    {
        return;
    }

    std::lock_guard<std::mutex> lock(m_device_mutex);

    sendColourLocked();
}

// Caller must already hold m_device_mutex. Split out so DeviceUpdateMode() can
// reach it without taking the non-recursive mutex a second time.
void RGBController_HueBLE::sendColourLocked()
{
    // Per-LED colour only means anything in Direct mode. In White mode the bulb
    // is in colour-temperature mode and an xy write would silently knock it out.
    if(active_mode != 0)
    {
        return;
    }

    if(m_device == nullptr || colors.size() == 0)
    {
        return;
    }

    unsigned char r = RGBGetRValue(colors[0]);
    unsigned char g = RGBGetGValue(colors[0]);
    unsigned char b = RGBGetBValue(colors[0]);

    HueTarget target = RGBToHueTarget(r, g, b);

    if(target.off)
    {
        m_device->setPower(false);
    }
    else
    {
        m_device->setColour(target.x, target.y, target.brightness);
    }
}

void RGBController_HueBLE::UpdateZoneLEDs(int /*zone*/)
{
    DeviceUpdateLEDs();
}

void RGBController_HueBLE::UpdateSingleLED(int /*led*/)
{
    DeviceUpdateLEDs();
}

void RGBController_HueBLE::DeviceUpdateMode()
{
    if(m_shutdown)
    {
        return;
    }

    std::lock_guard<std::mutex> lock(m_device_mutex);

    if(m_device == nullptr)
    {
        return;
    }

    // Guard the index: everything below reads modes[active_mode].
    if(active_mode < 0 || (size_t)active_mode >= modes.size())
    {
        return;
    }

    if(active_mode == 0)
    {
        // Switching back to Direct must re-send the xy frame, because that
        // write is what moves the bulb out of white or effect mode.
        sendColourLocked();
        return;
    }

    if(active_mode == 1)
    {
        // White mode: drive the colour-temperature setting from the slider.
        int mireds     = std::min(500, std::max(153, static_cast<int>(modes[1].speed)));
        int brightness = std::min(254, std::max(1,   static_cast<int>(modes[1].brightness)));

        m_device->setTemperature(mireds, brightness);
        return;
    }

    // A firmware effect. modes[n].value holds the effect byte.
    int   effect_id  = modes[active_mode].value;
    int   speed      = std::min(254, std::max(1, static_cast<int>(modes[active_mode].speed)));
    int   brightness = std::min(254, std::max(1, static_cast<int>(modes[active_mode].brightness)));

    // The effect frame always carries an xy pair. Use the mode-specific colour
    // as the base tint, falling back to D65 white when it is unset or black,
    // since RGBToHueTarget reports black as "off" with no usable coordinates.
    double x = 0.3127;
    double y = 0.3290;

    if(modes[active_mode].colors.size() > 0)
    {
        HueTarget tint = RGBToHueTarget(RGBGetRValue(modes[active_mode].colors[0]),
                                        RGBGetGValue(modes[active_mode].colors[0]),
                                        RGBGetBValue(modes[active_mode].colors[0]));

        if(!tint.off)
        {
            x = tint.x;
            y = tint.y;
        }
    }

    m_device->setEffect(effect_id, speed, x, y, brightness);
}
