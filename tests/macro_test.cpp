#include "../src/playback/replay.hpp"
#include "../src/playback/music_seek.hpp"

#include <cstdlib>
#include <iostream>
#include <sstream>

namespace {
    using namespace trbot;

    void check(bool passed, char const* message) {
        if (!passed) {
            std::cerr << "FAIL: " << message << '\n';
            std::exit(EXIT_FAILURE);
        }
    }

    void expectInvalid(std::string const& text, int line) {
        std::istringstream input(text);
        auto result = parseMacro(input);
        auto error = std::get_if<std::string>(&result);
        check(error && error->starts_with("Line " + std::to_string(line) + ":"), text.c_str());
    }

    void testFormat() {
        std::istringstream sample("240\r\n10 1 0\r\n24 0 0\r\n24 1 1\r\n29 0 1");
        auto result = parseMacro(sample);
        auto macro = std::get_if<Macro>(&result);
        check(macro && macro->fps == 240 && macro->events == std::vector<Event>{
            {10, true, false}, {24, false, false}, {24, true, true}, {29, false, true}
        }, "reference TXT, CRLF and no trailing newline");

        std::istringstream repeated("3333\n0 1 1\n0 1 0\n0 0 0\n0 1 0\n0 1 0\n");
        result = parseMacro(repeated);
        macro = std::get_if<Macro>(&result);
        check(macro && macro->fps == 3333 && macro->events == std::vector<Event>{
            {0, true, true}, {0, true, false}, {0, false, false}, {0, true, false}, {0, true, false}
        }, "P2 before P1, same-frame edges and duplicates");

        for (auto header : {"1", "10000", "52860", "638115", "1000000"}) {
            std::istringstream input(std::string(header) + "\n18446744073709551614 1 0");
            auto valid = parseMacro(input);
            auto parsed = std::get_if<Macro>(&valid);
            check(parsed && parsed->events.front().frame == UINT64_MAX - 1,
                  "supported TPS boundaries and 64-bit frame");
        }
        for (auto header : {"", "0", "-1", "240.5", "1000001", "4294967296", "240 1"}) {
            expectInvalid(std::string(header) + "\n1 1 0\n", 1);
        }
        expectInvalid("", 1);
        expectInvalid("240\n", 2);
        expectInvalid("1\n18446744073709551615 1 0", 2);
        expectInvalid("240\n" + std::string(100, '1'), 2);
        for (auto row : {"", "0 1 1", "2 2 0", "2 1 2", "2 1", "2 1 0 0", "-1 1 0",
                         "abc 1 0", "18446744073709551616 0 1"}) {
            expectInvalid(std::string("240\n1 1 0\n") + row + "\n", 3);
        }
    }

    void testTimeline() {
        Macro const macro{240, {
            {0, true, true}, {0, true, false}, {0, false, false}, {0, true, false},
            {3, false, true}, {4, false, false}
        }};
        Timeline timeline;
        std::vector<Event> sent;
        auto send = [&](Event const& event) { sent.push_back(event); };
        std::vector<bool> released;
        auto sendUp = [&](bool p2) { released.push_back(p2); };

        check(!timeline.advance(macro, 1, send) && sent.empty(), "must begin at frame zero");
        check(timeline.advance(macro, 0, send) && timeline.step == 0 &&
              timeline.cursor == 4 && timeline.held[0] && timeline.held[1],
              "frame zero with simultaneous presses");
        check(!timeline.advance(macro, 0, send) && !timeline.advance(macro, 2, send) &&
              timeline.step == 0 && sent.size() == 4, "reject duplicate and skipped empty ticks");
        check(timeline.advance(macro, 1, send) && timeline.advance(macro, 2, send) &&
              timeline.advance(macro, 3, send) && timeline.step == 3 &&
              timeline.held[0] && !timeline.held[1], "tick through empty frames");
        check(timeline.advance(macro, 4, send) && timeline.advance(macro, 5, send) &&
              sent == macro.events && !timeline.held[0], "ordered output and EOF");
        timeline.release(sendUp);
        check(released.empty(), "no extra releases after EOF");

        timeline = {};
        sent.clear();
        check(timeline.advance(macro, 0, send) && timeline.cursor == 4, "restart at zero");
        check(!timeline.advance(macro, 4, send) && sent.size() == 4 && timeline.cursor == 4,
              "missed event prevents late and subsequent output");
        timeline.release(sendUp);
        timeline.release(sendUp);
        check(released == std::vector<bool>{false, true} && !timeline.held[0] &&
              !timeline.held[1] && timeline.cursor == 4, "stop releases each held channel once");

        timeline = {};
        for (unsigned frame = 0; frame <= 3; ++frame) {
            check(timeline.advance(macro, frame, send), "continuous playback");
        }
        check(!timeline.advance(macro, 2, send), "reject decreasing frame numbers");
        released.clear();
        timeline.release(sendUp);
        check(released == std::vector<bool>{false} && timeline.step == 3,
              "death releases only P1 and retains the last step");

        timeline = {};
        sent.clear();
        Macro const fast{3333, {{273, true, false}, {273, false, false}, {274, true, true}}};
        for (unsigned frame = 0; frame < 273; ++frame) {
            check(timeline.advance(fast, frame, send) && sent.empty(), "no early events");
        }
        check(timeline.advance(fast, 273, send) && sent.size() == 2 &&
              !timeline.held[0] && !timeline.held[1], "same-tick press and release");
        check(timeline.advance(fast, 274, send) && sent == fast.events &&
              timeline.step == 274 && timeline.held[1], "adjacent ticks stay separate");
    }

