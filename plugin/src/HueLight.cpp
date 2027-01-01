// SPDX-License-Identifier: GPL-2.0-or-later
#include "HueLight.h"
#include "HueColour.h"
#include "LogManager.h"
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <thread>
#include <QString>

namespace
{
class FakeSender : public HueSender
{
public:
    explicit FakeSender(OpenRGBPluginAPIInterface* api) : api(api) {}
    bool send(const HueState& state, const std::atomic<bool>& stop) override
    {
        bool valid = false;
        int delay = QString::fromLocal8Bit(qgetenv("HUE_FAKE_DELAY_MS")).toInt(&valid);
        if(!valid || delay < 0) delay = 200;
        const HueTarget target = RGBToHueTarget(state.r, state.g, state.b);
        api->LogEntry(__FILE__, __LINE__, LL_INFO, "[HueBLE] fake send start RGB %u %u %u%s xy %.6f %.6f brightness %d",
                      static_cast<unsigned int>(state.r), static_cast<unsigned int>(state.g),
                      static_cast<unsigned int>(state.b), target.off ? " off" : "", target.x, target.y, target.brightness);
        while(delay > 0 && !stop.load())
        {
            int step = std::min(delay, 50);
            std::this_thread::sleep_for(std::chrono::milliseconds(step));
            delay -= step;
        }
        const bool sent = !stop.load();
        api->LogEntry(__FILE__, __LINE__, LL_INFO, "[HueBLE] fake send result: %s", sent ? "sent" : "stopped");
        return sent;
    }
private:
    OpenRGBPluginAPIInterface* api;
};
}

HueLight::HueLight(RGBControllerInterface* device, OpenRGBPluginAPIInterface* api)
    : device(device), worker([device] {
        RGBColor c = device->GetColor(0);
        return HueState{device->GetActiveMode(), static_cast<unsigned char>(RGBGetRValue(c)),
                        static_cast<unsigned char>(RGBGetGValue(c)), static_cast<unsigned char>(RGBGetBValue(c))};
    }, [api] { return std::make_unique<FakeSender>(api); })
{
}

void HueLight::update(void* arg, unsigned int reason, void*)
{
    auto* light = static_cast<HueLight*>(arg);
    if(reason == RGBCONTROLLER_UPDATE_REASON_UPDATELEDS)
        light->worker.notify(HueWorker::Event::ColourApplied);
    else if(reason == RGBCONTROLLER_UPDATE_REASON_UPDATEMODE)
        light->worker.notify(HueWorker::Event::ModeApplied);
}
