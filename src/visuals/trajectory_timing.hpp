#pragma once

#include <algorithm>
#include <cmath>
#include <queue>
#include <vector>

namespace trbot::prediction {
template<class T>
class SpawnQueue {
    struct Pending {
        double due;
        unsigned sequence;
        T event;
        bool operator<(const Pending& rhs) const {
            return due == rhs.due ? sequence > rhs.sequence : due > rhs.due;
        }
    };
    std::priority_queue<Pending> items;
    double now = 0;
    unsigned next = 0;

public:
    bool schedule(T event, double delay) {
        if (next >= 4096 || !std::isfinite(delay)) return false;
        items.push({now+std::max(0.,delay),next++,event});
        return true;
    }

    template<class Fire>
    bool advance(double seconds, Fire fire) {
        now += seconds;
        unsigned count = 0;
        while (!items.empty() && items.top().due <= now+1e-8) {
            if (++count > 512) return false;
            auto event = items.top().event;
            items.pop();
            fire(event);
        }
        return true;
    }
};

template<class Range, class Fire>
void crossed(const Range& ordered, float from, float to, Fire fire) {
    if (from==to) return;
    auto first = std::lower_bound(ordered.begin(),ordered.end(),std::min(from,to),
        [](const auto& entry,float x){return entry.first<x;});
    auto end = std::upper_bound(first,ordered.end(),std::max(from,to),
        [](float x,const auto& entry){return x<entry.first;});
    if (from<to) {
        for (; first!=end; ++first) if (first->first>from) fire(first->second);
    } else {
        while (end!=first) {
            --end;
            if (end->first<from) fire(end->second);
        }
    }
}
}
