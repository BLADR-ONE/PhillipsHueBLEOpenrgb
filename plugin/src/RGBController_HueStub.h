/*---------------------------------------------------------*\
| RGBController_HueStub.h                                   |
|                                                           |
|   Smoke-test stub controller for the Hue BLE plugin       |
\*---------------------------------------------------------*/

#pragma once

#include "RGBController.h"

class RGBController_HueStub : public RGBController
{
public:
    RGBController_HueStub();

    void        SetupZones();

    void        ResizeZone(int zone, int new_size);

    void        DeviceUpdateLEDs();
    void        UpdateZoneLEDs(int zone);
    void        UpdateSingleLED(int led);

    void        DeviceUpdateMode();
};
