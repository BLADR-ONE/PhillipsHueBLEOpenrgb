// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QObject>
#include <memory>
#include <vector>
#include "OpenRGBPluginInterface.h"
#include "HueLight.h"

class OpenRGBHueBLEPlugin : public QObject, public OpenRGBPluginInterface
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID OpenRGBPluginInterface_IID FILE "../OpenRGBHueBLEPlugin.json")
    Q_INTERFACES(OpenRGBPluginInterface)
public:
    ~OpenRGBHueBLEPlugin() override;
    OpenRGBPluginInfo GetPluginInfo() override;
    unsigned int GetPluginAPIVersion() override;
    void Load(OpenRGBPluginAPIInterface* api) override;
    void Unload() override;
    QWidget* GetWidget() override;
    QMenu* GetTrayMenu() override;
    void OnProfileAboutToLoad() override;
    void OnProfileLoad(nlohmann::json) override;
    nlohmann::json OnProfileSave() override;
    unsigned char* OnSDKCommand(unsigned int, unsigned char*, unsigned int*) override;
    void ProfileManagerUpdated(unsigned int) override;
    void ResourceManagerUpdated(unsigned int) override;
    void SettingsManagerUpdated(unsigned int) override;
private:
    OpenRGBPluginAPIInterface* api = nullptr;
    std::vector<std::unique_ptr<HueLight>> lights;
};