    void testOffsets() {
        Macro const macro{3333, {
            {273, true, false}, {273, false, false}, {1749, true, false}, {1749, false, false},
            {2997, true, false}, {2997, false, false}, {3044, true, false}, {3044, false, false},
            {3158, true, false}, {4686, false, false}
        }};
        for (int offset : {0, -2, 3}) {
            Timeline timeline;
            timeline.offset = offset;
            std::vector<Event> sent;
            for (int frame = 0; frame <= 4690; ++frame) {
                check(timeline.advance(macro, frame, [&](Event const& event) {
                    check(frame == static_cast<int>(event.frame) + offset,
                          "offset in original macro ticks");
                    sent.push_back(event);
                }), "offset playback");
                if (frame == 3333) {
                    check(timeline.cursor == 9 && timeline.held[0] && !timeline.held[1],
                          "P1 is holding between the ninth and tenth events");
                }
            }
            check(sent == macro.events && !timeline.held[0], "offset preserves event order");
        }

        Timeline timeline;
        timeline.offset = -2;
        Macro const nearStart{240, {{0, true, true}, {1, true, false}, {2, false, true}}};
        std::vector<Event> sent;
        check(timeline.advance(nearStart, 0, [&](Event const& event) { sent.push_back(event); })
              && sent == nearStart.events, "negative offset clamps to zero in file order");
        timeline = {};
        timeline.offset = 2;
        Macro const overflow{3333, {{0, true, true}, {UINT64_MAX - 1, false, true}}};
        check(!timeline.advance(overflow, 0, [](Event const&) {}) && timeline.cursor == 0,
              "reject overflowing offsets before playback");
    }

