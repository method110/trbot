#pragma once
#include "macro.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <optional>
#include <vector>

namespace trbot::cps {
using Frame = std::uint64_t;
using Warps = std::vector<Timewarp>;
struct Limits {
    int second = 16, frame = 3, burst = 48, clicks = 5;
    bool operator==(const Limits&) const = default;
    bool valid() const {
        return second>0 && frame>0 && burst>0 && clicks>=2;
    }
};
struct WarpTrack {
    Warps embedded, observed;
    std::optional<Warps> edited;
    const Warps& active() const {
        if (edited) return *edited;
        return embedded.empty() ? observed : embedded;
    }
    static void observe(Warps& out, Frame tick, double factor) {
        if (!(factor>0) || !std::isfinite(factor)) return;
        auto at = std::lower_bound(out.begin(),out.end(),tick,
            [](auto& warp, Frame t){return warp.frame<t;});
        const auto previous = at==out.begin() ? 1. : (at-1)->factor;
        if (at!=out.end() && at->frame==tick) {
            if (previous==factor) out.erase(at);
            else at->factor=factor;
        } else if (previous!=factor) out.insert(at,{tick,factor});
    }
};

struct Clock {
    Warps warps;
    std::vector<double> starts;
    int rate = 0;
    void reset(int tps,const Warps& values) {
        rate=tps;
        warps=values;
        starts.clear();
        double time=0, speed=1;
        Frame cursor=0;
        for (auto& w : warps) {
            time+=double(w.frame-cursor)/rate/speed;
            starts.push_back(time);
            cursor=w.frame;
            speed=std::max(1.,w.factor);
        }
    }
    size_t segment(Frame f) const {
        return std::upper_bound(warps.begin(),warps.end(),f,
            [](Frame i,auto& w){return i<w.frame;})-warps.begin();
    }
    double seconds(Frame f) const {
        auto n=segment(f);
        if (!n) return double(f)/rate;
        const auto& w=warps[n-1];
        return starts[n-1]+double(f-w.frame)/rate/std::max(1.,w.factor);
    }
    double ticks(Frame from, Frame to) const {
        if (warps.empty()) return double(to-from);
        const auto n=segment(from);
        if (n==warps.size() || to<=warps[n].frame)
            return double(to-from)/(n ? std::max(1.,warps[n-1].factor) : 1.);
        return (seconds(to)-seconds(from))*rate;
    }
    double frameAt(double time) const {
        const auto n=std::upper_bound(starts.begin(),starts.end(),time)-starts.begin();
        if (!n) return time*rate;
        const auto& w=warps[n-1];
        return double(w.frame)+(time-starts[n-1])*rate*std::max(1.,w.factor);
    }
};

enum class Rule { Second, FrameCount, Burst };
struct Break {
    int index, first, last;
    Rule rule;
    double peak;
    int hits;
};
struct Burst {
    int index;
    double value;
};
struct Report {
    Clock clock;
    Limits limits;
    std::vector<Break> breaks;
    std::vector<Burst> bursts;
    std::array<int,2> peak{}, presses{};
    std::array<double,2> peakBurst{};
    int maxPerFrame=0, combinedPeak=0, currentBreak=0;
    bool cpsReady=false;

    void analyze(const std::vector<Event>& inputs, int tps, Limits rules, const Warps& values) {
        clock.reset(tps,values);
        limits=rules;
        breaks.clear();
        bursts.clear();
        peak={}; presses={}; peakBurst={};
        currentBreak=maxPerFrame=combinedPeak=0;
        cpsReady=true;
        struct Lane {
            std::vector<int> indices, hull;
            int first=0, inFrame=0;
            int groups[3]{-1,-1,-1};
            int count() const { return int(indices.size())-first; }
        };
        Lane players[2];
        for (int i=0;i<int(inputs.size());++i) {
            const auto& e=inputs[i];
            if (!e.down) continue;
            const int p=e.p2;
            auto& lane=players[p];
            auto& indices=lane.indices;
            auto frame=[&](int k){return inputs[indices[k]].frame;};
            const int j=int(indices.size());
            lane.inFrame=(j && frame(j-1)==e.frame) ? lane.inFrame+1 : 1;
            indices.push_back(i);
            ++presses[p];
            for (auto& a : players) {
                while (a.count()>0 && clock.ticks(inputs[a.indices[a.first]].frame,e.frame)>=tps-1e-8)
                    ++a.first;
            }
            combinedPeak=std::max(combinedPeak,players[0].count()+players[1].count());
            maxPerFrame=std::max(maxPerFrame,lane.inFrame);
            peak[p]=std::max(peak[p],lane.count());
            auto flag=[&](Rule rule, int start, double value) {
                auto& group=lane.groups[int(rule)];
                if (group<0 || (rule==Rule::FrameCount ?
                    inputs[breaks[group].last].frame!=e.frame :
                    clock.ticks(inputs[breaks[group].last].frame,e.frame)>=tps-1e-8)) {
                    group=int(breaks.size());
                    breaks.push_back({i,indices[start],i,rule,value,0});
                }
                auto& item=breaks[group];
                ++item.hits;
                item.last=i;
                item.peak=std::max(item.peak,value);
            };
            if (lane.count()>rules.second) flag(Rule::Second,lane.first,lane.count());
            if (lane.inFrame>rules.frame) flag(Rule::FrameCount,j-lane.inFrame+1,lane.inFrame);
            if (j+1<rules.clicks) continue;

            auto slope=[&](int a, int b) {
                auto dt=clock.ticks(frame(a),frame(b));
                return dt>0 ? double(b-a)*tps/dt : std::numeric_limits<double>::infinity();
            };
            int start=j+1-rules.clicks;
            auto& hull=lane.hull;
            if (hull.empty() || frame(hull.back())!=frame(start)) {
                while (hull.size()>1 && slope(hull[hull.size()-2],hull.back())>=slope(hull.back(),start))
                    hull.pop_back();
                hull.push_back(start);
            }
            int lo=0, hi=int(hull.size())-1;
            while (lo<hi) {
                const int mid=lo+(hi-lo)/2;
                if (slope(hull[mid],j)<slope(hull[mid+1],j)) lo=mid+1;
                else hi=mid;
            }
            const auto value=slope(hull[lo],j);
            peakBurst[p]=std::max(peakBurst[p],value);
            bursts.push_back({i,value});
            if (value>rules.burst+1e-8) flag(Rule::Burst,hull[lo],value);
        }
    }
};
}
