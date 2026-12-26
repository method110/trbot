#pragma once

#include <algorithm>
#include <cstdint>
#include <deque>
#include <utility>

namespace trbot {
    template <class Snapshot>
    class FrameHistory {
        struct Entry {
            std::uint64_t frame;
            Snapshot state;
        };
        std::deque<Entry> entries;
        static constexpr std::size_t capacity = 32;
    public:
        void clear() { entries.clear(); }
        std::size_t size() const { return entries.size(); }
        void discardAfter(std::uint64_t frame) {
            while (!entries.empty() && entries.back().frame > frame) entries.pop_back();
        }
        bool due(std::uint64_t frame, unsigned depth, bool exact = false) {
            discardAfter(frame);
            auto first = frame > depth ? frame - depth : 0;
            while (entries.size() > 1 && entries[1].frame <= first) entries.pop_front();
            auto every = exact ? 1u : std::max(1u, (depth + 29) / 30);
            return entries.empty() || frame - entries.back().frame >= every;
        }
        void push(std::uint64_t frame, Snapshot state) {
            if (frame) discardAfter(frame - 1);
            else clear();
            entries.push_back({frame, std::move(state)});
            if (entries.size() > capacity) entries.pop_front();
        }
        Snapshot const* closest(std::uint64_t target, bool exact = false) const {
            for (auto it = entries.rbegin(); it != entries.rend(); ++it)
                if (it->frame <= target) return !exact || it->frame == target ? &it->state : nullptr;
            return nullptr;
        }
    };
}
