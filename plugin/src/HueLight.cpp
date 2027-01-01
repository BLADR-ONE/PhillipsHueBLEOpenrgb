// SPDX-License-Identifier: GPL-2.0-or-later
#include "HueLight.h"
#include "HueColour.h"
#include "LogManager.h"
#include <algorithm>
#include <chrono>

namespace
{
// The bulb accepts up to 500, but gets clearly dimmer above 450.
constexpr int WARMEST_MIREDS = 450;

// Slider position 0 (instant) to 100 (10 s) -> fade time in units of 0.1 s.
// Cubed so that two thirds of the slider cover fades up to 3 s.
int fadeTime(int position)
{
    const int p = std::clamp(position, 0, 100);
    return (p * p * p + 5000) / 10000;
}

struct ModeSpec
{
    const char* name;
    unsigned int flags, color_mode, speed_min, speed_max, speed, brightness_min, brightness_max, brightness;
    RGBColor colour;
    int effect;
};
const ModeSpec specs[] = {
    {"Direct", MODE_FLAG_HAS_PER_LED_COLOR, MODE_COLORS_PER_LED, 0, 0, 0, 0, 0, 0, 0, 0},
    {"Direct (fade)", MODE_FLAG_HAS_PER_LED_COLOR | MODE_FLAG_HAS_SPEED, MODE_COLORS_PER_LED, 100, 0, 58, 0, 0, 0, 0, 0},
    {"White (Speed = Warmth)", MODE_FLAG_HAS_SPEED | MODE_FLAG_HAS_BRIGHTNESS, MODE_COLORS_NONE, 153, WARMEST_MIREDS, 307, 1, 254, 200, 0, 0},
    {"Breathing", MODE_FLAG_HAS_MODE_SPECIFIC_COLOR | MODE_FLAG_HAS_SPEED, MODE_COLORS_MODE_SPECIFIC, 60, 10, 30, 0, 0, 0, ToRGBColor(0, 80, 255), 0},
    {"Color Cycle", MODE_FLAG_HAS_SPEED | MODE_FLAG_HAS_BRIGHTNESS, MODE_COLORS_NONE, 200, 10, 50, 1, 254, 200, 0, 0},
    // Effect IDs are the firmware's own. The tested bulb (440400982842) rejects all others.
    {"Candle (Speed = Warmth)", MODE_FLAG_HAS_SPEED | MODE_FLAG_HAS_BRIGHTNESS, MODE_COLORS_NONE, 153, WARMEST_MIREDS, 400, 1, 254, 200, 0, 0x01},
    {"Fireplace (Speed = Warmth)", MODE_FLAG_HAS_SPEED | MODE_FLAG_HAS_BRIGHTNESS, MODE_COLORS_NONE, 153, WARMEST_MIREDS, 400, 1, 254, 200, 0, 0x02},
    {"Prism", MODE_FLAG_HAS_SPEED | MODE_FLAG_HAS_BRIGHTNESS, MODE_COLORS_NONE, 1, 254, 128, 1, 254, 200, 0, 0x03}
};
constexpr int modeCount = sizeof(specs) / sizeof(specs[0]);
class BulbSender : public HueSender
{
public:
    BulbSender(OpenRGBPluginAPIInterface* api, const HueBulbInfo& info) : api(api), device(info)
    {
        QObject::connect(&device, &HueBLEDevice::errorOccurred, &device, [api](const QString& text) {
            api->LogEntry(__FILE__, __LINE__, LL_WARNING, "[HueBLE] %s", text.toUtf8().constData());
        }, Qt::DirectConnection);
    }
    bool canStream(const HueState& state) const override
    {
        return state.mode == 0 || (state.mode == 1 && fadeTime(state.speed) <= 5);
    }
    bool send(const HueState& state, const std::atomic<bool>& stop, bool confirm) override
    {
        const QByteArray id = device.redactedId().toUtf8();
        const int level = !confirm || state.step > 0 ? LL_DEBUG : LL_INFO;
        HueTarget target = RGBToHueTarget(state.r, state.g, state.b);
        if(state.mode <= 1)
            api->LogEntry(__FILE__, __LINE__, level, "[HueBLE] %s send start RGB %u %u %u%s xy %.6f %.6f brightness %d", id.constData(), static_cast<unsigned int>(state.r), static_cast<unsigned int>(state.g), static_cast<unsigned int>(state.b), target.off ? " off" : "", target.x, target.y, target.brightness);
        else if(specs[state.mode].color_mode == MODE_COLORS_MODE_SPECIFIC)
            api->LogEntry(__FILE__, __LINE__, level, "[HueBLE] %s send start %s speed %d brightness %d step %u RGB %u %u %u", id.constData(), specs[state.mode].name, state.speed, state.brightness, state.step, static_cast<unsigned int>(state.r), static_cast<unsigned int>(state.g), static_cast<unsigned int>(state.b));
        else
            api->LogEntry(__FILE__, __LINE__, level, "[HueBLE] %s send start %s speed %d brightness %d step %u", id.constData(), specs[state.mode].name, state.speed, state.brightness, state.step);
        bool sent;
        if(state.mode == 2)
            sent = device.setTemperature(state.speed, state.brightness, 0, stop);
        else if(state.mode == 4)
        {
            static const unsigned char colours[6][3] = {{255,0,0},{255,255,0},{0,255,0},{0,255,255},{0,0,255},{255,0,255}};
            const auto& c = colours[state.step % 6];
            target = RGBToHueTarget(c[0], c[1], c[2]);
            sent = device.setColour(target.x, target.y, state.brightness, state.speed, stop, confirm);
        }
        else if(state.mode == 5 || state.mode == 6)
            sent = device.setWhiteEffect(specs[state.mode].effect, 128, state.speed, state.brightness, stop);
        else if(state.mode == 7)
        {
            target = RGBToHueTarget(255, 255, 255);
            sent = device.setEffect(specs[state.mode].effect, state.speed, target.x, target.y, state.brightness, stop);
        }
        else if(target.off)
            sent = device.setPower(false, stop, confirm);
        else
        {
            int brightness = target.brightness;
            if(state.mode == 3 && state.step % 2) brightness = std::max(1, brightness * 5 / 100);
            const int fade = state.mode == 1 ? fadeTime(state.speed) : (state.mode == 3 ? state.speed : 0);
            sent = device.setColour(target.x, target.y, brightness, fade, stop, confirm);
        }
        api->LogEntry(__FILE__, __LINE__, sent && !stop.load() ? level : LL_INFO, "[HueBLE] %s send result: %s", id.constData(), stop.load() ? "stopped" : (sent ? "sent" : "failed"));
        return sent;
    }
    bool connected(const std::atomic<bool>& stop) override { return device.isConnected(stop); }
private:
    OpenRGBPluginAPIInterface* api;
    HueBLEDevice device;
};
}

