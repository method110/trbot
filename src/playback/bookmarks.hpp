#pragma once

#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace trbot {
    struct BookmarkState;

    struct BookmarkKey {
        std::string level;
        int macro = 0;
        int rate = 0;
        std::int64_t stamp = 0;
        bool practice = false;
        bool operator==(const BookmarkKey&) const = default;
    };

    struct Bookmark {
        int id;
        BookmarkKey key;
        std::uint64_t frame;
        float percent;
        std::shared_ptr<const BookmarkState> state;
    };

    struct Bookmarks {
        std::string level;
        bool practice = false;
        std::uint64_t manualFrame = 0;
        std::vector<Bookmark> entries;
        int serial = 0, selected = 0, rebuild = 0;

        Bookmark* find(int id) {
            for (auto& mark : entries) if (mark.id == id) return &mark;
            return nullptr;
        }
        void remove(int id) {
            if (selected == id) selected = 0;
            if (rebuild == id) rebuild = 0;
            std::erase_if(entries, [id](auto& mark) { return mark.id == id; });
        }
        void leaveLevel() {
            selected = rebuild = 0;
            manualFrame = 0;
            level.clear();
            practice = false;
            std::erase_if(entries, [](auto& mark) { return !mark.key.macro; });
            for (auto& mark : entries) mark.state.reset();
        }
        void invalidate(int macro) {
            for (auto& mark : entries) if (mark.key.macro == macro) mark.state.reset();
            rebuild = 0;
        }
        int save(BookmarkKey key, std::uint64_t frame, float percent,
                 std::shared_ptr<const BookmarkState> state) {
            for (auto& mark : entries) {
                if (mark.key == key && mark.frame == frame) {
                    mark.percent = percent;
                    mark.state = std::move(state);
                    return mark.id;
                }
            }
            auto at = std::upper_bound(entries.begin(), entries.end(), frame,
                [](auto tick, auto& mark) { return tick < mark.frame; });
            entries.insert(at, {++serial, std::move(key), frame, percent, std::move(state)});
            return serial;
        }
    };
}
