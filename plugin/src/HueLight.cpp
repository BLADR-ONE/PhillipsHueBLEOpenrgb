// SPDX-License-Identifier: GPL-2.0-or-later
#include "HueLight.h"
#include "HueColour.h"
#include "LogManager.h"

namespace
{
class BulbSender : public HueSender
{
public:
    BulbSender(OpenRGBPluginAPIInterface* api, const HueBulbInfo& info) : api(api), device(info)
    {
        QObject::connect(&device, &HueBLEDevice::errorOccurred, &device, [api](const QString& text) {
            api->LogEntry(__FILE__, __LINE__, LL_WARNING, "[HueBLE] %s", text.toUtf8().constData());
        }, Qt::DirectConnection);
    }
    bool send(const HueState& state, const std::atomic<bool>& stop) override
    {
        const HueTarget target = RGBToHueTarget(state.r, state.g, state.b);
        const QByteArray id = device.redactedId().toUtf8();
        api->LogEntry(__FILE__, __LINE__, LL_INFO, "[HueBLE] %s send start RGB %u %u %u%s xy %.6f %.6f brightness %d", id.constData(),
                      static_cast<unsigned int>(state.r), static_cast<unsigned int>(state.g),
                      static_cast<unsigned int>(state.b), target.off ? " off" : "", target.x, target.y, target.brightness);
        const bool sent = target.off ? device.setPower(false, stop) : device.setColour(target.x, target.y, target.brightness, stop);
        api->LogEntry(__FILE__, __LINE__, LL_INFO, "[HueBLE] %s send result: %s", id.constData(), stop.load() ? "stopped" : (sent ? "sent" : "failed"));
        return sent;
    }
    bool connected(const std::atomic<bool>& stop) override { return device.isConnected(stop); }
private:
    OpenRGBPluginAPIInterface* api;
    HueBLEDevice device;
};
}

HueLight::HueLight(RGBControllerInterface* device, OpenRGBPluginAPIInterface* api, const HueBulbInfo& info)
    : device(device), worker([device] {
        RGBColor c = device->GetColor(0);
        return HueState{device->GetActiveMode(), static_cast<unsigned char>(RGBGetRValue(c)),
                        static_cast<unsigned char>(RGBGetGValue(c)), static_cast<unsigned char>(RGBGetBValue(c))};
    }, [api, info] { return std::make_unique<BulbSender>(api, info); }, AfterLoss::Wait)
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