    void testPlaybackClock() {
        for (auto fps : {30, 60, 120, 360, 5000}) {
            for (float speed : {1.f, 2.f, 4.f, 8.f}) {
                PlaybackClock clock;
                clock.reset(3333);
                for (int i = 0; i < fps; ++i) {
                    clock.addTime(1. / fps, speed);
                    while (auto dt = clock.takeStep(1.f)) {
                        check(dt == 1.f / 3333 && clock.tickStart() && clock.tick() == clock.steps,
                              "one physics step per source tick");
                        ++clock.steps;
                    }
                }
                check(clock.steps == 3333 * static_cast<unsigned>(speed),
                      "render frequency does not alter tick count");
            }
        }
        PlaybackClock clock;
        clock.reset(3333);
        clock.addTime(.5 / 3333, 1);
        check(clock.takeStep(.5f) == .5f / 3333 && clock.takeStep(.5f) == 0.f,
              "apply slow time warp exactly once");
        clock.reset(60);
        clock.addTime(1. / 60, 1);
        while (clock.takeStep(1.f)) {
            check(clock.tick() == 0 && clock.tickStart() == (clock.steps == 0),
                  "slow recordings keep integral substeps");
            ++clock.steps;
        }
        check(clock.tick() == 1 && clock.tickStart(), "slow recording interval");
        clock.addTime(.1, 8.f);
        clock.reset(3333);
        check(clock.steps == 0 && clock.takeStep(1) == 0, "no time debt on retry");
        TimingOptions timing;
        clock.reset(240);
        clock.addFrame(1. / 60, 1, timing, 40.);
        clock.addFrame(1. / 60, 1, timing, 40.25);
        check(clock.budget == 8 && timing.lockFPS, "default respects engine dt");
        timing.setRealTime(true);
        clock.suspend();
        clock.addFrame(4., 1, timing, 34., true);
        check(clock.budget == 4, "exclude loading time before first gameplay tick");
        clock.suspend();
        clock.addFrame(1. / 60, 1, timing, 40.);
        clock.addFrame(1. / 60, 1, timing, 40.25);
        check(!timing.lockFPS && clock.budget == 64, "real time measures the full slow frame");
        clock.suspend();
        timing.lowestFPS = 20;
        clock.addFrame(1. / 60, 1, timing, 701.);
        clock.addFrame(1. / 60, 2, timing, 702.);
        check(clock.budget == 28, "lowest FPS caps lag before speed scaling and excludes pauses");
        timing.trueRealTime = true;
        timing.lowestFPS = 0;
        clock.restore(17);
        clock.addFrame(1. / 240., 1, timing, 1000.);
        clock.addFrame(.01, 1, timing, 1001.);
        while (clock.takeStep(1)) ++clock.steps;
        check(timing.exhaustive() && clock.steps == 258, "true real time retains every due step after restore");
        timing.setLock(true);
        check(!timing.realtime() && !timing.exhaustive(), "FPS lock excludes real time");
    }

    unsigned simulateRealTime(Macro const& macro, bool exhaustive, bool stalls) {
        TimingOptions timing;
        timing.setRealTime(true);
        timing.trueRealTime = exhaustive;
        PlaybackClock clock;
        clock.reset(macro.fps);
        Timeline timeline;
        const auto ticks = macro.events.back().frame + 1;
        double now = 0., drawn = 0., simulated = 0.;
        unsigned passes = 0, frames = 0;
        std::size_t sent = 0;
        while (clock.tick() < ticks) {
            double gap = stalls && (frames == 1 || frames % 187 == 70) ? .135 : 1. / 300;
            now += gap;
            clock.addFrame(1. / 300, 1, timing, now);
            PresentationBatch batch;
            int limit = timing.exhaustive() ? 200 : 32;
            while (clock.tick() < ticks && limit--) {
                auto dt = clock.takeStep(1);
                if (!dt) break;
                if (clock.tickStart())
                    check(timeline.advance(macro, clock.tick(), [&](const Event& e) {
                        check(e.frame == clock.tick() && sent < macro.events.size() &&
                              e == macro.events[sent++], "real time preserves every input and frame");
                    }), "all ticks during a stall");
                ++clock.steps;
                simulated += dt;
                if (!batch.defer(dt, clock.due(1))) drawn += batch.flush();
            }
            if (batch.pending > 0) drawn += batch.flush();
            passes += batch.passes;
            check(std::abs(drawn-simulated) < 1.e-6 * (1. + simulated), "flush all visual time before presenting");
            ++frames;
        }
        check(sent == macro.events.size() && clock.tick() == ticks, "no lost or doubled ticks in real time");
        check(std::abs(now * clock.rate - clock.steps - clock.budget) < 1.e-5,
              "retain remaining work across display frames");
        return passes;
    }

    void testPresentation() {
        for (auto rate : {1038u, 1800u, 3333u}) {
            Macro m{rate, {{0,true,false},{0,false,false},{rate/5,true,true},{rate-1,false,true}}};
            for (bool exhaustive : {false,true}) {
                check(simulateRealTime(m, exhaustive, false) == 300, "one pass per displayed frame at 300 FPS");
                check(simulateRealTime(m, exhaustive, true) < 300, "jitter preserves events and batches draws");
            }
        }
        PresentationBatch b;
        check(b.defer(.01f,true) && !b.defer(.01f,true) && b.flush()==.02f &&
              b.pending == 0 && b.passes == 1, "long catch-up periodically refreshes visual state");
    }

