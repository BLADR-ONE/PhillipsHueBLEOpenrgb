/*---------------------------------------------------------*\
| HueWorker.h                                               |
|                                                           |
|   One thread per light: sends the latest wanted state     |
|   and re-checks it (no Qt and no OpenRGB types)           |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>

struct HueState
{
    int           mode = 0;     // 0 = Direct
    unsigned char r    = 0;
    unsigned char g    = 0;
    unsigned char b    = 0;
    int           speed = 0;
    int           brightness = 0;
    unsigned int  step = 0;
    bool          led_colour = true;

    bool operator==(const HueState& other) const
    {
        return sameChoice(other) && step == other.step;
    }
    bool operator!=(const HueState& other) const { return !(*this == other); }
    bool sameChoice(const HueState& other) const
    {
        return mode == other.mode && r == other.r && g == other.g && b == other.b &&
               speed == other.speed && brightness == other.brightness && led_colour == other.led_colour;
    }
};

class HueSender
{
public:
    virtual ~HueSender() = default;

    // Must return soon after stop is set.
    virtual bool send(const HueState& state, const std::atomic<bool>& stop, bool confirm) = 0;
    virtual bool canStream(const HueState&) const { return false; }
    // Reports only; never connects, and returns soon after stop is set.
    virtual bool connected(const std::atomic<bool>& stop) { (void)stop; return true; }
};

enum class AfterLoss { Wait, Restore };

class HueWorker
{
public:
    enum class Event { ColourApplied, ModeApplied };

    using ReadState    = std::function<HueState()>;
    using CreateSender = std::function<std::unique_ptr<HueSender>()>;

    // Both functions, and the sender, are only used on the worker thread.
    HueWorker(ReadState read_state, CreateSender create_sender, AfterLoss after_loss = AfterLoss::Wait);
    ~HueWorker();

    void start();
    void notify(Event event);   // only records and wakes
    void requestFinish();
    void waitFinished(std::chrono::steady_clock::time_point deadline);
    void requestStop();
    void join();

private:
    void run();

    ReadState               read;
    CreateSender            create;
    AfterLoss               after_loss;

    std::mutex              mutex;
    std::condition_variable wake;
    std::thread             thread;
    std::atomic<bool>       stop{false};
    bool                    colour_seen = false;    // guarded by mutex
    bool                    event_seen  = false;    // guarded by mutex
    bool                    finishing   = false;    // guarded by mutex
    bool                    finished    = false;    // guarded by mutex
    unsigned long long      events      = 0;        // guarded by mutex
    unsigned long long      colours     = 0;        // guarded by mutex
};
