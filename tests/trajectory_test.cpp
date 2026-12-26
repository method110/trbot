#include "../src/visuals/trajectory.hpp"
#include "../src/visuals/trajectory_timing.hpp"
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
    bool switches = false, killSecond = false;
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
    bool died(int i) const { return end[i].valid(); }
    PlayerBox bounds(int i) const {
        return {sample[i].x,sample[i].y,tick<2 ? 30.f : 18.f,tick<2 ? 30.f : 18.f,90};
    }
    void endTick(float) {}
    void beginTick(float delta) {
        check(delta==dt,"tick length must match the game");
        ++tick;
    }
    void step(int i, float delta) {
        check(delta==dt,"player must receive the native delta");
        if (killSecond && i==1 && tick==2) {
            end[i] = {23,25,15,15,10};
            hit = true;
            return;
        }
        if (switches) {
            if (i==0 && (tick==1 || tick==4)) {
                count = 2;
                sample[1] = {float(tick*10),80};
            } else if (i==0 && tick==3) count = 1;
            sample[i].x += 2;
            return;
        }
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
    check(released.calls == 1 && released.tick == 3 && result[0].points.size()==3, "discard the fatal physics tick");
    check(box.valid() && box.width==18 && box.x==202 && box.y==44 && box.rotation==0,
          "use upright player bounds from the last living tick after a size portal");
    check(!showEndpoint(box,202,44) && !showEndpoint(box,211,45) && showEndpoint(box,212,45),
          "hide the endpoint containing the current player");
    auto changing = live;
    changing.switches = true;
    trace(changing,true,changing.dt,5,result);
    check(result[0].points.size()==6 && result[1].points.size()==4 &&
          result[1].points[0].split && result[1].points[2].split &&
          result[1].points[0].x==10 && result[1].points[2].x==40,
          "enter, leave and reenter dual without advancing a new player twice or linking gaps");
    auto dual = live;
    dual.dt=.125f;
    dual.count=2;
    dual.down[0]=true;
    trace(dual,true,dual.dt,4,result);
    check(dual.calls==1 && result[0].points.size()==5 && result[1].points.size()==5 &&
          !result[0].death.valid(),"dual paths and no repeat click on an existing hold");
    auto p2Impact = live;
    p2Impact.count = 2;
    p2Impact.killSecond = true;
    trace(p2Impact,false,p2Impact.dt,8,result);
    check(p2Impact.tick==2 && !result[0].death.valid() && result[1].death.width==30 &&
          result[0].points.size()==2 && result[1].points.size()==2, "both paths end on the same safe tick when P2 dies");
    auto noButton = live;
    trace(noButton,false,noButton.dt,2,result);
    check(noButton.calls==0 && !result[0].death.valid() && result[1].points.empty(),"clear old hitbox and second player");
    auto instant = live;
    instant.immediate = true;
    trace(instant,true,instant.dt,4,result);
    check(instant.tick==0 && !result[0].death.valid() && result[0].points.size()==1,
          "no endpoint over the current player on instant death");
    check(live.tick==0 && !live.down[0],"inputs stay local to branch");

    std::vector<std::pair<float,int>> timeline{{10,1},{11,2},{11,3},{13,4}};
    std::vector<int> sequence;
    auto record = [&](int id){sequence.push_back(id);};
    crossed(timeline,10,11,record);
    crossed(timeline,11,12,record);
    check(sequence==std::vector<int>{2,3}, "fire triggers once in stable order at frame boundaries");
    sequence.clear();
    crossed(timeline,13,10,record);
    check(sequence==std::vector<int>{3,2,1}, "reverse travel covers each crossed trigger");
    SpawnQueue<int> queue;
    queue.schedule(1,.125);
    queue.schedule(2,.125);
    auto independent = queue;
    sequence.clear();
    check(queue.advance(.0625,record) && sequence.empty(),"wait for delayed spawn");
    check(queue.advance(.0625,[&](int id){record(id); if (id==1) queue.schedule(3,0);}) &&
          sequence==std::vector<int>{1,2,3},"ordered spawns including a nested trigger");
    sequence.clear();
    independent.advance(.125,record);
    check(sequence==std::vector<int>{1,2},"independent trigger queue for second input branch");
    SpawnQueue<int> loop;
    loop.schedule(1,0);
    check(!loop.advance(0,[&](int id){loop.schedule(id,0);}),"bound a zero-delay trigger loop");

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
