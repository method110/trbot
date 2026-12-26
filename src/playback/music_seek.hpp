#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>

namespace trbot {
    class MusicSeek {
        unsigned attempts = 0;
    public:
        void arm() { attempts = 8; }
        void cancel() { attempts = 0; }
        bool pending() const { return attempts != 0; }

        template<class Restore>
        void apply(bool frozen, Restore restore) {
            if (frozen || !pending()) return;
            --attempts;
            if (restore()) cancel();
        }

        static std::optional<std::uint32_t> milliseconds(double levelTime, double songOffset,
                                                          std::uint32_t length, bool loop) {
            double ms = std::round((levelTime + songOffset) * 1000.);
            if (!std::isfinite(ms)) return std::nullopt;
            ms = std::max(0., ms);
            if (loop && length) ms = std::fmod(ms, double(length));
            if (ms > std::numeric_limits<std::uint32_t>::max()) return std::nullopt;
            return static_cast<std::uint32_t>(ms);
        }
    };
}
