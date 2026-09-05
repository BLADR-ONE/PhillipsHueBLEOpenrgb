/*---------------------------------------------------------*\
| OpenRGBHueBLEPlugin.cpp                                   |
|                                                           |
|   Hue BLE OpenRGB plugin (smoke-test stub)                |
\*---------------------------------------------------------*/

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
    printf("[HueStub] Load() called\n");
    fflush(stdout);

    RGBController* ctrl = new RGBController_HueStub();

    std::thread t([rm, ctrl](){
        printf("[HueStub] registering controller\n"); fflush(stdout);
        rm->RegisterRGBController(ctrl);
        printf("[HueStub] controller registered\n"); fflush(stdout);
    });
    t.detach();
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

void OpenRGBHueBLEPlugin::Unload()
{
    printf("[HueStub] Unload() called\n");
    fflush(stdout);
}
