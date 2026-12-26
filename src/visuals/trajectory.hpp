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

template<class Physics>
void trace(Physics& physics, bool hold, float delta, int steps, Paths& paths) {
    for (auto& path : paths) {
        path.points.clear();
        path.death = {};
    }
    const int count = physics.players();
    if (steps <= 0 || count < 1 || count > 2) return;
    for (int i=0; i<count; ++i) {
        auto& points = paths[i].points;
        points.reserve(steps+1);
        points.push_back(physics.position(i));
    }
    for (int i=0; i<count && !physics.finished(); ++i) {
        if (physics.held(i) != hold) physics.button(i,hold);
    }
    for (int tick=0; tick<steps && !physics.finished(); ++tick) {
        physics.beginTick(delta);
        for (int i=0; i<count && !physics.finished(); ++i) {
            physics.step(i,delta);
            auto pt = physics.position(i);
            if (!std::isfinite(pt.x) || !std::isfinite(pt.y)) return;
            paths[i].points.push_back(pt);
        }
    }
    for (int i=0; i<count; ++i) paths[i].death = physics.death(i);
}
}
