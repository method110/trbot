#pragma once

#include "trajectory_options.hpp"
#include <span>
#include <vector>

namespace trbot::prediction {
struct Point {
    double x, y;
    bool operator==(const Point&) const = default;
};

enum class Mode { Cube, Ship, Ball, Ufo, Wave, Robot, Spider, Swing };

struct Player {
    Point center{}, half{15,15};
    Mode mode = Mode::Cube;
    double vx = 5.193, vy = 0, gravity = .9582, jump = 11.18;
    double floor = 0, ceiling = 1e9, robotTime = 0;
    bool grounded = false, inverted = false, pressed = false, mini = false, dashing = false;
    bool operator==(const Player&) const = default;
};

struct Contact {
    double fraction = 2;
    int normalY = 0;
};

struct Obstacle {
    double left, bottom, right, top;
    bool hazard = false;
    double radius = 0;
    int slopeX = 0, slopeY = 0;

    Contact sweep(Point a, Point b, Point half) const {
        if (std::min(a.x,b.x) >= right+half.x || std::max(a.x,b.x) <= left-half.x ||
            std::min(a.y,b.y) >= top+half.y || std::max(a.y,b.y) <= bottom-half.y) return {};
        double enter = 0, exit = 1;
        int normal = 0;
        auto clip = [&](double distance, double change, int ny = 0) {
            if (std::abs(change) < 1e-10) return distance > 1e-6;
            const double t = -distance/change;
            if (change > 0) {
                if (t >= enter-1e-7) {
                    enter = std::max(enter,t);
                    normal = ny;
                }
            } else exit = std::min(exit,t);
            return enter < exit;
        };
        const double dx = b.x-a.x, dy = b.y-a.y;
        if (!clip(a.x-left+half.x,dx) || !clip(right+half.x-a.x,-dx) ||
            !clip(a.y-bottom+half.y,dy,-1) || !clip(top+half.y-a.y,-dy,1)) return {};
        const double cx = (left+right)*.5, cy = (bottom+top)*.5;
        if (slopeX && slopeY) {
            const double nx = slopeX*(top-bottom), ny = slopeY*(right-left);
            if (!clip(nx*(a.x-cx)+ny*(a.y-cy)+std::abs(nx)*half.x+std::abs(ny)*half.y,
                      nx*dx+ny*dy)) return {};
        }
        if (radius > 0) {
            const double x = a.x+enter*dx-cx, y = a.y+enter*dy-cy;
            if (std::abs(x) > half.x && std::abs(y) > half.y) {
                const double u = x-std::copysign(half.x,x), v = y-std::copysign(half.y,y);
                const double dist = u*u+v*v-radius*radius;
                if (dist > 0) {
                    const double dot = u*dx+v*dy, len = dx*dx+dy*dy;
                    const double disc = dot*dot-len*dist;
                    if (dot >= 0 || disc < 0 || len == 0) return {};
                    enter += (-dot-std::sqrt(disc))/len;
                    if (enter > exit) return {};
                }
            }
        }
        return {enter, hazard || radius > 0 || slopeX ? 0 : normal};
    }
};

struct Path {
    std::vector<Point> points;
    bool stopped = false;
};

inline void advanceVelocity(Player& p, bool hold, bool press, double dt) {
    const double up = p.inverted ? -1. : 1.;
    if (p.dashing && hold) return;
    if (p.mode == Mode::Wave) {
        p.vy = (hold ? up : -up)*std::abs(p.vx)*(p.mini ? 2 : 1);
        return;
    }
    const double g = p.gravity*dt*.9;
    if (p.mode == Mode::Ship) {
        const double v = p.vy*up;
        const double acceleration = hold ? (v < 0 ? 1.25 : .8) : (v > 0 ? -1.05 : -.65);
        p.vy = up*std::clamp(v+g*acceleration*(p.mini ? 1.25 : 1.),-6.4,8.);
        return;
    }
    if (p.mode == Mode::Ball && press && p.grounded) {
        p.inverted = !p.inverted;
        p.vy = up*p.jump*.3;
    } else if (p.mode == Mode::Swing && press) {
        p.inverted = !p.inverted;
        p.vy *= .8;
    } else if (p.mode == Mode::Ufo && press) {
        p.vy = up*(p.mini ? 6. : 7.);
    } else if (p.mode == Mode::Cube && p.grounded && hold) {
        p.vy = up*p.jump;
    } else if (p.mode == Mode::Robot && hold) {
        if (press && p.grounded) p.robotTime = .32;
        if (p.robotTime > 0) {
            p.robotTime -= dt/60.;
            p.vy = up*p.jump*.5;
            return;
        }
    }
    const double direction = p.inverted ? -1. : 1.;
    const double fall = p.mode == Mode::Ufo ? 6.4 : p.mode == Mode::Swing ? 8. : 15.;
    const double scale = p.mode == Mode::Swing ? .55 : p.mode == Mode::Ufo ? .75 : 1.;
    p.vy = direction*std::max(-fall,p.vy*direction-g*scale);
}

inline void predict(Player p, bool hold, double seconds, std::span<const Obstacle> objects, Path& path) {
    path.stopped = false;
    path.points.clear();
    const int steps = std::isfinite(seconds) ?
        int(std::round(std::clamp(seconds,0.,double(TrajectoryOptions::maxSeconds))*240)) : 0;
    path.points.reserve(steps+1);
    path.points.push_back(p.center);
    const bool wave = p.mode == Mode::Wave;
    const bool fly = p.mode == Mode::Ship || p.mode == Mode::Ufo || p.mode == Mode::Swing;
    for (int i=0; i<steps; ++i) {
        const bool press = i == 0 && hold && !p.pressed;
        const bool teleport = press && p.mode == Mode::Spider && p.grounded;
        const Point a = p.center;
        if (teleport) {
            p.inverted = !p.inverted;
            p.vy = 0;
        } else advanceVelocity(p,hold,press,.25);
        Point b{a.x+p.vx*.25, a.y+p.vy*(wave || (p.dashing && hold) ? .25 : .225)};
        if (teleport) b = {a.x,a.y+(p.inverted ? 1800 : -1800)};
        p.grounded = false;
        const int up = p.inverted ? -1 : 1;
        Contact first;
        if (b.y < p.floor+p.half.y && b.y < a.y)
            first = {std::max(0.,(p.floor+p.half.y-a.y)/(b.y-a.y)),1};
        if (b.y > p.ceiling-p.half.y && b.y > a.y)
            first = {std::max(0.,(p.ceiling-p.half.y-a.y)/(b.y-a.y)),-1};
        bool boundary = true;
        for (const auto& obstacle : objects) {
            const auto hit = obstacle.sweep(a,b,p.half);
            if (hit.fraction <= 1 && (hit.fraction < first.fraction || (hit.fraction == first.fraction && !hit.normalY))) {
                first = hit;
                boundary = false;
            }
        }
        if (first.fraction <= 1) {
            b.y = a.y+(b.y-a.y)*first.fraction;
            if (first.normalY && (boundary || (!wave && (first.normalY == up || fly)))) {
                p.vy = 0;
                p.grounded = first.normalY == up;
                const Point contact{a.x+(b.x-a.x)*first.fraction,b.y};
                if (b.x != contact.x) {
                    for (const auto& obstacle : objects) {
                        const auto hit = obstacle.sweep(contact,b,p.half);
                        if (hit.fraction > 1) continue;
                        b.x = contact.x+(b.x-contact.x)*hit.fraction;
                        path.stopped = true;
                    }
                }
            } else {
                b.x = a.x+(b.x-a.x)*first.fraction;
                path.stopped = true;
            }
        } else if (teleport) break;
        path.points.push_back(b);
        p.center = b;
        if (path.stopped) break;
    }
}
}