std::vector<mode> HueLight::modes()
{
    std::vector<mode> result;
    for(int i = 0; i < modeCount; ++i)
    {
        const auto& spec = specs[i];
        mode m;
        m.name = spec.name; m.value = i; m.flags = spec.flags; m.color_mode = spec.color_mode;
        m.speed_min = spec.speed_min; m.speed_max = spec.speed_max; m.speed = spec.speed;
        m.brightness_min = spec.brightness_min; m.brightness_max = spec.brightness_max; m.brightness = spec.brightness;
        if(spec.color_mode == MODE_COLORS_MODE_SPECIFIC)
        {
            m.colors_min = m.colors_max = 1;
            m.colors.push_back(spec.colour);
        }
        result.push_back(m);
    }
    return result;
}

HueLight::HueLight(RGBControllerInterface* device, OpenRGBPluginAPIInterface* api, const HueBulbInfo& info)
    : device(device), worker([device, previous = HueState{}, start = std::chrono::steady_clock::now(), first = true]() mutable {
        HueState state;
        state.mode = device->GetActiveMode();
        if(state.mode < 0 || state.mode >= modeCount) state.mode = 0;
        const auto& spec = specs[state.mode];
        state.led_colour = state.mode <= 1;
        if(state.led_colour || spec.color_mode == MODE_COLORS_MODE_SPECIFIC)
        {
            const RGBColor c = state.led_colour ? device->GetColor(0) : device->GetModeColor(state.mode, 0);
            state.r = static_cast<unsigned char>(RGBGetRValue(c));
            state.g = static_cast<unsigned char>(RGBGetGValue(c));
            state.b = static_cast<unsigned char>(RGBGetBValue(c));
        }
        if(spec.flags & MODE_FLAG_HAS_SPEED) state.speed = device->GetModeSpeed(state.mode);
        if(spec.flags & MODE_FLAG_HAS_BRIGHTNESS) state.brightness = device->GetModeBrightness(state.mode);
        const auto now = std::chrono::steady_clock::now();
        if(first || !state.sameChoice(previous)) { start = now; previous = state; first = false; }
        if((state.mode == 3 || state.mode == 4) && state.speed > 0)
            state.step = static_cast<unsigned int>(std::chrono::duration_cast<std::chrono::milliseconds>(now - start).count() / (static_cast<long long>(state.speed) * 100));
        return state;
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
