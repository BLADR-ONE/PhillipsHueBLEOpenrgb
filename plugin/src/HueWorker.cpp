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
    constexpr auto SEND_SPACING  = 50ms;
    constexpr auto FAST_SPACING = 25ms;
    constexpr auto CONFIRM_DELAY = 500ms;
    constexpr auto CHANGED_WAIT  = 2s;
    constexpr auto CHECK_INTERVAL = 2s;
    constexpr std::chrono::seconds RETRY_WAITS[] = {1s, 2s, 4s, 8s, 16s, 30s};
}

HueWorker::HueWorker(ReadState read_state, CreateSender create_sender, AfterLoss loss)
    : read(std::move(read_state)), create(std::move(create_sender)), after_loss(loss)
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
            ++colours;
        }
        event_seen = true;
        ++events;
    }
    wake.notify_one();
}

void HueWorker::requestFinish()
{
    {
        std::lock_guard<std::mutex> lock(mutex);
        finishing = true;
    }
    wake.notify_all();
}

void HueWorker::waitFinished(Clock::time_point deadline)
{
    std::unique_lock<std::mutex> lock(mutex);
    if(!thread.joinable()) return;
    wake.wait_until(lock, deadline, [&] { return finished || stop.load(); });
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
    HueState          delivered;                                // last choice the bulb showed
    bool              has_delivered = false;
    bool              is_known    = false;
    bool              unconfirmed = false;
    std::size_t       retry_index = 0;
    Clock::time_point next_try    = Clock::time_point::min();   // min = not retrying
    Clock::time_point next_start  = Clock::time_point::min();
    Clock::time_point last_check  = Clock::time_point::min();
    Clock::time_point last_success_start = Clock::time_point::min();
    unsigned long long handled_events = 0;
    unsigned long long handled_colours = 0;
    bool was_connected = false;
    bool waiting = false;
    bool finish_failed = false;

    while(!stop.load())
    {
        unsigned long long seen_events;
        unsigned long long seen_colours;
        bool               saw_colour;
        bool               saw_event;
        bool               finish_now;
        {
            std::lock_guard<std::mutex> lock(mutex);
            seen_events = events;
            seen_colours = colours;
            saw_colour  = colour_seen;
            saw_event   = event_seen;
            finish_now  = finishing;
        }

        const HueState    wanted = read();
        Clock::time_point now    = Clock::now();
        const bool new_event = seen_events != handled_events;
        const bool new_colour = seen_colours != handled_colours;
        const bool counts = new_colour || (!wanted.led_colour && new_event);
        const bool allowed = wanted.led_colour ? saw_colour : saw_event;
        handled_events = seen_events;
        handled_colours = seen_colours;
        if(counts) waiting = false;

        // A change can only bring a planned retry closer, never push it back
        if(!wanted.sameChoice(last_wanted))
        {
            next_try    = std::min(next_try, now + CHANGED_WAIT);
            last_wanted = wanted;
        }

        bool pending = allowed && !waiting && (!is_known || (finish_now ? !wanted.sameChoice(known) || unconfirmed : wanted != known || (unconfirmed && now >= last_success_start + CONFIRM_DELAY)));
        const bool ready = pending && (finish_now || now >= next_try) && now >= next_start;
        if(ready && !sender && !finish_now && !stop.load()) sender = create();
        if(sender && !stop.load() && (finish_now || new_event || ready || last_check == Clock::time_point::min() || now - last_check >= CHECK_INTERVAL))
        {
            const bool connected = sender->connected(stop);
            last_check = Clock::now();
            if(was_connected && !connected)
            {
                // Not is_known: a failed animation step clears that, although
                // the bulb already showed this choice
                const bool sent = has_delivered && wanted.sameChoice(delivered);
                is_known = false;
                if(after_loss == AfterLoss::Wait && sent && !counts) waiting = true;
                else has_delivered = false;
            }
            was_connected = connected;
            now = Clock::now();
            pending = allowed && !waiting && (!is_known || (finish_now ? !wanted.sameChoice(known) || unconfirmed : wanted != known || (unconfirmed && now >= last_success_start + CONFIRM_DELAY)));
        }

        {
            std::lock_guard<std::mutex> lock(mutex);
            if(finishing != finish_now) continue;
            if(finish_now && (!pending || !was_connected || finish_failed))
            {
                finished = true;
                wake.notify_all();
            }
        }
        if(finish_now && (!pending || !was_connected || finish_failed))
        {
            std::unique_lock<std::mutex> lock(mutex);
            wake.wait(lock, [&] { return stop.load(); });
            break;
        }

        if(pending && (finish_now || now >= next_try) && now >= next_start && !stop.load())
        {
            const auto start = Clock::now();
            const bool confirm = !sender || finish_now || !is_known || !sender->canStream(wanted) ||
                                 start - last_success_start >= 1s || (unconfirmed && wanted == known);
            is_known = false;
            if(!wanted.sameChoice(delivered)) has_delivered = false;
            next_start = start + (confirm ? SEND_SPACING : FAST_SPACING);

            if(sender && !stop.load() && sender->send(wanted, stop, confirm))
            {
                known       = wanted;
                is_known    = true;
                unconfirmed = !confirm;
                last_success_start = start;
                if(confirm) delivered = wanted;
                has_delivered = confirm;
                was_connected = true;
                retry_index = 0;
                next_try    = Clock::time_point::min();
            }
            else
            {
                {
                    std::lock_guard<std::mutex> lock(mutex);
                    if(finishing) finish_failed = true;
                }
                next_try    = Clock::now() + RETRY_WAITS[retry_index];
                retry_index = std::min(retry_index + 1, std::size(RETRY_WAITS) - 1);
            }
            continue;
        }

        Clock::time_point deadline = now + POLL_INTERVAL;
        if(allowed && !waiting && is_known && unconfirmed && wanted == known)
            deadline = std::min(deadline, last_success_start + CONFIRM_DELAY);
        if(pending)
        {
            deadline = std::min(deadline, finish_now ? next_start : std::max(next_try, next_start));
        }

        std::unique_lock<std::mutex> lock(mutex);
        wake.wait_until(lock, deadline, [&] { return stop.load() || events != seen_events || finishing != finish_now; });
    }
}
