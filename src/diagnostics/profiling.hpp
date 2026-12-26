#pragma once
#include <algorithm>
#include <array>
#include <chrono>
#include <numeric>

namespace trbot {
struct Profile {
    static constexpr int capacity = 180;
    std::array<float, capacity> ms{};
    bool enabled = false;
    int count = 0, next = 0;
    void add(float elapsed) {
        if (!enabled) return;
        ms[next] = elapsed;
        next = (next + 1) % capacity;
        count = std::min(capacity, count + 1);
    }
    void reset() { count = next = 0; }
    float average() const {
        return count ? std::accumulate(ms.begin(), ms.begin()+count, 0.f) / count : 0;
    }
    float peak() const {
        return count ? *std::max_element(ms.begin(), ms.begin()+count) : 0;
    }
};

struct MeasureUpdate {
    using Clock = std::chrono::steady_clock;
    Profile* series;
    Clock::time_point start{};
    explicit MeasureUpdate(Profile& p) : series(p.enabled ? &p : nullptr) {
        if (series) start = Clock::now();
    }
    ~MeasureUpdate() {
        if (series) series->add(std::chrono::duration<float, std::milli>(Clock::now()-start).count());
    }
};
}
