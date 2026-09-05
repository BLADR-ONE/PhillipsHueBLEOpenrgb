/*---------------------------------------------------------*\
| RGBController_HueBLE.cpp                                  |
|                                                           |
|   OpenRGB adapter for one Philips Hue BLE bulb            |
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

    if(active_mode == 1)
    {
        // White mode: drive the colour-temperature setting from the slider.
        int mireds     = std::min(500, std::max(153, static_cast<int>(modes[1].speed)));
        int brightness = std::min(254, std::max(1,   static_cast<int>(modes[1].brightness)));

        m_device->setTemperature(mireds, brightness);
    }
    else
    {
        // Switching back to Direct must re-send the xy frame, because that
        // write is what moves the bulb out of white mode.
        sendColourLocked();
    }
}
