/*---------------------------------------------------------*\
| RGBController_HueStub.cpp                                 |
|                                                           |
|   Smoke-test stub controller for the Hue BLE plugin       |
\*---------------------------------------------------------*/

#include <cstdio>
#include "RGBController_HueStub.h"

RGBController_HueStub::RGBController_HueStub()
{
    name          = "Hue BLE Stub";
    vendor        = "Philips";
    description   = "Hue BLE stub controller";
    version       = "0.1";
    serial        = "stub-0001";
    location      = "BLE";
    type          = DEVICE_TYPE_LIGHT;
    flags         = CONTROLLER_FLAG_VIRTUAL;

    mode new_mode;

    new_mode.name             = "Direct";
    new_mode.value            = 0;
    new_mode.flags            = MODE_FLAG_HAS_PER_LED_COLOR;
    new_mode.color_mode       = MODE_COLORS_PER_LED;

    modes.push_back(new_mode);

    active_mode = 0;

    SetupZones();
}

void RGBController_HueStub::SetupZones()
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

void RGBController_HueStub::ResizeZone(int /*zone*/, int /*new_size*/)
{
}

void RGBController_HueStub::DeviceUpdateLEDs()
{
    unsigned int r = RGBGetRValue(colors[0]);
    unsigned int g = RGBGetGValue(colors[0]);
    unsigned int b = RGBGetBValue(colors[0]);

    printf("[HueStub] DeviceUpdateLEDs r=%d g=%d b=%d\n", r, g, b);
    fflush(stdout);
}

void RGBController_HueStub::UpdateZoneLEDs(int /*zone*/)
{
    DeviceUpdateLEDs();
}

void RGBController_HueStub::UpdateSingleLED(int /*led*/)
{
    DeviceUpdateLEDs();
}

void RGBController_HueStub::DeviceUpdateMode()
{
}