    void testMusicSeek() {
        MusicSeek seek;
        int calls = 0;
        auto restore = [&] { return ++calls > 1; };
        seek.apply(false, restore);
        seek.arm();
        for (int i = 0; i < 30; ++i) seek.apply(true, restore);
        check(seek.pending() && calls == 0, "mute through seek and frame advance");
        seek.apply(false, restore);
        check(seek.pending() && calls == 1, "retry while channel loads");
        seek.apply(false, restore);
        seek.apply(false, restore);
        check(!seek.pending() && calls == 2, "one successful seek on resume");
        seek.arm();
        seek.cancel();
        seek.apply(false, restore);
        check(calls == 2, "stop cancels pending audio");
        seek.arm();
        for (int i = 0; i < 100; ++i) seek.apply(false, [] { return false; });
        check(!seek.pending(), "a missing soundtrack never stalls playback");
        check(MusicSeek::milliseconds(30.5794, 2.25, 80000, false) == 32829 &&
              MusicSeek::milliseconds(.125, -.5, 80000, false) == 0 &&
              MusicSeek::milliseconds(7.5, 1.25, 4000, true) == 750 &&
              !MusicSeek::milliseconds(NAN, 1., 0, false), "level time, song offset and looping");
    }

    void testPlaybackClicksAndPause() {
        Session run;
        run.macro = {240, {{0,true,false}, {1,true,true}, {2,false,false}, {2,true,true,2},
                           {3,false,true}, {4,true,false}, {4,false,false}}};
        const auto original = run.macro.events;
        run.restart();
        run.mode = Mode::Running;
        auto& clicks = run.clicks;
        auto& track = run.timeline;
        std::vector<Event> sent;
        auto tick = [&] {
            check(track.advance(run.macro, run.clock.tick(), [&](const Event& e) {
                if (!clicks.masks(e)) sent.push_back(e);
            }), "advance after pause");
            ++run.clock.steps;
        };
        tick();
        check(!clicks.update(0, true, track) && !clicks.update(0, false, track) &&
              track.held[0], "manual tap cannot release the recorded hold");
        check(clicks.update(1, true, track) && !clicks.update(1, true, track),
              "only the first manual press reaches P2");
        tick();
        check(!clicks.update(1, false, track) && track.held[1] && sent.size() == 1,
              "P2 stays held after a recorded press overlaps manual input");
        check(!clicks.update(0, true, track), "begin a hold during a recorded press");
        tick();
        check(!track.held[0] && clicks.held[0] && sent.size() == 2 && sent.back().button == 2,
              "recorded release masked during hold, directions unaffected");
        const auto generation = run.generation;
        run.clock.budget = .25;
        run.clock.lastTime = 42.;
        run.clock.pause();
        int released = -1;
        clicks.release(track, [&](int p) { released = p; });
        clicks.release(track, [&](int) { check(false, "duplicate release"); });
        check(released == 0 && !clicks.held[0] && track.held[1] && run.generation == generation &&
              run.clock.tick() == 3 && track.cursor == 4 && run.mode == Mode::Running,
              "pause releases only manual holds, preserves run and cursor");
        TimingOptions live;
        live.setRealTime(true);
        run.clock.addFrame(1./240, 1, live, 142.);
        check(std::abs(run.clock.budget - 1.25) < 1.e-6, "resume excludes paused wall time");
        tick();
        tick();
        check(sent.size() == 5 && sent[2] == original[4] && sent[3] == original[5] &&
              sent[4] == original[6] && original == run.macro.events && track.cursor == original.size(),
              "resume on next tick, preserve same-tick taps and macro data");
        check(clicks.update(0,true,track), "another manual press");
        run.restart();
        check(!clicks.held[0] && !track.cursor && run.clock.tick() == 0 && run.generation != generation,
              "an intentional restart clears manual input and rewinds");
    }

    void testScan() {
        Session run;
        run.macro.fps = 3333;
        run.scanOffsets = true;
        for (int expected : {0, -1, 1, -2, 2}) {
            check(run.nextOffset() == expected, "scan preview");
            run.restart();
            check(run.timeline.offset == expected, "scan alternates around center");
            run.mode = Mode::Running;
            run.died(1, expected == -1 ? 50.f : 20.f);
        }
        check(run.bestOffset == -1 && run.bestPercent == 50.f, "remember best run");
        run.offset = -7;
        run.restart();
        check(run.timeline.offset == -7, "manual edit resets scan");
    }

