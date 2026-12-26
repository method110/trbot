#include "../src/macros/cps.hpp"
#include <cstdlib>
#include <sstream>
#include <iostream>

using namespace trbot;
using namespace trbot::cps;
using std::vector;
static void check(bool valid,const char* message) {
    if (!valid) { std::cerr << "FAIL " << message << '\n'; std::exit(1); }
}
static bool near(double a,double b) {
    return a==b || std::abs(a-b)<1e-7;
}
static void boundaries() {
    Report r;
    vector<Event> data;
    for (unsigned i=0;i<17;++i) {
        data.push_back({i*15,true,false});
        data.push_back({i*15,true,true});
        data.push_back({i*15,false,true});
    }
    r.analyze(data,240,{},{});
    check(r.breaks.empty() && r.peak[0]==16 && r.peak[1]==16 && r.combinedPeak==32,
          "exactly one second apart is outside the window, P1/P2 independent");
    data[48].frame=239;
    r.analyze(data,240,{},{});
    check(r.breaks.size()==1 && r.breaks[0].index==48 && r.breaks[0].rule==Rule::Second,"17 clicks");
    data={{5,true,true},{5,true,true,2},{5,true,true,3},{5,false,true},{5,true,false}};
    r.analyze(data,240,{},{});
    check(r.breaks.empty() && r.maxPerFrame==3,"all button presses count, releases do not");
    data.push_back({5,true,true});
    r.analyze(data,240,{},{});
    check(r.breaks.size()==1 && r.breaks[0].rule==Rule::FrameCount && r.breaks[0].index==5,"four in one frame");
    data.push_back({5,true,true});
    r.analyze(data,240,{},{});
    check(r.breaks.size()==2 && r.breaks.back().rule==Rule::Burst && std::isinf(r.peakBurst[1]),"instant burst");
    data.clear();
    for (Frame f : {0,1,4,14,20}) data.push_back({f,true,false});
    r.analyze(data,240,{},{});
    check(r.breaks.empty() && near(r.peakBurst[0],48),"exactly 48 allowed");
    data.push_back({21,true,false});
    r.analyze(data,240,{},{});
    check(r.breaks.size()==1 && r.breaks[0].rule==Rule::Burst && r.breaks[0].first==0 &&
          r.breaks[0].index==5 && near(r.peakBurst[0],1200./21),"six-click violation with both five-click stints legal");
    r.analyze(data,240,{6,1,58,6},{});
    check(r.breaks.empty(),"custom limits");
    data.pop_back();
    r.analyze(data,240,{},{{0,.5},{10,2},{20,1}});
    check(r.breaks.size()==1 && near(r.peakBurst[0],64) && near(r.clock.seconds(30),25./240) &&
          near(r.clock.frameAt(12./240),14),"piecewise timewarp, inverse, slow factor clamped for ILL");
    vector<Event> ticks{{0,true,false},{359,true,false}};
    r.analyze(ticks,240,{1},{{120,2}});
    check(r.peak[0]==2,"second spans a timewarp");
    ticks[1].frame=360;
    r.analyze(ticks,240,{1},{{120,2}});
    check(r.peak[0]==1,"exactly one elapsed second across timewarp");
    std::istringstream input("240\n0 1 0\n20 0 0\n10 T=2\n20 t = 1\n");
    auto parsed=std::get<Macro>(parseMacro(input));
    check(parsed.events.size()==2 && parsed.warps==Warps{{10,2},{20,1}},"Mumbles timing annotations are not inputs");
    for (auto line : {"0 T=0","10 T=nan","0 T=-1","2 T=1\n2 T=2","x T=2"}) {
        std::istringstream bad(std::string("240\n0 1 0\n")+line+"\n");
        check(std::holds_alternative<std::string>(parseMacro(bad)),"invalid timewarp");
    }
}
static void compare() {
    unsigned seed=421;
    auto random=[&](){seed=seed*1664525u+1013904223u; return seed>>10;};
    for (int trial=0;trial<250;++trial) {
        const int tps=60+random()%500;
        const Limits rules{int(1+random()%25),int(1+random()%6),int(15+random()%80),int(2+random()%15)};
        vector<Event> events;
        for (unsigned i=0,tick=0; i<125; ++i) {
            tick+=random()%12;
            events.push_back({tick,random()%5!=0,random()%2!=0,std::uint8_t(1+(random()%3))});
        }
        Warps w{{50,.5},{140,2},{220,1.5},{333,1},{500,3}};
        Report report;
        report.analyze(events,tps,rules,w);
        double times[2000]{};
        for (int k=1;k<2000;++k) {
            double speed=1;
            for (auto warp:w) if (warp.frame<unsigned(k)) speed=std::max(1.,warp.factor);
            times[k]=times[k-1]+1./speed;
        }
        int expected[3]{},actual[3]{}, hi[2]{},maxFrame=0;
        size_t bursts=0;
        for (int i=0;i<int(events.size());++i) {
            auto e=events[i];
            if (!e.down) continue;
            int count=0,current=0,frame=0;
            double best=0;
            for (int j=i;j>=0;--j) {
                auto p=events[j];
                if (!p.down || p.p2!=e.p2) continue;
                double dt=times[e.frame]-times[p.frame];
                current+=dt<tps-1e-8;
                frame+=p.frame==e.frame;
                if (++count>=rules.clicks)
                    best=std::max(best,dt ? (count-1)*tps/dt : std::numeric_limits<double>::infinity());
            }
            if (count>=rules.clicks) {
                auto& b=report.bursts.at(bursts++);
                check(b.index==i && near(b.value,best),"all burst endpoints vs exhaustive search");
            }
            expected[0]+=current>rules.second;
            expected[1]+=frame>rules.frame;
            expected[2]+=best>rules.burst+1e-8;
            hi[e.p2]=std::max(hi[e.p2],current);
            maxFrame=std::max(maxFrame,frame);
        }
        for (auto& b:report.breaks) actual[int(b.rule)]+=b.hits;
        check(report.maxPerFrame==maxFrame && hi[0]==report.peak[0] && hi[1]==report.peak[1],"per-player maxima");
        check(std::equal(std::begin(actual),std::end(actual),expected),"all three rule counts vs exhaustive search");
    }
}
int main() {
    boundaries();
    compare();
    std::cout << "ILL boundaries and 250 randomized macros passed\n";
}
