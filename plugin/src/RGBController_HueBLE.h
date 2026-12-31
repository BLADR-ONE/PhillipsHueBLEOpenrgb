/*---------------------------------------------------------*\
| RGBController_HueBLE.h                                    |
|                                                           |
|   OpenRGB adapter for one Philips Hue BLE bulb            |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

#pragma once

#include "RGBController.h"

#include <atomic>
#include <mutex>

class HueBLEDevice;

class RGBController_HueBLE : public RGBController
{
public:
    explicit RGBController_HueBLE(HueBLEDevice* device);
    ~RGBController_HueBLE();

    void        SetupZones();

    void        ResizeZone(int zone, int new_size);

    void        DeviceUpdateLEDs();
    void        UpdateZoneLEDs(int zone);
    void        UpdateSingleLED(int led);

    void        DeviceUpdateMode();

private:
    void sendColourLocked();   // caller MUST hold m_device_mutex

    HueBLEDevice* m_device;   // NON-OWNING: the manager owns the device

    // Serialises all use of m_device. The destructor takes it so it cannot
    // disconnect or null the pointer while the base class's update thread is
    // inside a blocking BLE write.
    std::mutex        m_device_mutex;
    std::atomic<bool> m_shutdown{false};
};
