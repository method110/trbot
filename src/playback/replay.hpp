#pragma once

#include "timeline.hpp"
#include "playback_clock.hpp"
#include <optional>
#include <string>

class PlayLayer;

namespace trbot {
    enum class Mode { Idle, Ready, Pending, Starting, Running, Stopped, Died, Completed };

    struct Death {
        int player;
        float percent;
        std::uint64_t step;
        std::size_t cursor;
        int offset;
    };

    struct Session {
        Macro macro{};
        std::string filename;
        std::string error;
        std::uint32_t fps = 240;
        Mode mode = Mode::Idle;
        Timeline timeline{};
        PlaybackClicks clicks{};
        PlaybackClock clock{};
        std::uint64_t generation = 0;
        int levelID = 0;
        int offset = 0;
        float speed = 1.f;
        float bestPercent = 0.f;
        int bestOffset = 0;
        bool scanOffsets = false;
        int scanCenter = 0;
        unsigned scanIndex = 0;
        unsigned attempt = 0;
        float lastInputDt = 0.f;
        std::optional<Death> lastDeath;
        bool menu = false;

        bool active() const {
            return mode == Mode::Running || mode == Mode::Starting || mode == Mode::Died;
        }
        bool cancellable() const { return active() || mode == Mode::Ready || mode == Mode::Pending; }
        bool validFPS() const { return fps >= 30 && fps <= 10000; }
        std::uint32_t tps() const { return macro.fps; }

        void resetResults() {
            attempt = 0;
            lastDeath.reset();
            bestPercent = 0.f;
            bestOffset = offset;
            scanIndex = 0;
            scanCenter = offset;
        }

        int nextOffset() const {
            if (!scanOffsets || offset != scanCenter || scanIndex == 0) return offset;
            int const distance = static_cast<int>((scanIndex + 1) / 2);
            return offset + ((scanIndex % 2) ? -distance : distance);
        }

        void restart() {
            ++generation;
            clock.reset(tps());
            mode = Mode::Starting;
            lastInputDt = 0.f;
            timeline = {};
            clicks = {};
            if (!scanOffsets || scanCenter != offset) scanIndex = 0;
            scanCenter = offset;
            timeline.offset = nextOffset();
            error.clear();
        }

        void died(int player, float percent) {
            if (mode != Mode::Running && mode != Mode::Starting) return;
            if (!lastDeath || percent > bestPercent) {
                bestPercent = percent;
                bestOffset = timeline.offset;
            }
            lastDeath = Death{player, percent, timeline.step, timeline.cursor, timeline.offset};
            if (scanOffsets && offset == scanCenter)
                scanIndex = (scanIndex + 1) % 65;
            else scanIndex = 0;
            mode = Mode::Died;
        }
    };

    inline Session session;

    void stop();
    bool inPreview();
    void setupUI();
}
