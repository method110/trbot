#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>

namespace trbot {
    struct TimingOptions {
        bool lockFPS = true;
        bool realTime = false;
        bool trueRealTime = false;
        int lowestFPS = 0;

        void setRealTime(bool enabled) {
            realTime = enabled;
            if (enabled) lockFPS = false;
        }
        void setLock(bool enabled) {
            lockFPS = enabled;
            if (enabled) realTime = false;
        }
        bool realtime() const { return realTime && !lockFPS; }
        bool exhaustive() const { return realtime() && trueRealTime; }
    };

    struct PresentationBatch {
        float pending = 0.f;
        unsigned passes = 0;
        bool defer(float delta, bool moreTicks) {
            pending += delta;
            return moreTicks && pending < 1.f / 60.f;
        }
        float flush() {
            ++passes;
            return std::exchange(pending, 0.f);
        }
    };

    struct PlaybackClock {
        std::uint64_t steps = 0;
        std::uint32_t subdivision = 1;
        std::uint32_t rate = 0;
        double budget = 0.;
        double lastTime = -1.;

        void pause() { lastTime = -1.; }
        void suspend() {
            pause();
            budget = 0.;
        }

        void reset(std::uint32_t tps) {
            steps = 0;
            suspend();
            subdivision = (tps && tps < 161) ? (240 + tps - 1) / tps : 1;
            rate = tps * subdivision;
        }

        std::uint64_t tick() const { return steps / subdivision; }
        bool tickStart() const { return steps % subdivision == 0; }
        std::uint64_t nextInput() const { return tick() + !tickStart(); }
        void restore(std::uint64_t savedSteps) {
            steps = savedSteps;
            suspend();
        }

        void addTime(double elapsed, float speed) {
            if (elapsed > 0. && std::isfinite(elapsed) && std::isfinite(speed))
                budget = std::min(budget + elapsed * std::max(speed, 0.f) * rate,
                                  rate * 0.5);
        }

        void addFrame(double elapsed, float speed, const TimingOptions& mode, double now, bool starting = false) {
            if (!mode.realtime()) {
                if (lastTime >= 0.) suspend();
                addTime(elapsed, speed);
                return;
            }
            if (starting) elapsed = std::min(elapsed, 1. / 60.);
            else if (lastTime >= 0.) elapsed = now - lastTime;
            lastTime = now;
            if (!(elapsed > 0.) || !std::isfinite(elapsed) || !std::isfinite(speed)) return;
            if (mode.lowestFPS > 0) elapsed = std::min(elapsed, 1. / mode.lowestFPS);
            budget += elapsed * std::max(speed, 0.f) * rate;
        }

        static float stepCost(float warp) {
            return warp > 0.f ? std::min(1.f, warp) : 1.f;
        }
        bool due(float warp) const { return rate && budget + 1.e-9 >= stepCost(warp); }
        float takeStep(float warp) {
            if (!due(warp)) return 0.f;
            float const cost = stepCost(warp);
            budget -= cost;
            return static_cast<float>(1. / rate) * cost;
        }
    };
}
