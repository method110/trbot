#pragma once

#include <algorithm>
#include <cmath>

namespace trbot {
struct TrajectoryOptions {
    bool enabled = false, hold = true, release = true;
    float seconds = .75f, lineWidth = 2.f;
    static constexpr float minSeconds = .1f, maxSeconds = 1.5f;
    static constexpr float minWidth = .5f, maxWidth = 5.f;
    static constexpr unsigned holdColor = 0x46df9c, releaseColor = 0xff9a54;

    void normalize() {
        if (!hold && !release) hold = release = true;
        seconds = std::isfinite(seconds) ? std::clamp(seconds,minSeconds,maxSeconds) : .75f;
        lineWidth = std::isfinite(lineWidth) ? std::clamp(lineWidth,minWidth,maxWidth) : 2.f;
    }
    bool operator==(const TrajectoryOptions&) const = default;
};
}
