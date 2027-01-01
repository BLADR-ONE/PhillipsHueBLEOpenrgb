// SPDX-License-Identifier: GPL-2.0-or-later
#include "OpenRGBHueBLEPlugin.h"
#include "LogManager.h"
#include <QApplication>
#include <QLabel>
#include <QThread>
#include <QVBoxLayout>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <thread>
#include <utility>

namespace
{
// Unload() leaves each OpenRGB device allocated, so the number created in this
// process is limited. Linked with -z nodelete so a reload does not reset it.
constexpr unsigned int MAX_CREATIONS = 16;
std::atomic<unsigned int> creations{0};
std::vector<std::pair<OpenRGBPluginAPIInterface*, RGBControllerInterface*>> spare_devices;

void checkThread(OpenRGBPluginAPIInterface* api)
{
    if(api && qApp && QThread::currentThread() != qApp->thread())
        api->LogEntry(__FILE__, __LINE__, LL_ERROR, "[HueBLE] ERROR: Load or Unload called outside GUI thread");
}
}

OpenRGBHueBLEPlugin::~OpenRGBHueBLEPlugin()
{
    Unload();
}

OpenRGBPluginInfo OpenRGBHueBLEPlugin::GetPluginInfo()
{
    OpenRGBPluginInfo info{};
    info.Name = "Hue BLE";
    info.Description = "Philips Hue Bluetooth bulb";
    info.Version = "1.0.0";
    info.Commit = "";
    info.URL = "https://github.com/BLADR-ONE/PhillipsHueBLEOpenrgb";
    info.Icon = QImage();
    info.Location = OPENRGB_PLUGIN_LOCATION_SETTINGS;
    info.Label = "Hue BLE";
    info.TabIconString = "";
    info.TabIcon = QImage();
    info.ProtocolVersion = 0;
    return info;
}

unsigned int OpenRGBHueBLEPlugin::GetPluginAPIVersion() { return OPENRGB_PLUGIN_API_VERSION; }

void OpenRGBHueBLEPlugin::Load(OpenRGBPluginAPIInterface* new_api)
{
    api = new_api;
    if(!api) return;
    checkThread(api);
    api->LogEntry(__FILE__, __LINE__, LL_INFO, "[HueBLE] Load start");
    if(lights.empty())
    {
        QList<HueBulbInfo> bulbs;
        std::atomic<bool> stop{false};
        bool discovered = false;
        // A GUI-thread wait runs a nested event loop, allowing Unload() during Load().
        std::thread discovery([&] { discovered = HueBLEDevice::discoverPairedBulbs(&bulbs, stop, 2000); });
        discovery.join();
        if(!discovered)
            api->LogEntry(__FILE__, __LINE__, LL_WARNING, "[HueBLE] could not ask BlueZ for bulbs");
        else if(bulbs.empty())
            api->LogEntry(__FILE__, __LINE__, LL_INFO, "[HueBLE] no paired bulbs found");
        else if(bulbs.size() > 1)
            api->LogEntry(__FILE__, __LINE__, LL_WARNING, "[HueBLE] found %lld bulbs; only one is supported so far", static_cast<long long>(bulbs.size()));
        else
        {
            const HueBulbInfo& bulb = bulbs.front();
            // The function pointers stay null: changes arrive through
            // RegisterUpdateCallback, outside OpenRGB's device locks.
            RGBController_Setup setup{};
            setup.name = bulb.name.isEmpty() ? "Philips Hue bulb" : bulb.name.toStdString();
            setup.description = "Philips Hue Bluetooth bulb";
            setup.vendor = "Philips Hue";
            setup.serial = HueBLEDevice::redactedId(bulb.path).toStdString();
            setup.location = "BLE";
            setup.type = DEVICE_TYPE_LIGHT;
            setup.flags = CONTROLLER_FLAG_VIRTUAL;
            setup.active_mode = 0;
            setup.modes = HueLight::modes();
            zone single;
            single.name = "Light";
            single.display_name = "Light";
            single.type = ZONE_TYPE_SINGLE;
            single.leds_min = single.leds_max = single.leds_count = 1;
            setup.zones.push_back(single);
            led pixel;
            pixel.name = "Light";
            setup.leds.push_back(pixel);
            RGBControllerInterface* device = nullptr;
            auto spare = std::find_if(spare_devices.begin(), spare_devices.end(),
                                      [this](const auto& entry) { return entry.first == api; });
            if(spare != spare_devices.end())
            {
                device = spare->second;
                spare_devices.erase(spare);
                api->UpdateVirtualRGBController(device, &setup);
                api->LogEntry(__FILE__, __LINE__, LL_INFO, "[HueBLE] reusing device");
            }
            else if(creations.load() < MAX_CREATIONS)
            {
                device = api->CreateVirtualRGBController(&setup);
                if(device)
                {
                    ++creations;
                    api->LogEntry(__FILE__, __LINE__, LL_INFO, "[HueBLE] created device");
                }
                else api->LogEntry(__FILE__, __LINE__, LL_ERROR, "[HueBLE] Failed to create bulb");
            }
            else
                api->LogEntry(__FILE__, __LINE__, LL_ERROR, "[HueBLE] Device creation limit reached; restart OpenRGB");
            if(device)
            {
                // OpenRGB applies the stored colour when the user switches to a
                // Direct mode. Black, its default, would turn the bulb off.
                device->SetColor(0, ToRGBColor(255, 255, 255));
                lights.push_back(std::make_unique<HueLight>(device, api, bulb));
                HueLight* light = lights.back().get();
                device->RegisterUpdateCallback(HueLight::update, light);
                light->subscribed = true;
                light->worker.start();
                api->RegisterVirtualRGBController(device);
                light->registered = true;
            }
        }
    }
    api->LogEntry(__FILE__, __LINE__, LL_INFO, "[HueBLE] Load end");
}

