#include "../src/visuals/trajectory.hpp"
#include <cstdlib>
#include <iostream>

using namespace trbot::prediction;

static void check(bool ok, const char* message) {
    if (!ok) {
        std::cerr << message << '\n';
        std::exit(1);
    }
}

int main() {
    Player p;
    p.center = {0,15};
    p.grounded = true;
    Path press, release;
    const Obstacle spike[] = {{65,0,75,27,true}};
    predict(p,true,.6,spike,press);
    predict(p,false,.6,spike,release);
    check(!press.stopped && press.points[50].y > 70, "hold clears spike");
    check(release.stopped && release.points.back() == Point{50,15}, "release hits spike at leading edge");
    check(p.center == Point{0,15} && p.grounded && p.vy == 0 && !p.pressed, "preview never changes input state");
    auto raised = p;
    raised.floor = 90;
    raised.center.y += raised.floor;
    predict(raised,false,1.5,{},release);
    check(release.points.size() == 361 && release.points.back().y == 105, "follow the level floor");
    predict(raised,true,.6,{},press);
    check(press.points.back().y > 105 && press.points[50].y > 160, "jump again after landing while held");
    const Obstacle walls[] = {{118,0,130,200},{80,0,90,200}};
    predict(p,true,.75,walls,press);
    predict(p,false,.75,walls,release);
    check(press.stopped && release.stopped && std::abs(press.points.back().x-65)<1e-5 &&
          std::abs(release.points.back().x-65)<1e-5, "earliest wall wins for both paths");
    const Obstacle ledge[] = {{-25,0,45,30}};
    p.center.y = 45;
    predict(p,false,.7,ledge,release);
    check(!release.stopped && release.points[20].y == 45 && release.points.back().y == 15,
          "walk off a ledge and land on the ground");
    p.center.y = 50;
    p.grounded = false;
    predict(p,false,.7,{},release);
    predict(p,true,.7,{},press);
    check(press.points[20]==release.points[20] && press.points.back().y>release.points.back().y,
          "cube branches after landing");
    p.inverted = true;
    p.grounded = true;
    p.center.y = 185;
    p.ceiling = 200;
    p.vx *= -1;
    predict(p,true,.1,{},press);
    predict(p,false,.1,{},release);
    check(press.points.back().x < 0 && press.points.back().y < 185 && release.points.back().y == 185,
          "reversed travel and gravity");
    p = Player{};
    p.mode = Mode::Wave;
    p.half = {5,5};
    p.center.y = 150;
    predict(p,true,.25,{},press);
    predict(p,false,.25,{},release);
    check(press.points.size() == 61 && std::abs(press.points.back().x+release.points.back().y-150)<1e-6 &&
          std::abs(press.points.back().y-150-press.points.back().x)<1e-6, "wave diagonals");
    p.mini = true;
    predict(p,true,.25,{},press);
    check(std::abs(press.points.back().y-150-2*press.points.back().x)<1e-6, "mini wave");
    const Obstacle saw{20,20,60,60,true,20};
    check(saw.sweep({0,19},{20,19},{2,2}).fraction > 1, "clear circular corner");
    check(std::abs(saw.sweep({0,40},{90,40},{2,2}).fraction-.2)<1e-6, "swept saw hit");
    const Obstacle slope{10,10,40,40,false,0,1,-1};
    check(slope.sweep({9,36},{28,36},{2,2}).fraction > 1 &&
          slope.sweep({9,36},{45,36},{2,2}).fraction < 1, "triangular slope");
    p = Player{};
    p.mode = Mode::Spider;
    p.center.y = 15;
    p.grounded = true;
    const Obstacle roof[] = {{-30,180,200,210}};
    predict(p,true,.1,roof,press);
    check(press.points[1].y == 165 && !press.stopped, "spider finds ceiling");
    p.pressed = true;
    predict(p,true,.1,roof,press);
    check(press.points.back().y == 15, "holding an existing press does not teleport twice");
    p.pressed = false;
    for (Mode mode : {Mode::Ship,Mode::Ufo,Mode::Ball,Mode::Robot,Mode::Swing}) {
        p.mode = mode;
        predict(p,true,.1,{},press);
        predict(p,false,.1,{},release);
        check(press.points.back().y > release.points.back().y, "mode responds to press");
    }
    std::cout << "Trajectory tests passed\n";
}
