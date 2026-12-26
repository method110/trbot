#pragma once

#include "trajectory_options.hpp"
#include "hitboxes.hpp"
#include <array>
#include <utility>
#include <vector>

namespace trbot::prediction {
struct Point {
    float x = 0, y = 0;
    bool split = false;
    bool operator==(const Point&) const = default;
};

struct Path {
    std::vector<Point> points;
    PlayerBox death{};
};

using Paths = std::array<Path,2>;

struct Forecast {
    Paths hold, release;
};

inline int tickCount(float seconds, float delta) {
    if (!std::isfinite(delta) || !std::isfinite(seconds) || delta <= 0 || seconds <= 0) return 0;
    return int(std::clamp(std::round(60.*seconds/delta),1.,4096.));
}

template<class T>
class ScopedValue {
    T& value;
    T saved;
public:
    ScopedValue(T& slot, T initial) : value(slot), saved(std::exchange(slot,std::move(initial))) {}
    ScopedValue(const ScopedValue&) = delete;
    ~ScopedValue() { value = std::move(saved); }
};

inline bool showEndpoint(const PlayerBox& box, float x, float y) {
    return box.valid() && (std::abs(box.x-x) > box.width*.5f || std::abs(box.y-y) > box.height*.5f);
}

template<class Physics>
void trace(Physics& physics, bool hold, float delta, int steps, Paths& paths) {
    for (auto& path : paths) {
        path.points.clear();
        path.death = {};
    }
    const int count = physics.players();
    if (steps <= 0 || count < 1 || count > 2) return;
    for (int i=0; i<count; ++i) {
        paths[i].points.reserve(steps+1);
        paths[i].points.push_back(physics.position(i));
    }
    for (int i=0; i<count && !physics.finished(); ++i)
        if (physics.held(i) != hold) physics.button(i,hold);

    for (int tick=0; tick<steps && !physics.finished(); ++tick) {
        const int before = physics.players();
        PlayerBox safe[2]{};
        for (int i=0; i<before; ++i) safe[i] = physics.bounds(i);
        physics.beginTick(delta);
        for (int i=0; i<before && i<physics.players() && !physics.finished(); ++i)
            physics.step(i,delta);
        if (!physics.finished()) physics.endTick(delta);
        if (physics.finished()) {
            for (int i=0; i<before; ++i) {
                if (!physics.died(i)) continue;
                safe[i].rotation = 0;
                paths[i].death = safe[i];
            }
            break;
        }
        for (int i=0; i<physics.players(); ++i) {
            auto pt = physics.position(i);
            if (!std::isfinite(pt.x) || !std::isfinite(pt.y)) return;
            if (i>=before) {
                pt.split = true;
                if (physics.held(i)!=hold) physics.button(i,hold);
            }
            paths[i].points.push_back(pt);
        }
    }
}
}
