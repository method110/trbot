#pragma once

#include "../macros/macro.hpp"

#include <cstddef>

namespace trbot {
    class Timeline {
        std::uint64_t nextFrame = 0;

    public:
        std::size_t cursor = 0;
        std::uint64_t step = 0;
        bool held[2]{};
        bool movement[2][2]{};
        int offset = 0;
        bool& state(int player, int button) {
            return button == 1 ? held[player] : movement[player][button - 2];
        }

        std::uint64_t scheduledStep(Event const& event) const {
            auto const base = event.frame;
            if (offset >= 0) {
                auto delay = static_cast<std::uint64_t>(offset);
                return base > UINT64_MAX - delay ? UINT64_MAX : base + delay;
            }
            auto advance = static_cast<std::uint64_t>(-static_cast<std::int64_t>(offset));
            return base > advance ? base - advance : 0;
        }

        bool advance(Macro const& macro, std::uint64_t frame, auto&& send) {
            if (frame != nextFrame || frame == UINT64_MAX) return false;
            if (frame == 0 && !macro.events.empty() &&
                scheduledStep(macro.events.back()) == UINT64_MAX) return false;
            step = frame;
            ++nextFrame;

            while (cursor < macro.events.size()) {
                auto const& event = macro.events[cursor];
                auto const due = scheduledStep(event);
                if (due < step) return false;
                if (due > step) break;
                ++cursor;
                state(event.p2, event.button) = event.down;
                send(event);
            }
            return true;
        }

        void restore(Macro const& macro, std::uint64_t next) {
            nextFrame = next;
            step = next ? next - 1 : 0;
            held[0] = held[1] = false;
            for (auto& side : movement) side[0] = side[1] = false;
            cursor = 0;
            while (cursor < macro.events.size() && scheduledStep(macro.events[cursor]) < next) {
                auto const& e = macro.events[cursor++];
                state(e.p2, e.button) = e.down;
            }
        }

        void release(auto&& sendUp) {
            for (int player = 0; player < 2; ++player) {
                for (int i = 0; i < 2; ++i) {
                    if (!movement[player][i]) continue;
                    movement[player][i] = false;
                    if constexpr (requires { sendUp(player == 1, i + 2); })
                        sendUp(player == 1, i + 2);
                }
                if (held[player]) {
                    held[player] = false;
                    sendUp(player == 1);
                }
            }
        }
    };

    struct PlaybackClicks {
        bool held[2]{};

        bool update(int player, bool down, const Timeline& replay) {
            if (held[player] == down) return false;
            held[player] = down;
            return !replay.held[player];
        }
        bool masks(const Event& event) const {
            return event.button == 1 && held[event.p2];
        }
        void release(const Timeline& replay, auto&& sendUp) {
            for (int player : {0, 1})
                if (update(player, false, replay)) sendUp(player);
        }
    };
}
