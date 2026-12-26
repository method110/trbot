#pragma once

#include "../macros/macro.hpp"
#include <algorithm>
#include <cstddef>

namespace trbot::ui {
class JumpPreview {
    static constexpr std::size_t stride = 256;
    struct Block {
        unsigned pressed = 0, held = 0;
    };
    std::vector<Block> blocks;

public:
    void invalidate(std::size_t first = 0) {
        if (first / stride < blocks.size()) blocks.resize(first / stride);
    }

    void render(const std::vector<Event>& seq, double first, double span, double width,
                double endP1, double endP2, auto&& draw) {
        auto start = std::lower_bound(seq.begin(), seq.end(), first,
            [](const Event& e, double f) { return double(e.frame) < f; });
        auto stop = std::upper_bound(start, seq.end(), first + span,
            [](double f, const Event& e) { return f < double(e.frame); });
        auto i = std::size_t(start - seq.begin());
        const auto limit = std::size_t(stop - seq.begin());
        while (blocks.size() < limit / stride) {
            Block b;
            if (!blocks.empty()) b.held = blocks.back().held;
            const auto begin = blocks.size() * stride;
            for (auto k = begin; k < begin + stride; ++k) {
                const auto& e = seq[k];
                if (e.button != 1) continue;
                const auto bit = 1u << e.p2;
                if (e.down) {
                    b.pressed |= bit;
                    b.held |= bit;
                } else b.held &= ~bit;
            }
            blocks.push_back(b);
        }

        struct Lane {
            double press = -1, left = -1, right = -1;
        } lanes[2];
        auto flush = [&](int p) {
            auto& lane = lanes[p];
            if (lane.left >= 0) draw(p, float(lane.left), float(lane.right));
        };
        auto release = [&](int p, double at) {
            auto& lane = lanes[p];
            if (lane.press < 0 || at < 0) return;
            auto x = std::min(lane.press, width - 2);
            if (x > lane.right + .5) {
                flush(p);
                lane.left = x;
            }
            lane.right = std::min(width, std::max(x + 2, at));
            lane.press = -1;
        };
        if (i >= stride) {
            auto held = blocks[i / stride - 1].held;
            for (int p : {0, 1}) if (held & (1u << p)) lanes[p].press = 0;
        }
        for (auto k = i - i % stride; k < i; ++k) {
            auto& e = seq[k];
            if (e.button == 1) lanes[e.p2].press = e.down ? 0 : -1;
        }
        auto pixel = [&](std::size_t k) { return (double(seq[k].frame) - first) * width / span; };
        while (i < limit) {
            auto x = pixel(i);
            if (i % stride == 0 && limit - i >= stride && pixel(i + stride - 1) - x < 1.) {
                auto b = blocks[i / stride];
                for (int p : {0, 1}) {
                    if (lanes[p].press < 0 && (b.pressed & (1u << p))) lanes[p].press = x;
                    if (!(b.held & (1u << p))) release(p, pixel(i + stride - 1));
                }
                i += stride;
                continue;
            }
            const auto& e = seq[i++];
            if (e.button != 1) continue;
            if (!e.down) release(e.p2, x);
            else if (lanes[e.p2].press < 0) lanes[e.p2].press = x;
        }
        for (int p : {0, 1}) {
            release(p, p ? endP2 : endP1);
            flush(p);
        }
    }
};
}
