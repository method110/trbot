#include "../src/visuals/trajectory.hpp"
#include <cstdlib>
#include <iostream>
#include <map>
#include <stdexcept>

using namespace trbot;
using namespace trbot::prediction;

static void check(bool ok, const char* message) {
    if (!ok) {
        std::cerr << message << '\n';
        std::exit(1);
    }
}

struct SampledRun {
    int count = 1;
    int tick = 0, calls = 0;
    bool down[2]{}, hit = false, immediate = false;
    float dt = .25f;
    Point sample[2]{{10,15},{10,80}};
    PlayerBox end[2]{};

    int players() const { return count; }
    bool held(int i) const { return down[i]; }
    void button(int i, bool press) {
        ++calls;
        down[i] = press;
        if (immediate) {
            end[i] = {10,15,10,10,0};
            hit = true;
        }
    }
    bool finished() const { return hit; }
    Point position(int i) const { return sample[i]; }
    PlayerBox death(int i) const { return end[i]; }
    void beginTick(float delta) {
        check(delta==dt,"tick length must match the game");
        ++tick;
    }
    void step(int i, float delta) {
        check(delta==dt,"player must receive the native delta");
        if (tick==1) sample[i] = {12,down[i] ? 23.f : 15.f,false};
        else if (tick==2) sample[i] = {202,44,true};
        else if (tick==3 && !down[i]) {
            sample[i] = {204,42,false};
            end[i] = {205,41,18,18,90};
            hit = true;
        } else sample[i] = {204,51,false};
    }
};

int main() {
    check(tickCount(.75f,.25f) == 180 && tickCount(.75f,.125f) == 360, "observed physics interval");
    check(tickCount(.75f,0) == 0 && tickCount(.75f,NAN) == 0 && tickCount(1,1e-8f)==4096, "guard bad steps");

    Paths result;
    SampledRun live;
    auto pressed = live;
    trace(pressed,true,pressed.dt,4,result);
    check(pressed.calls==1 && result[0].points.size()==5 && !result[0].death.valid(),"single press, no marker on timeout");
    check(result[0].points.front() == Point{10,15} && result[0].points[1].y==23 &&
          result[0].points[2].split && !result[0].points[3].split,"native points and teleport break");
    auto released = live;
    released.down[0] = true;
    trace(released,false,released.dt,40,result);
    const auto& box = result[0].death;
    check(released.calls == 1 && released.tick == 3 && result[0].points.size()==4, "release and stop on impact");
    check(box.valid() && box.width==18 && box.x==205 && box.y==41 && box.rotation==90,
          "use collision geometry after size portal, not last point");
    auto corners = box.corners(true);
    check(std::abs(corners[0].x-196)<.001f && std::abs(corners[0].y-50)<.001f, "rotated final hitbox");
    auto dual = live;
    dual.dt=.125f;
    dual.count=2;
    dual.down[0]=true;
    trace(dual,true,dual.dt,4,result);
    check(dual.calls==1 && result[0].points.size()==5 && result[1].points.size()==5 &&
          !result[0].death.valid(),"dual paths and no repeat click on an existing hold");
    auto noButton = live;
    trace(noButton,false,noButton.dt,2,result);
    check(noButton.calls==0 && !result[0].death.valid() && result[1].points.empty(),"clear old hitbox and second player");
    auto instant = live;
    instant.immediate = true;
    trace(instant,true,instant.dt,4,result);
    check(instant.tick==0 && result[0].death.width==10 && result[0].points.size()==1,
          "keep the hitbox when input causes death before the first full tick");
    check(live.tick==0 && !live.down[0],"inputs stay local to branch");

    std::map<int,int> flags{{3,42}};
    auto* player = &live;
    try {
        ScopedValue playerSwap(player,&pressed);
        ScopedValue scratch(flags,flags);
        flags[3] = 4;
        flags[18] = 2;
        check(player==&pressed,"the preview is active inside its scope");
        throw std::runtime_error("interrupted");
    } catch (const std::runtime_error&) {}
    check(player==&live && flags.size()==1 && flags.at(3)==42,"restore player and activation state even on exit");
    std::cout << "Trajectory tests passed\n";
}
