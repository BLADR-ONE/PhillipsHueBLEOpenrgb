/*---------------------------------------------------------*\
| main.cpp                                                  |
|                                                           |
|   HueWorker timing and concurrency checks with a slow     |
|   fake sender and the real default times                  |
|   Arguments: names of tests to run (default: all)         |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

#include "../../src/HueWorker.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <iostream>
#include <thread>
#include <vector>

using namespace std::chrono_literals;
using Clock  = std::chrono::steady_clock;
using Millis = std::chrono::milliseconds;
using Event  = HueWorker::Event;

struct Attempt
{
    HueState          state;
    Clock::time_point start;
    Clock::time_point end;
};

struct Fake
{
    std::mutex              mutex;
    std::condition_variable changed;
    std::vector<Attempt>    attempts;           // guarded by mutex
    std::thread::id         worker_thread;      // guarded by mutex
    bool                    wrong_thread = false;

    std::atomic<int>        wanted{0};          // red channel of the wanted state
    std::atomic<bool>       fail{false};
    std::atomic<bool>       no_sender{false};
    std::atomic<int>        send_ms{100};
    std::atomic<int>        read_ms{0};
    std::atomic<int>        creations{0};
    std::atomic<int>        destructions{0};

    // Read, create, send and destroy must all happen on one thread
    void seenOnThread()
    {
        std::lock_guard<std::mutex> lock(mutex);
        if(worker_thread == std::thread::id())
        {
            worker_thread = std::this_thread::get_id();
        }
        wrong_thread = wrong_thread || worker_thread != std::this_thread::get_id();
    }
};

class FakeSender : public HueSender
{
public:
    explicit FakeSender(Fake& f) : fake(f) {}

    ~FakeSender() override
    {
        fake.seenOnThread();
        ++fake.destructions;
    }

    bool send(const HueState& state, const std::atomic<bool>& stop) override
    {
        const Clock::time_point start  = Clock::now();
        const bool              result = !fake.fail.load();
        fake.seenOnThread();
        {
            std::lock_guard<std::mutex> lock(fake.mutex);
            fake.attempts.push_back({state, start, {}});
        }
        fake.changed.notify_all();

        const Clock::time_point end = start + Millis(fake.send_ms.load());
        while(!stop.load() && Clock::now() < end)
        {
            std::this_thread::sleep_for(5ms);
        }
        {
            std::lock_guard<std::mutex> lock(fake.mutex);
            fake.attempts.back().end = Clock::now();
        }
        return result && !stop.load();
    }

private:
    Fake& fake;
};

static HueWorker makeWorker(Fake& fake)
{
    return HueWorker(
        [&fake]
        {
            fake.seenOnThread();
            std::this_thread::sleep_for(Millis(fake.read_ms.load()));
            HueState state;
            state.r = static_cast<unsigned char>(fake.wanted.load());
            return state;
        },
        [&fake]() -> std::unique_ptr<HueSender>
        {
            fake.seenOnThread();
            ++fake.creations;
            if(fake.no_sender.load())
            {
                return nullptr;
            }
            return std::make_unique<FakeSender>(fake);
        });
}

static void colour(Fake& fake, HueWorker& worker, int value)
{
    fake.wanted = value;
    worker.notify(Event::ColourApplied);
}

static bool waitCount(Fake& fake, std::size_t count, Millis timeout)
{
    std::unique_lock<std::mutex> lock(fake.mutex);
    return fake.changed.wait_for(lock, timeout, [&] { return fake.attempts.size() >= count; });
}

static std::vector<Attempt> snapshot(Fake& fake)
{
    std::lock_guard<std::mutex> lock(fake.mutex);
    return fake.attempts;
}

static long ms(Clock::duration d)
{
    return static_cast<long>(std::chrono::duration_cast<Millis>(d).count());
}

static long since(Clock::time_point start)
{
    return ms(Clock::now() - start);
}

// Pause between the end of attempt i-1 and the start of attempt i
static long pause(const std::vector<Attempt>& a, std::size_t i)
{
    return ms(a[i].start - a[i - 1].end);
}

static int failures = 0;

static bool check(const char* name, bool pass, long measured)
{
    std::cout << (pass ? "PASS " : "FAIL ") << name << " (" << measured << " ms)" << std::endl;
    if(!pass)
    {
        ++failures;
    }
    return pass;
}

static void lifecycle()
{
    Fake f;
    const Clock::time_point start = Clock::now();
    {
        HueWorker never_started = makeWorker(f);
    }
    HueWorker worker = makeWorker(f);
    worker.requestStop();
    worker.requestStop();
    worker.join();
    worker.join();
    worker.start();
    colour(f, worker, 1);
    std::this_thread::sleep_for(100ms);
    worker.join();
    check("stop before start: nothing is created", f.creations == 0, since(start));

    Fake g;
    HueWorker twice = makeWorker(g);
    twice.start();
    twice.start();
    colour(g, twice, 1);
    const bool sent = waitCount(g, 1, 1500ms);
    twice.requestStop();
    twice.requestStop();
    twice.join();
    twice.join();
    check("repeated start, stop and join", sent && g.creations == 1 && g.destructions == 1 && !g.wrong_thread, since(start));
}

static void black()
{
    Fake f;
    HueWorker worker = makeWorker(f);
    worker.start();
    Clock::time_point start = Clock::now();
    worker.notify(Event::ModeApplied);
    std::this_thread::sleep_for(700ms);
    check("mode event with starting black sends nothing", snapshot(f).empty(), since(start));

    start = Clock::now();
    worker.notify(Event::ColourApplied);
    const bool sent = waitCount(f, 1, 1500ms);
    std::vector<Attempt> a = snapshot(f);
    check("explicit black then sends off", sent && a[0].state == HueState(), sent ? ms(a[0].start - start) : -1);

    start = Clock::now();
    std::this_thread::sleep_for(700ms);
    worker.notify(Event::ColourApplied);
    worker.notify(Event::ModeApplied);
    std::this_thread::sleep_for(700ms);
    check("nothing is sent when nothing changed", snapshot(f).size() == 1, since(start));
}

static void burst()
{
    Fake f;
    f.send_ms = 700;
    HueWorker worker = makeWorker(f);
    worker.start();
    const Clock::time_point start = Clock::now();
    colour(f, worker, 1);
    const bool first = waitCount(f, 1, 1500ms);
    for(int i = 2; i <= 20; ++i)
    {
        colour(f, worker, i);
    }
    const bool second = waitCount(f, 2, 2200ms);
    std::this_thread::sleep_for(1500ms);
    const std::vector<Attempt> a = snapshot(f);
    check("last state of a burst is sent, no backlog", first && second && a.size() == 2 && a[1].state.r == 20, since(start));
}

static void pacing()
{
    Fake f;
    f.send_ms = 10;
    HueWorker worker = makeWorker(f);
    worker.start();
    const Clock::time_point start = Clock::now();
    int value = 0;
    while(Clock::now() - start < 3s)
    {
        value = value % 200 + 1;
        colour(f, worker, value);
        std::this_thread::sleep_for(20ms);
    }
    std::this_thread::sleep_for(800ms);
    const std::vector<Attempt> a = snapshot(f);
    long shortest = 1000000;
    for(std::size_t i = 1; i < a.size(); ++i)
    {
        shortest = std::min(shortest, ms(a[i].start - a[i - 1].start));
    }
    check("send starts at least 500 ms apart", a.size() >= 6 && shortest >= 500, shortest);
    check("last state after constant changes is sent", !a.empty() && a.back().state.r == value, since(start));
}

static void lostEvent()
{
    Fake f;
    f.send_ms = 700;
    HueWorker worker = makeWorker(f);
    worker.start();
    colour(f, worker, 1);
    const bool first = waitCount(f, 1, 1500ms);
    Clock::time_point start = Clock::now();
    f.wanted = 2;
    const bool second = waitCount(f, 2, 2200ms);
    std::vector<Attempt> a = snapshot(f);
    check("change during a send without wake-up is sent", first && second && a[1].state.r == 2, since(start));

    std::this_thread::sleep_for(1000ms);
    start = Clock::now();
    f.wanted = 3;
    const bool third = waitCount(f, 3, 1500ms);
    a = snapshot(f);
    check("idle change without wake-up is sent", third && a[2].state.r == 3 && since(start) < 500, since(start));
}

static void failedThenBack()
{
    Fake f;
    HueWorker worker = makeWorker(f);
    worker.start();
    colour(f, worker, 1);
    bool ok = waitCount(f, 1, 1500ms);
    std::this_thread::sleep_for(200ms);
    f.fail = true;
    colour(f, worker, 2);
    ok = ok && waitCount(f, 2, 1500ms);
    std::this_thread::sleep_for(200ms);
    f.fail = false;
    const Clock::time_point start = Clock::now();
    colour(f, worker, 1);
    ok = ok && waitCount(f, 3, 2500ms);
    const std::vector<Attempt> a = snapshot(f);
    check("A succeeds, B fails, back to A: A is sent again", ok && a[2].state.r == 1, since(start));
}

static void unchangedRetries()
{
    Fake f;
    f.fail = true;
    HueWorker worker = makeWorker(f);
    worker.start();
    worker.notify(Event::ColourApplied);
    const bool all = waitCount(f, 7, 70000ms);
    const std::vector<Attempt> a = snapshot(f);
    const long waits[] = {1000, 2000, 4000, 8000, 16000, 30000};
    for(std::size_t i = 1; i < a.size() && i <= 6; ++i)
    {
        check("unchanged state: full retry pause", pause(a, i) >= waits[i - 1] && pause(a, i) < waits[i - 1] + 300, pause(a, i));
    }
    check("unchanged state: whole retry sequence seen", all, all ? ms(a[6].start - a[0].start) : -1);

    std::this_thread::sleep_for(500ms);
    const Clock::time_point start = Clock::now();
    worker.requestStop();
    worker.join();
    check("stop during a 30 s retry pause", since(start) < 1000, since(start));
}

static void changingRetries()
{
    Fake f;
    f.fail = true;
    f.send_ms = 200;
    HueWorker worker = makeWorker(f);
    worker.start();
    colour(f, worker, 1);
    const Clock::time_point begin = Clock::now();
    for(int i = 2; snapshot(f).size() < 6 && Clock::now() - begin < 20s; ++i)
    {
        colour(f, worker, i % 200);
        std::this_thread::sleep_for(50ms);
    }
    std::vector<Attempt> a = snapshot(f);
    if(!check("constant changes: six attempts", a.size() >= 6, since(begin)))
    {
        return;
    }
    // A 1 s pause pushed back by the changes would show up here
    check("constant changes: 1 s retry not pushed back", pause(a, 1) >= 1000 && pause(a, 1) < 1300, pause(a, 1));
    for(std::size_t i = 2; i < 6; ++i)
    {
        check("constant changes: pause capped at 2 s", pause(a, i) >= 2000 && pause(a, i) < 2300, pause(a, i));
    }

    // One last change while the sixth send is running: one more capped attempt,
    // then the sequence is still at 30 s
    colour(f, worker, 200);
    const bool stopped = waitCount(f, 8, 36000ms);
    if(!check("changes stop: two more attempts", stopped, since(begin)))
    {
        return;
    }
    a = snapshot(f);
    check("last change: pause capped at 2 s", pause(a, 6) >= 2000 && pause(a, 6) < 2300, pause(a, 6));
    check("changes do not restart the sequence", pause(a, 7) >= 30000 && pause(a, 7) < 30300, pause(a, 7));

    std::this_thread::sleep_for(500ms);
    f.fail = false;
    const Clock::time_point changed = Clock::now();
    f.wanted = 201;                                 // no notify
    const bool ninth = waitCount(f, 9, 3500ms);
    if(!check("one change: attempt after it", ninth, since(changed)))
    {
        return;
    }
    a = snapshot(f);
    const long moved = ms(a[8].start - changed);
    check("one change in a long pause: retry within 2 s", moved >= 2000 && moved < 2500, moved);

    std::this_thread::sleep_for(700ms);
    f.fail = true;
    colour(f, worker, 202);
    const bool eleventh = waitCount(f, 11, 3000ms);
    if(!check("after success: two more failures", eleventh, since(changed)))
    {
        return;
    }
    a = snapshot(f);
    check("success restarts the sequence at 1 s", pause(a, 10) >= 1000 && pause(a, 10) < 1300, pause(a, 10));
}

static void stopping()
{
    Fake f;
    f.send_ms = 5000;
    Clock::time_point start;
    bool sending;
    {
        HueWorker worker = makeWorker(f);
        worker.start();
        colour(f, worker, 1);
        sending = waitCount(f, 1, 1500ms);
        start = Clock::now();
    }
    check("destructor stops and joins during a send", sending && since(start) < 1000 && f.destructions == 1 && !f.wrong_thread, since(start));

    Fake a;
    Fake b;
    a.send_ms = 5000;
    b.send_ms = 5000;
    HueWorker one = makeWorker(a);
    HueWorker two = makeWorker(b);
    one.start();
    two.start();
    colour(a, one, 1);
    colour(b, two, 1);
    sending = waitCount(a, 1, 1500ms) && waitCount(b, 1, 1500ms);
    start = Clock::now();
    one.requestStop();
    two.requestStop();
    one.join();
    two.join();
    check("two workers stopped together during sends", sending && since(start) < 1000, since(start));

    Fake n;
    n.no_sender = true;
    HueWorker retrying = makeWorker(n);
    retrying.start();
    colour(n, retrying, 1);
    std::this_thread::sleep_for(1500ms);
    start = Clock::now();
    retrying.requestStop();
    retrying.join();
    check("stop during creation retry", n.creations == 2 && since(start) < 1000, since(start));
}

static void noLockHeld()
{
    Fake f;
    f.send_ms = 1000;
    HueWorker worker = makeWorker(f);
    worker.start();
    colour(f, worker, 1);
    const bool sending = waitCount(f, 1, 1500ms);
    Clock::time_point start = Clock::now();
    worker.notify(Event::ColourApplied);
    check("notify does not wait for a send", sending && since(start) < 100, since(start));

    f.read_ms = 500;
    std::this_thread::sleep_for(1500ms);            // the worker is now almost always reading
    start = Clock::now();
    worker.notify(Event::ColourApplied);
    worker.requestStop();
    check("notify and requestStop do not wait for a read", since(start) < 100, since(start));
}

int main(int argc, char** argv)
{
    const struct
    {
        const char* name;
        void (*run)();
    } tests[] =
    {
        {"lifecycle",         lifecycle},
        {"black",             black},
        {"burst",             burst},
        {"pacing",            pacing},
        {"lost-event",        lostEvent},
        {"failed-then-back",  failedThenBack},
        {"stopping",          stopping},
        {"no-lock-held",      noLockHeld},
        {"unchanged-retries", unchangedRetries},
        {"changing-retries",  changingRetries},
    };

    int ran = 0;
    for(const auto& test : tests)
    {
        bool wanted = argc < 2;
        for(int i = 1; i < argc; ++i)
        {
            wanted = wanted || std::strcmp(argv[i], test.name) == 0;
        }
        if(wanted)
        {
            std::cout << "--- " << test.name << std::endl;
            test.run();
            ++ran;
        }
    }
    std::cout << ran << " test groups, " << failures << " failed checks" << std::endl;
    return (failures || ran == 0) ? 1 : 0;
}
