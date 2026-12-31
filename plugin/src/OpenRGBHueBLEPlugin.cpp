/*---------------------------------------------------------*\
| OpenRGBHueBLEPlugin.cpp                                   |
|                                                           |
|   Hue BLE OpenRGB plugin                                  |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

#include <QList>
#include <cstdio>
#include "OpenRGBHueBLEPlugin.h"

OpenRGBPluginInfo OpenRGBHueBLEPlugin::GetPluginInfo()
{
    OpenRGBPluginInfo plugin_info;

    plugin_info.Name            = "Hue BLE";
    plugin_info.Description     = "Philips Hue BLE lights";
    plugin_info.Version         = "0.1";
    plugin_info.Commit          = "";
    plugin_info.URL             = "";
    plugin_info.Location        = OPENRGB_PLUGIN_LOCATION_DEVICES;
    plugin_info.Label           = "Hue BLE";
    plugin_info.TabIconString   = "";

    return(plugin_info);
}

unsigned int OpenRGBHueBLEPlugin::GetPluginAPIVersion()
{
    return(OPENRGB_PLUGIN_API_VERSION);
}

void OpenRGBHueBLEPlugin::Load(ResourceManagerInterface* rm)
{
    m_rm = rm;

    printf("[HueBLE] Load() called\n");
    fflush(stdout);

    // Discovery and registration must not run on the Qt UI thread:
    // registration triggers UpdateDeviceList() and can deadlock there,
    // and the BlueZ D-Bus calls below block.
    m_discovery_thread = std::thread([this](){
        QList<HueBulbInfo> bulbs = HueBLEDevice::discoverPairedBulbs();

        printf("[HueBLE] discovered %d paired bulb(s)\n", int(bulbs.size()));
        fflush(stdout);

        for(int i = 0; i < bulbs.size(); i++)
        {
            if(m_unloading)
            {
                break;
            }

            HueBLEDevice*         device     = new HueBLEDevice(bulbs[i].path);

            // errorOccurred was emitted but never connected, so failed BLE
            // writes were invisible. The functor form runs in the emitting
            // thread, which is where the failure happened.
            QObject::connect(device, &HueBLEDevice::errorOccurred,
                             [](const QString& message)
            {
                printf("[HueBLE] %s\n", message.toUtf8().constData());
                fflush(stdout);
            });

            RGBController_HueBLE* controller = new RGBController_HueBLE(device);

            m_devices.push_back(device);
            m_controllers.push_back(controller);

            printf("[HueBLE] registering %s\n",
                   device->redactedId().toUtf8().constData());
            fflush(stdout);

            m_rm->RegisterRGBController(controller);
        }

        printf("[HueBLE] registration complete\n");
        fflush(stdout);
    });
}

QWidget* OpenRGBHueBLEPlugin::GetWidget()
{
    QWidget* widget = new QWidget();
    QVBoxLayout* layout = new QVBoxLayout(widget);
    QLabel* label = new QLabel("Hue BLE (stub)");
    layout->addWidget(label);
    return widget;
}

QMenu* OpenRGBHueBLEPlugin::GetTrayMenu()
{
    return(nullptr);
}

// PluginManager calls this and may then dlclose the .so, so nothing of ours may
// still be running or still registered when this returns. Order matters: join
// discovery first so the vectors stop growing, then unregister before deleting,
// then delete each controller (its base destructor joins that controller's own
// update thread) before the device it points at.
void OpenRGBHueBLEPlugin::Unload()
{
    printf("[HueBLE] Unload() called\n");
    fflush(stdout);

    m_unloading = true;

    if(m_discovery_thread.joinable())
    {
        m_discovery_thread.join();
    }

    for(size_t i = 0; i < m_controllers.size(); i++)
    {
        if(m_rm != nullptr)
        {
            m_rm->UnregisterRGBController(m_controllers[i]);
        }

        delete m_controllers[i];
    }

    m_controllers.clear();

    for(size_t i = 0; i < m_devices.size(); i++)
    {
        delete m_devices[i];
    }

    m_devices.clear();

    printf("[HueBLE] Unload() complete\n");
    fflush(stdout);
}
