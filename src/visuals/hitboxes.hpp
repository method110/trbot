#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <numbers>

namespace trbot {
struct HitboxOptions {
    bool enabled = false, player = true, trail = false, onDeath = false;
    bool triggers = false, rotated = false, fade = true;
    static constexpr int maxLength = 240;
    int length = 60;
    bool inEditor = false;
    static constexpr float minWidth = .1f, maxWidth = 5.f;
    float lineWidth = 1.5f;
    bool physics = false;

    bool visible(bool dead) const { return enabled && (!onDeath || dead); }
    bool operator==(const HitboxOptions&) const = default;
};

inline float worldLineWidth(float pixels, float pixelsPerUnit) {
    return std::clamp(pixels, HitboxOptions::minWidth, HitboxOptions::maxWidth)/std::max(.0001f, pixelsPerUnit);
}

struct PlayerBox {
    float x = 0, y = 0, width = 0, height = 0, rotation = 0;
    bool valid() const { return width > 0 && height > 0; }
    struct Point { float x, y; };
    std::array<Point, 4> corners(bool rotated) const {
        const float angle = rotated ? -rotation * std::numbers::pi_v<float> / 180.f : 0.f;
        const float c = std::cos(angle), s = std::sin(angle);
        const float a = width * .5f, b = height * .5f;
        const auto vertex = [&](float dx, float dy) {
            return Point{x + dx*c - dy*s, y + dx*s + dy*c};
        };
        return {vertex(-a,-b), vertex(a,-b), vertex(a,b), vertex(-a,b)};
    }
};

struct HitboxTrail {
    struct Sample {
        double time;
        std::array<PlayerBox, 2> players;
        int step = 0;
    };
    std::deque<Sample> samples;
    bool physics = false;
    void observe(const Sample& current, int length, bool tick = false) {
        if (physics != tick) {
            samples.clear();
            physics = tick;
        }
        while (!samples.empty() && samples.back().time > current.time) samples.pop_back();
        if (!samples.empty() && samples.back().time == current.time && (!tick || samples.back().step == current.step)) samples.back() = current;
        else samples.push_back(current);
        const auto capacity = std::clamp(length, 1, HitboxOptions::maxLength) + 1u;
        while (samples.size() > capacity) samples.pop_front();
    }
    static float opacity(int age, int length, bool fade) {
        if (age <= 0 || age > length) return 0.f;
        const float remaining = float(length + 1 - age) / length;
        return .55f * (fade ? remaining * remaining : 1.f);
    }
};
}
