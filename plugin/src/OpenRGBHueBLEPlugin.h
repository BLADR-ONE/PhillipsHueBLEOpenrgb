/*---------------------------------------------------------*\
| OpenRGBHueBLEPlugin.h                                     |
|                                                           |
|   Hue BLE OpenRGB plugin (smoke-test stub)                |
\*---------------------------------------------------------*/

#pragma once

#include <QObject>
#include <QWidget>
#include <QMenu>
#include <QLabel>
#include <QVBoxLayout>
#include <thread>

#include "OpenRGBPluginInterface.h"
#include "RGBController_HueStub.h"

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
};
