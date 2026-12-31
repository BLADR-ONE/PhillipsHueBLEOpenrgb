/*---------------------------------------------------------*\
| OpenRGBHueBLEPlugin.h                                     |
|                                                           |
|   Hue BLE OpenRGB plugin                                  |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

#pragma once

#include <QObject>
#include <QWidget>
#include <QMenu>
#include <QLabel>
#include <QVBoxLayout>
#include <thread>
#include <vector>
#include <atomic>

#include "OpenRGBPluginInterface.h"
#include "HueBLEDevice.h"
#include "RGBController_HueBLE.h"

class OpenRGBHueBLEPlugin : public QObject, public OpenRGBPluginInterface
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID OpenRGBPluginInterface_IID)
    Q_INTERFACES(OpenRGBPluginInterface)

public:
    OpenRGBPluginInfo   GetPluginInfo() override;
    unsigned int        GetPluginAPIVersion() override;

    void                Load(ResourceManagerInterface* resource_manager_ptr) override;
    QWidget*            GetWidget() override;
    QMenu*              GetTrayMenu() override;
    void                Unload() override;

private:
    ResourceManagerInterface*           m_rm = nullptr;
    std::vector<HueBLEDevice*>          m_devices;
    std::vector<RGBController_HueBLE*>  m_controllers;
    std::thread                         m_discovery_thread;
    std::atomic<bool>                   m_unloading{false};
};