// OpenRGB loads the suspend profile immediately before unloading plugins. Limit
// the finish wait so the whole Unload stays under 2 s.
// Keep this order. Unsubscribing waits for a running callback, so no new events
// reach a worker that is being stopped. The OpenRGB devices are deliberately not
// deleted: on exit, OpenRGB destroys its device pages after Unload() and they
// may hold copied pointers. Devices are kept and reused at the next Load().
void OpenRGBHueBLEPlugin::Unload()
{
    if(!api) return;
    const auto start = std::chrono::steady_clock::now();
    checkThread(api);
    api->LogEntry(__FILE__, __LINE__, LL_INFO, "[HueBLE] Unload start");
    for(auto& light : lights) light->worker.requestFinish();
    for(auto& light : lights) light->worker.waitFinished(start + std::chrono::seconds(1));
    for(auto& light : lights)
        if(light->subscribed) light->device->UnregisterUpdateCallback(light.get());
    for(auto& light : lights) light->worker.requestStop();
    for(auto& light : lights) light->worker.join();
    for(auto& light : lights)
        if(light->registered) api->UnregisterVirtualRGBController(light->device);
    for(auto& light : lights) spare_devices.emplace_back(api, light->device);
    lights.clear();
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
    api->LogEntry(__FILE__, __LINE__, LL_INFO, "[HueBLE] Unload end duration %lld ms", static_cast<long long>(ms));
    api = nullptr;
}

QWidget* OpenRGBHueBLEPlugin::GetWidget()
{
    auto* widget = new QWidget;
    auto* layout = new QVBoxLayout(widget);
    layout->addWidget(new QLabel("Philips Hue Bluetooth bulb", widget));
    return widget;
}
QMenu* OpenRGBHueBLEPlugin::GetTrayMenu() { return nullptr; }
void OpenRGBHueBLEPlugin::OnProfileAboutToLoad() {}
void OpenRGBHueBLEPlugin::OnProfileLoad(nlohmann::json) {}
nlohmann::json OpenRGBHueBLEPlugin::OnProfileSave() { return nlohmann::json::object(); }
unsigned char* OpenRGBHueBLEPlugin::OnSDKCommand(unsigned int, unsigned char*, unsigned int*) { return nullptr; }
void OpenRGBHueBLEPlugin::ProfileManagerUpdated(unsigned int) {}
void OpenRGBHueBLEPlugin::ResourceManagerUpdated(unsigned int) {}
void OpenRGBHueBLEPlugin::SettingsManagerUpdated(unsigned int) {}
