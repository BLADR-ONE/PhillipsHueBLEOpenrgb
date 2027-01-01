// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "OpenRGBPluginInterface.h"
#include "HueWorker.h"
#include "HueBLEDevice.h"

class HueLight
{
public:
    HueLight(RGBControllerInterface* device, OpenRGBPluginAPIInterface* api, const HueBulbInfo& info);
    static std::vector<mode> modes();
    static void update(void* arg, unsigned int reason, void*);
    RGBControllerInterface* device;
    HueWorker worker;
    bool subscribed = false;
    bool registered = false;
};