    void testSession() {
        Session run;
        run.macro = {240, {{2, true, true}, {2, true, false}, {5, false, false}}};
        run.died(1, 0.f);
        check(!run.active() && !run.lastDeath, "ignore death outside replay");
        run.menu = true;
        run.offset = -1;
        run.restart();
        check(run.menu, "keep the open menu when playback starts");
        check(run.mode == Mode::Starting && run.active() && run.timeline.offset == -1,
              "start with the selected offset");
        run.mode = Mode::Running;
        std::vector<Event> sent;
        auto send = [&](Event const& event) { sent.push_back(event); };
        check(run.timeline.advance(run.macro, 0, send) && run.timeline.advance(run.macro, 1, send)
              && run.timeline.held[0] && run.timeline.held[1], "both players held before death");
        run.offset = 2;
        run.lastInputDt = 1.f / 240.f;
        run.died(2, 2.49f);
        run.died(1, 3.f);
        check(run.mode == Mode::Died && run.active() && run.lastDeath &&
              run.lastDeath->player == 2 && run.lastDeath->percent == 2.49f &&
              run.lastDeath->step == 1 && run.lastDeath->cursor == 2 && run.lastDeath->offset == -1,
              "first death keeps the active attempt's offset and position");
        std::vector<bool> released;
        run.timeline.release([&](bool p2) { released.push_back(p2); });
        check(released == std::vector<bool>{false, true} && !run.timeline.held[0] &&
              !run.timeline.held[1], "release on death");

        run.restart();
        check(run.menu && run.lastInputDt == 0.f, "retry keeps the menu and clears the old step duration");
        check(run.lastDeath && run.lastDeath->player == 2 && run.lastDeath->offset == -1 &&
              run.timeline.offset == 2 && run.timeline.step == 0 && run.timeline.cursor == 0 &&
              !run.timeline.held[0] && !run.timeline.held[1], "restart retains last death only");
        run.mode = Mode::Running;
        sent.clear();
        for (unsigned frame = 0; frame <= 7; ++frame) {
            check(run.timeline.advance(run.macro, frame, send), "continuous retry");
            if (frame < 4) check(sent.empty(), "new offset delays the first inputs");
        }
        check(sent == run.macro.events, "retry replays all events once");
        run.died(1, 4.f);
        check(run.lastDeath && run.lastDeath->player == 1 && run.lastDeath->step == 7 &&
              run.lastDeath->offset == 2 && run.lastDeath->cursor == 3,
              "death after EOF replaces previous attempt's result");
        run.menu = false;
        run.restart();
        check(!run.menu, "retry respects a manually hidden menu");
    }

    void simulate(Macro const& macro) {
        auto const lastFrame = macro.events.back().frame;
        check(lastFrame <= 10'000'000, "input exceeds the test limit of ten million ticks");
        Timeline timeline;
        std::size_t sent = 0;
        for (std::uint64_t frame = 0; frame <= lastFrame; ++frame) {
            check(timeline.advance(macro, frame, [&](Event const& event) {
                check(sent < macro.events.size() && event == macro.events[sent],
                      "simulated event order");
                check(event.frame == frame && timeline.step == frame, "exact macro tick");
                ++sent;
            }), "continuous progress must succeed");
        }
        check(sent == macro.events.size() && timeline.cursor == sent, "full simulated playback");
    }
}

int main(int argc, char** argv) {
    testFormat();
    testTimeline();
    testOffsets();
    testPlaybackClock();
    testPresentation();
    testMusicSeek();
    testPlaybackClicksAndPause();
    testScan();
    testSession();
    for (int i = 1; i < argc; ++i) {
        auto result = trbot::loadMacro(argv[i]);
        if (auto error = std::get_if<std::string>(&result)) {
            std::cerr << *error << '\n';
            return EXIT_FAILURE;
        }
        auto const& macro = std::get<trbot::Macro>(result);
        simulate(macro);
        if (macro.fps > 300) {
            const auto passes = simulateRealTime(macro, false, false);
            simulateRealTime(macro, false, true);
            simulateRealTime(macro, true, true);
            std::cout << "At 300 FPS: " << passes << " visual passes for " << macro.events.back().frame + 1
                      << " ticks. Both real-time stall simulations passed. ";
        }
        std::cout << macro.fps << " TPS, " << macro.events.size() << " events, ticks "
                  << macro.events.front().frame << ".." << macro.events.back().frame << '\n';
    }
    std::cout << "Macro tests passed\n";
}
