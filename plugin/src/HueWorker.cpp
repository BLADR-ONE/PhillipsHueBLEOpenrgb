/*---------------------------------------------------------*\
| HueWorker.cpp                                             |
|                                                           |
|   One thread per light: sends the latest wanted state     |
|   and re-checks it (no Qt and no OpenRGB types)           |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

#include "HueWorker.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <iterator>
#include <utility>

using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

namespace
{
    constexpr auto POLL_INTERVAL = 250ms;
    constexpr auto SEND_SPACING  = 500ms;
    constexpr auto CHANGED_WAIT  = 2s;
    constexpr std::chrono::seconds RETRY_WAITS[] = {1s, 2s, 4s, 8s, 16s, 30s};
}

HueWorker::HueWorker(ReadState read_state, CreateSender create_sender)
    : read(std::move(read_state)), create(std::move(create_sender))
{
}

HueWorker::~HueWorker()
{
    requestStop();
    join();
}

void HueWorker::start()
{
    if(!thread.joinable() && !stop.load())
    {
        thread = std::thread(&HueWorker::run, this);
    }
}

void HueWorker::notify(Event event)
{
    {
        std::lock_guard<std::mutex> lock(mutex);
        if(event == Event::ColourApplied)
        {
            colour_seen = true;
        }
        ++events;
    }
    wake.notify_one();
}

void HueWorker::requestStop()
{
    {
        // Under the lock so the wake-up cannot be missed
        std::lock_guard<std::mutex> lock(mutex);
        stop.store(true);
    }
    wake.notify_all();
}

void HueWorker::join()
{
    if(thread.joinable())
    {
        thread.join();
    }
}

void HueWorker::run()
{
    std::unique_ptr<HueSender> sender;
    HueState          known;
    HueState          last_wanted;
    bool              is_known    = false;
    std::size_t       retry_index = 0;
    Clock::time_point next_try    = Clock::time_point::min();   // min = not retrying
    Clock::time_point next_start  = Clock::time_point::min();

    while(!stop.load())
    {
        unsigned long long seen_events;
        bool               allowed;
        {
            std::lock_guard<std::mutex> lock(mutex);
            seen_events = events;
            allowed     = colour_seen;
        }

        const HueState    wanted = read();
        Clock::time_point now    = Clock::now();

        // A change can only bring a planned retry closer, never push it back
        if(wanted != last_wanted)
        {
            next_try    = std::min(next_try, now + CHANGED_WAIT);
            last_wanted = wanted;
        }

        const bool pending = allowed && (!is_known || wanted != known);

        if(pending && now >= next_try && now >= next_start && !stop.load())
        {
            is_known = false;
            if(!sender)
            {
                sender = create();
            }
            next_start = Clock::now() + SEND_SPACING;

            if(sender && !stop.load() && sender->send(wanted, stop))
            {
                known       = wanted;
                is_known    = true;
                retry_index = 0;
                next_try    = Clock::time_point::min();
            }
            else
            {
                next_try    = Clock::now() + RETRY_WAITS[retry_index];
                retry_index = std::min(retry_index + 1, std::size(RETRY_WAITS) - 1);
            }
            continue;
        }

        Clock::time_point deadline = now + POLL_INTERVAL;
        if(pending)
        {
            deadline = std::min(deadline, std::max(next_try, next_start));
        }

        std::unique_lock<std::mutex> lock(mutex);
        wake.wait_until(lock, deadline, [&] { return stop.load() || events != seen_events; });
    }
}
