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
    bool              confirm;
};

struct Fake
{
    std::mutex              mutex;
    std::condition_variable changed;
    std::vector<Attempt>    attempts;           // guarded by mutex
    std::thread::id         worker_thread;      // guarded by mutex
    std::atomic<bool>       wrong_thread{false};

    std::atomic<int>        wanted{0};          // red channel of the wanted state
    std::atomic<int>        mode{0}, speed{0}, brightness{0};
    std::atomic<unsigned int> step{0};
    std::atomic<bool>       led_colour{true};
    std::atomic<bool>       fail{false};
    std::atomic<bool>       can_stream{false};
    std::atomic<bool>       link{true};
    std::atomic<bool>       send_connects{false};   // a send brings the link up
    std::atomic<int>        checks{0};
    std::atomic<int>        check_ms{0};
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

    bool canStream(const HueState&) const override { return fake.can_stream; }

    bool send(const HueState& state, const std::atomic<bool>& stop, bool confirm) override
    {
        const Clock::time_point start  = Clock::now();
        if(fake.send_connects.load())
        {
            fake.link = true;
        }
        const bool              result = !fake.fail.load() && fake.link.load();
        fake.seenOnThread();
        {
            std::lock_guard<std::mutex> lock(fake.mutex);
            fake.attempts.push_back({state, start, {}, confirm});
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
        return result && fake.link.load() && !stop.load();
    }

    bool connected(const std::atomic<bool>& stop) override
    {
        fake.seenOnThread();
        ++fake.checks;
        const auto end = Clock::now() + Millis(fake.check_ms.load());
        while(!stop.load() && Clock::now() < end)
        {
            std::this_thread::sleep_for(5ms);
        }
        return fake.link.load();
    }

private:
    Fake& fake;
};

static HueWorker makeWorker(Fake& fake, AfterLoss after_loss = AfterLoss::Wait)
{
    return HueWorker(
        [&fake]
        {
            fake.seenOnThread();
            std::this_thread::sleep_for(Millis(fake.read_ms.load()));
            HueState state;
            state.r = static_cast<unsigned char>(fake.wanted.load());
            state.mode = fake.mode;
            state.speed = fake.speed;
            state.brightness = fake.brightness;
            state.step = fake.step;
            state.led_colour = fake.led_colour;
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
        }, after_loss);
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

static void modesAndSteps()
{
    Fake f; f.led_colour = false; f.mode = 1;
    HueWorker w = makeWorker(f); w.start(); w.notify(Event::ModeApplied);
    bool ok = waitCount(f, 1, 1500ms);
    check("mode without LED colour sends on mode event", ok, 0);
    std::this_thread::sleep_for(200ms);
    f.led_colour = true; f.mode = 0; w.notify(Event::ModeApplied);
    std::this_thread::sleep_for(600ms);
    check("LED colour requires a colour event", ok && snapshot(f).size() == 1, 0);
    w.notify(Event::ColourApplied);
    ok = ok && waitCount(f, 2, 1500ms);
    f.speed = 3; w.notify(Event::ModeApplied);
    ok = ok && waitCount(f, 3, 1500ms);
    f.brightness = 4; w.notify(Event::ModeApplied);
    ok = ok && waitCount(f, 4, 1500ms);
    auto a = snapshot(f);
    check("speed and brightness changes send", ok && a.size() >= 4 && a[2].state.speed == 3 && a[3].state.brightness == 4, 0);
    f.step = 1;
    ok = ok && waitCount(f, 5, 1500ms);
    a = snapshot(f);
    check("step sends without event", ok && a.size() >= 5 && a[4].state.step == 1, 0);
}

static void stepLoss()
{
    for(bool led : {false, true})
    {
        Fake f; f.led_colour = led;
        HueWorker w = makeWorker(f); w.start();
        w.notify(led ? Event::ColourApplied : Event::ModeApplied);
        bool ok = waitCount(f, 1, 1500ms);
        std::this_thread::sleep_for(200ms);
        f.link = false; f.step = 1;
        w.notify(Event::ModeApplied);
        std::this_thread::sleep_for(600ms);
        f.link = true;
        std::this_thread::sleep_for(600ms);
        if(!led)
        {
            // The mode event coincident with loss counts for this state.
            check("mode event at loss counts without LED colour", ok && waitCount(f, 2, 3s), 0);
        }
        else
        {
            check("loss with new step and LED mode event waits", ok && snapshot(f).size() == 1, 0);
            f.step = 2; std::this_thread::sleep_for(600ms);
            check("steps do not end loss wait", snapshot(f).size() == 1, 0);
            w.notify(Event::ModeApplied); std::this_thread::sleep_for(400ms);
            check("LED mode event does not end loss wait", snapshot(f).size() == 1, 0);
            w.notify(Event::ColourApplied);
            check("colour event ends loss wait", waitCount(f, 2, 1500ms), 0);
        }
    }
    {
        Fake f; f.led_colour = false;
        HueWorker w = makeWorker(f); w.start(); w.notify(Event::ModeApplied);
        bool ok = waitCount(f, 1, 1500ms); std::this_thread::sleep_for(200ms);
        f.link = false; std::this_thread::sleep_for(2500ms);
        f.link = true; f.step = 1; std::this_thread::sleep_for(600ms);
        ok = ok && snapshot(f).size() == 1;
        w.notify(Event::ModeApplied);
        check("mode event ends loss wait without LED colour", ok && waitCount(f, 2, 1500ms), 0);
    }
}

// Power cut during an animation: a step fails before the lost link is noticed
static void failedStepThenLoss()
{
    Fake f;
    f.led_colour = false;
    HueWorker worker = makeWorker(f);
    worker.start();
    worker.notify(Event::ModeApplied);
    bool ok = waitCount(f, 1, 1500ms);
    std::this_thread::sleep_for(200ms);
    f.fail = true;
    f.step = 1;
    ok = ok && waitCount(f, 2, 1500ms);
    std::this_thread::sleep_for(200ms);
    f.link = false;
    std::this_thread::sleep_for(2500ms);
    const std::size_t before = snapshot(f).size();
    f.fail = false;
    f.link = true;
    f.step = 2;
    std::this_thread::sleep_for(3s);
    check("failed step, then loss: still waits", ok && snapshot(f).size() == before, static_cast<long>(before));
    worker.notify(Event::ModeApplied);
    check("failed step, then loss: mode event resumes", waitCount(f, before + 1, 1500ms), 0);
}

// A new choice that failed must still be retried after the loss
static void failedChoiceThenLoss()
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
    colour(f, worker, 1);                   // back to the first colour, not shown for sure
    std::this_thread::sleep_for(200ms);
    f.link = false;
    std::this_thread::sleep_for(2500ms);
    const std::size_t before = snapshot(f).size();
    f.fail = false;
    f.link = true;
    check("failed choice, then loss: keeps retrying", ok && waitCount(f, before + 1, 9s) && snapshot(f).back().state.r == 1, 0);
}

static void stepRetries()
{
    Fake f; f.fail = true;
    HueWorker w = makeWorker(f); w.start(); w.notify(Event::ColourApplied);
    const auto start = Clock::now();
    while(snapshot(f).size() < 4 && Clock::now() - start < 10s)
    {
        ++f.step; std::this_thread::sleep_for(300ms);
    }
    const auto a = snapshot(f);
    const long waits[] = {1000, 2000, 4000};
    check("step retries: four attempts", a.size() >= 4, since(start));
    for(std::size_t i = 1; i < a.size() && i <= 3; ++i)
        check("step retries: full pause", pause(a, i) >= waits[i - 1] && pause(a, i) < waits[i - 1] + 300, pause(a, i));
}

static void finishStep()
{
    Fake f; HueWorker w = makeWorker(f); w.start(); colour(f, w, 1);
    const bool sent = waitCount(f, 1, 1500ms); std::this_thread::sleep_for(200ms);
    f.step = 1; const auto start = Clock::now(); w.requestFinish(); w.waitFinished(start + 1s);
    check("finish ignores pending step", sent && snapshot(f).size() == 1 && since(start) < 500, since(start));
}

static void finishing()
{
    {
        Fake f; HueWorker w = makeWorker(f); w.start(); colour(f, w, 1);
        const bool sent = waitCount(f, 1, 1500ms); std::this_thread::sleep_for(200ms);
        f.wanted = 2; const auto start = Clock::now(); w.requestFinish(); w.waitFinished(start + 1s);
        const auto a = snapshot(f);
        check("finish: unannounced colour sent", sent && a.size() == 2 && a.back().state.r == 2 && a.back().end != Clock::time_point() && since(start) < 800, since(start));
    }
    {
        Fake f; HueWorker w = makeWorker(f); w.start(); colour(f, w, 1);
        const bool sent = waitCount(f, 1, 1500ms); std::this_thread::sleep_for(200ms);
        const auto start = Clock::now(); w.requestFinish(); w.waitFinished(start + 1s);
        check("finish: nothing pending", sent && snapshot(f).size() == 1 && since(start) < 100, since(start));
    }
    {
        Fake f; HueWorker w = makeWorker(f); w.start(); colour(f, w, 1);
        const bool sent = waitCount(f, 1, 1500ms); std::this_thread::sleep_for(200ms);
        f.link = false; f.wanted = 2; const auto start = Clock::now(); w.requestFinish(); w.waitFinished(start + 1s);
        check("finish: link down", sent && snapshot(f).size() == 1 && since(start) < 500, since(start));
    }
    {
        Fake f; HueWorker w = makeWorker(f); w.start(); f.wanted = 2;
        const auto start = Clock::now(); w.requestFinish(); w.waitFinished(start + 1s);
        check("finish: no colour applied", snapshot(f).empty() && f.creations == 0 && since(start) < 500, since(start));
    }
    {
        Fake f; f.send_ms = 5000; HueWorker w = makeWorker(f); w.start(); colour(f, w, 1);
        const bool sent = waitCount(f, 1, 1500ms); const auto start = Clock::now();
        w.requestFinish(); w.waitFinished(start + 200ms); const auto elapsed = since(start);
        const auto stopping = Clock::now(); w.requestStop(); w.join();
        check("finish: deadline and prompt stop", sent && elapsed >= 180 && elapsed < 500 && since(stopping) < 500, elapsed);
    }
    {
        Fake f; f.send_ms = 300; HueWorker w = makeWorker(f); w.start(); colour(f, w, 1);
        const bool sent = waitCount(f, 1, 1500ms); f.wanted = 2; const auto start = Clock::now();
        w.requestFinish(); w.waitFinished(start + 1s); const auto a = snapshot(f);
        check("finish: newer colour during send", sent && a.size() == 2 && a[0].state.r == 1 && a[1].state.r == 2 && a[1].end != Clock::time_point() && since(start) < 1000, since(start));
    }
    {
        Fake f; HueWorker w = makeWorker(f); w.start(); colour(f, w, 1);
        const bool sent = waitCount(f, 1, 1500ms); std::this_thread::sleep_for(200ms);
        f.fail = true; f.wanted = 2; const auto start = Clock::now(); w.requestFinish(); w.waitFinished(start + 1s);
        const auto a = snapshot(f);
        check("finish: failed send attempted once", sent && a.size() == 2 && a.back().state.r == 2 && a.back().end != Clock::time_point() && since(start) < 800, since(start));
    }
    {
        Fake f; HueWorker w = makeWorker(f); const auto start = Clock::now();
        w.requestFinish(); w.waitFinished(start + 1s);
        check("finish: never started", since(start) < 100, since(start));
    }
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
    check("send starts at least 50 ms apart", a.size() >= 6 && shortest >= 50, shortest);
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

static void waitIdleLoss()
{
    Fake f;
    HueWorker worker = makeWorker(f);
    worker.start();
    colour(f, worker, 10);
    bool ok = waitCount(f, 1, 1500ms);
    std::this_thread::sleep_for(300ms);
    f.link = false;
    std::this_thread::sleep_for(3s);
    f.link = true;
    worker.notify(Event::ModeApplied);
    f.wanted = 11;
    std::this_thread::sleep_for(3s);
    ok = ok && snapshot(f).size() == 1;
    colour(f, worker, 10);
    ok = ok && waitCount(f, 2, 2s);
    const auto a = snapshot(f);
    check("wait: idle loss waits for same colour event", ok && a.size() == 2 && a.back().state.r == 10, 0);
    const auto start = Clock::now();
    worker.requestStop();
    worker.join();
    check("stop while waiting or after recovery", since(start) < 1000 && !f.wrong_thread, since(start));
}

static void eventBeforeLossCheck()
{
    Fake f;
    HueWorker worker = makeWorker(f);
    worker.start();
    colour(f, worker, 10);
    bool ok = waitCount(f, 1, 1500ms);
    std::this_thread::sleep_for(300ms);
    f.link = false;
    colour(f, worker, 10);
    std::this_thread::sleep_for(700ms);
    f.link = true;
    ok = ok && waitCount(f, 3, 4s);
    check("wait: colour event at loss retries", ok && snapshot(f).back().state.r == 10, 0);
}

static void lossDuringSend()
{
    Fake f;
    HueWorker worker = makeWorker(f);
    worker.start();
    colour(f, worker, 1);
    bool ok = waitCount(f, 1, 1500ms);
    std::this_thread::sleep_for(300ms);
    f.send_ms = 700;
    colour(f, worker, 2);
    ok = ok && waitCount(f, 2, 1500ms);
    f.link = false;
    std::this_thread::sleep_for(1s);
    f.link = true;
    ok = ok && waitCount(f, 3, 4s);
    check("wait: loss during send retries unsent state", ok && snapshot(f).back().state.r == 2, 0);
}

// The first send connects, and the link drops before the next check
static void lossBeforeFirstCheck()
{
    Fake f;
    f.link = false;
    f.send_connects = true;
    HueWorker worker = makeWorker(f);
    worker.start();
    colour(f, worker, 10);
    bool ok = waitCount(f, 1, 1500ms);
    std::this_thread::sleep_for(300ms);
    f.link = false;
    worker.notify(Event::ModeApplied);
    std::this_thread::sleep_for(1s);
    f.link = true;
    ok = ok && snapshot(f).size() == 1;
    colour(f, worker, 10);
    check("loss right after the first send is noticed", ok && waitCount(f, 2, 2s), 0);
}

static void lossWhileUnsent()
{
    Fake f;
    HueWorker worker = makeWorker(f);
    worker.start();
    colour(f, worker, 1);
    bool ok = waitCount(f, 1, 1500ms);
    std::this_thread::sleep_for(700ms);
    f.fail = true;
    colour(f, worker, 2);
    ok = ok && waitCount(f, 2, 1500ms);
    std::this_thread::sleep_for(200ms);
    f.link = false;
    ok = ok && waitCount(f, 4, 6s);     // retries go on while the link is down
    f.fail = false;
    f.link = true;
    ok = ok && waitCount(f, 5, 6s);
    check("wait: loss with an unsent colour keeps retrying", ok && snapshot(f).back().state.r == 2, 0);
}

static void initiallyDisconnected()
{
    Fake f;
    f.link = false;
    HueWorker worker = makeWorker(f);
    worker.start();
    colour(f, worker, 1);
    bool ok = waitCount(f, 2, 3s);
    f.link = true;
    ok = ok && waitCount(f, 3, 4s);
    check("initially disconnected: normal attempts and retries", ok, 0);
}

static void restoreIdleLoss()
{
    Fake f;
    HueWorker worker = makeWorker(f, AfterLoss::Restore);
    worker.start();
    colour(f, worker, 10);
    bool ok = waitCount(f, 1, 1500ms);
    std::this_thread::sleep_for(300ms);
    f.link = false;
    ok = ok && waitCount(f, 2, 3s);
    f.link = true;
    ok = ok && waitCount(f, 3, 4s);
    check("restore: idle loss resends without event", ok && snapshot(f).back().state.r == 10, 0);
}

static void stopWaiting()
{
    Fake f;
    HueWorker worker = makeWorker(f);
    worker.start();
    colour(f, worker, 1);
    bool ok = waitCount(f, 1, 1500ms);
    std::this_thread::sleep_for(300ms);
    f.link = false;
    std::this_thread::sleep_for(2500ms);
    ok = ok && snapshot(f).size() == 1 && f.checks >= 2;
    const auto start = Clock::now();
    worker.requestStop();
    worker.join();
    check("stop while waiting after loss", ok && since(start) < 1000, since(start));
}

static void idleChecksAndStop()
{
    Fake f;
    HueWorker worker = makeWorker(f);
    worker.start();
    colour(f, worker, 1);
    bool ok = waitCount(f, 1, 1500ms);
    std::this_thread::sleep_for(4500ms);
    check("idle: connected checked about every 2 seconds", ok && f.checks >= 3 && f.checks <= 4 && !f.wrong_thread, f.checks);
    f.check_ms = 5000;
    const int before = f.checks;
    worker.notify(Event::ModeApplied);
    const auto deadline = Clock::now() + 1s;
    while(f.checks == before && Clock::now() < deadline) std::this_thread::sleep_for(5ms);
    const bool checking = f.checks > before;
    const auto start = Clock::now();
    worker.requestStop();
    worker.join();
    check("stop during slow connected check", checking && since(start) < 1000, since(start));
}

static void streamRate()
{
    Fake f; f.send_ms = 0; f.can_stream = true;
    HueWorker w = makeWorker(f); w.start();
    for(int i = 0; i < 200; ++i)
    {
        colour(f, w, i % 255);
        std::this_thread::sleep_for(10ms);
    }
    bool ok;
    {
        std::unique_lock<std::mutex> lock(f.mutex);
        ok = f.changed.wait_for(lock, 2s, [&] { return !f.attempts.empty() && f.attempts.back().state.r == 199 && f.attempts.back().confirm; });
    }
    auto a = snapshot(f);
    const auto before = a.size();
    std::this_thread::sleep_for(200ms);
    a = snapshot(f);
    bool spacing = true, fast = a.size() > 2 && a.front().confirm;
    for(std::size_t i = 1; i < a.size(); ++i)
    {
        spacing = spacing && a[i].start - a[i-1].start >= (a[i-1].confirm ? 50ms : 25ms);
        if(i + 1 < a.size()) fast = fast && !a[i].confirm;
    }
    const auto quiet = a.size() > 1 ? ms(a.back().start - a[a.size()-2].start) : 0;
    check("stream exceeds 25 sends per second", a.size() > 52, a.size());
    check("stream spacing and fast writes", ok && spacing && fast, 0);
    check("last colour confirmed after quiet", ok && a.back().confirm && a.back().state.r == 199 && quiet >= 500 && quiet <= 650 && a.size() == before, quiet);
}

static void streamSingle()
{
    Fake f; f.send_ms = 0; f.can_stream = true;
    HueWorker w = makeWorker(f); w.start(); colour(f, w, 9);
    bool ok = waitCount(f, 1, 1s); std::this_thread::sleep_for(750ms);
    const auto a = snapshot(f);
    check("single click confirmed once", ok && a.size() == 1 && a[0].confirm, a.size());
}

static void streamDisabled()
{
    Fake f; f.send_ms = 0;
    HueWorker w = makeWorker(f); w.start();
    for(int i = 0; i < 50; ++i) { colour(f, w, i); std::this_thread::sleep_for(10ms); }
    std::this_thread::sleep_for(200ms);
    const auto a = snapshot(f); bool ok = a.size() > 2;
    for(std::size_t i = 0; i < a.size(); ++i)
        ok = ok && a[i].confirm && (!i || a[i].start - a[i-1].start >= 50ms);
    check("non-streaming sends confirmed and spaced", ok, a.size());
}

static void streamLoss()
{
    for(bool confirmed : {false, true})
    {
        Fake f; f.send_ms = 0; f.can_stream = true;
        HueWorker w = makeWorker(f); w.start(); colour(f, w, 1);
        bool ok = waitCount(f, 1, 1s); colour(f, w, 2);
        ok = ok && waitCount(f, 2, 1s);
        if(confirmed) ok = ok && waitCount(f, 3, 1s);
        f.link = false; w.notify(Event::ModeApplied);
        if(!confirmed) ok = ok && waitCount(f, 3, 1s);
        else std::this_thread::sleep_for(200ms);
        f.link = true;
        if(confirmed)
        {
            std::this_thread::sleep_for(1400ms);
            check("loss after confirmation waits", ok && snapshot(f).size() == 3, 0);
        }
        else
        {
            ok = ok && waitCount(f, 4, 3s);
            auto a = snapshot(f);
            check("loss before confirmation retries without event", ok && a.back().state.r == 2 && a.back().confirm, 0);
        }
    }
}

static void streamFinish()
{
    for(bool change : {false, true})
    {
    Fake f; f.send_ms = 0; f.can_stream = true;
    HueWorker w = makeWorker(f); w.start(); colour(f, w, 1);
    bool ok = waitCount(f, 1, 1s); colour(f, w, 2);
    ok = ok && waitCount(f, 2, 1s);
    const auto start = Clock::now(); if(change) colour(f, w, 3); w.requestFinish();
    w.waitFinished(Clock::now() + 1s);
    auto a = snapshot(f);
    check(change ? "finish confirms changed colour promptly" : "finish confirms unconfirmed colour promptly", ok && a.size() == 3 && a.back().confirm && a.back().state.r == (change ? 3 : 2) && since(start) < 500 && a.back().start - a[1].start >= 25ms, since(start));
    }
}

static void streamFailure()
{
    Fake f; f.send_ms = 0; f.can_stream = true;
    HueWorker w = makeWorker(f); w.start(); colour(f, w, 1);
    bool ok = waitCount(f, 1, 1s); f.fail = true; colour(f, w, 2);
    ok = ok && waitCount(f, 2, 1s); std::this_thread::sleep_for(50ms); f.fail = false;
    ok = ok && waitCount(f, 3, 2s); auto a = snapshot(f);
    check("failed fast send retries confirmed after 1s", ok && !a[1].confirm && a[2].confirm && a[2].start - a[1].end >= 1s, ok ? pause(a, 2) : 0);
}

static void streamBlack()
{
    Fake f; f.send_ms = 0; f.can_stream = true;
    HueWorker w = makeWorker(f); w.start(); colour(f, w, 1);
    bool ok = waitCount(f, 1, 1s); colour(f, w, 0);
    ok = ok && waitCount(f, 3, 2s); auto a = snapshot(f);
    check("stream ending in black is confirmed", ok && !a[1].confirm && a[2].confirm && a[2].state.r == 0, 0);
}

int main(int argc, char** argv)
{
    const struct
    {
        const char* name;
        void (*run)();
    } tests[] =
    {
        {"stream-rate",       streamRate},
        {"stream-single",     streamSingle},
        {"stream-disabled",   streamDisabled},
        {"stream-loss",       streamLoss},
        {"stream-finish",     streamFinish},
        {"stream-failure",    streamFailure},
        {"stream-black",      streamBlack},
        {"modes-steps",       modesAndSteps},
        {"step-loss",         stepLoss},
        {"failed-step-loss",  failedStepThenLoss},
        {"failed-choice-loss", failedChoiceThenLoss},
        {"step-retries",      stepRetries},
        {"finish-step",       finishStep},
        {"finishing",         finishing},
        {"lifecycle",         lifecycle},
        {"black",             black},
        {"burst",             burst},
        {"pacing",            pacing},
        {"lost-event",        lostEvent},
        {"failed-then-back",  failedThenBack},
        {"stopping",          stopping},
        {"no-lock-held",      noLockHeld},
        {"wait-idle-loss",    waitIdleLoss},
        {"event-before-loss", eventBeforeLossCheck},
        {"loss-during-send",  lossDuringSend},
        {"loss-before-check", lossBeforeFirstCheck},
        {"loss-while-unsent", lossWhileUnsent},
        {"initially-down",    initiallyDisconnected},
        {"restore-idle",      restoreIdleLoss},
        {"stop-waiting",      stopWaiting},
        {"idle-checks-stop",  idleChecksAndStop},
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
