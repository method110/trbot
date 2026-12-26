#pragma once

#include "hitbox_display.hpp"
#include "trajectory.hpp"
#include <optional>

namespace trbot {
class TrajectoryDisplay {
    using Point = prediction::Point;
    using Path = prediction::Path;
    using Mode = prediction::Mode;
    using Player = prediction::Player;
    using Node = cocos2d::CCDrawNode;
    using Color = cocos2d::ccColor4F;
    geode::Ref<Node> overlay;
    struct Entry { double x; unsigned index; };
    std::vector<Entry> fixed;
    std::vector<unsigned> moving;
    std::vector<prediction::Obstacle> nearby;
    unsigned indexed = 0;
    double ground = 0;
    Path held, released;
    struct View {
        Player player;
        bool sideways;
        bool operator==(const View&) const = default;
    };
    struct Frame {
        double time;
        int step;
        float pixel;
        TrajectoryOptions options;
        std::optional<View> players[2];
        bool operator==(const Frame&) const = default;
    };
    std::optional<Frame> previous;

    static bool physical(GameObjectType type) {
        return type == GameObjectType::Solid || type == GameObjectType::Breakable ||
               type == GameObjectType::Slope || type == GameObjectType::Hazard ||
               type == GameObjectType::AnimatedHazard;
    }

    void index(cocos2d::CCArray* all) {
        fixed.clear();
        moving.clear();
        indexed = all->count();
        for (unsigned i = 0; i < indexed; ++i) {
            auto* obj = static_cast<GameObject*>(all->objectAtIndex(i));
            if (!obj || !physical(obj->m_objectType) || obj->m_isDecoration || obj->m_isNoTouch) continue;
            if (obj->m_groupCount || obj->m_hasGroupParent || obj->m_width*std::abs(obj->m_scaleX)>150 ||
                obj->m_height*std::abs(obj->m_scaleY)>150 || obj->m_objectRadius>75)
                moving.push_back(i);
            else fixed.push_back({obj->m_positionX,i});
        }
        std::sort(fixed.begin(),fixed.end(),[](auto& a,auto& b){ return a.x < b.x; });
    }

    void collect(cocos2d::CCArray* all, const Player& p, bool sideways, float seconds) {
        nearby.clear();
        if (!all) return;
        if (all->count() != indexed) index(all);
        const double end = p.center.x + p.vx*60*seconds;
        const double left = std::min(p.center.x,end)-p.half.x;
        const double right = std::max(p.center.x,end)+p.half.x;
        const double range = p.mode == Mode::Spider ? 1800 : std::max({20.,std::abs(p.vy),std::abs(p.vx)*2})*60*seconds+30;
        const double low = p.center.y-range, high = p.center.y+range;
        const double minX = sideways ? -high : left, maxX = sideways ? -low : right;
        auto inspect = [&](unsigned i) {
            auto* obj = static_cast<GameObject*>(all->objectAtIndex(i));
            if (!obj || obj->m_isGroupDisabled || obj->m_isGroupDisabledTemp || obj->m_isDisabled ||
                obj->m_isDisabled2 || obj->m_isNoTouch || obj->m_isPassable || !physical(obj->m_objectType)) return;
            const double margin = std::max({120.,double(std::abs(obj->m_width*obj->m_scaleX)),
                double(std::abs(obj->m_height*obj->m_scaleY)),double(obj->m_objectRadius*std::max(obj->m_scaleX,obj->m_scaleY))});
            if (obj->m_positionX < minX-margin || obj->m_positionX > maxX+margin) return;
            const auto type = obj->m_objectType;
            const bool hazard = type == GameObjectType::Hazard || type == GameObjectType::AnimatedHazard;
            const double radius = hazard ? obj->getObjectRadius() : 0.;
            prediction::Obstacle body{};
            if (radius > 0) {
                const double x = obj->m_positionX, y = obj->m_positionY;
                body = {x-radius,y-radius,x+radius,y+radius,true,radius};
            } else {
                const auto& r = obj->getObjectRect();
                if (r.size.width <= 0 || r.size.height <= 0) return;
                body = {r.getMinX(),r.getMinY(),r.getMaxX(),r.getMaxY(),hazard};
                if (type == GameObjectType::Slope) {
                    body.slopeX = obj->slopeWallLeft() ? -1 : 1;
                    body.slopeY = obj->slopeFloorTop() ? 1 : -1;
                    body.hazard = obj->m_slopeIsHazard;
                }
            }
            if (sideways)
                body = {body.bottom,-body.right,body.top,-body.left,body.hazard,body.radius,body.slopeY,-body.slopeX};
            if (body.left <= right && body.right >= left && body.bottom <= high && body.top >= low)
                nearby.push_back(body);
        };
        auto start = std::lower_bound(fixed.begin(),fixed.end(),minX-120,
            [](const Entry& obj, double x) { return obj.x < x; });
        for (auto it=start; it!=fixed.end() && it->x<=maxX+120; ++it) inspect(it->index);
        for (auto i : moving) inspect(i);
    }

    static Mode mode(PlayerObject* obj) {
        if (obj->m_isDart) return Mode::Wave;
        if (obj->m_isShip) return Mode::Ship;
        if (obj->m_isBall) return Mode::Ball;
        if (obj->m_isBird) return Mode::Ufo;
        if (obj->m_isRobot) return Mode::Robot;
        if (obj->m_isSpider) return Mode::Spider;
        if (obj->m_isSwing) return Mode::Swing;
        return Mode::Cube;
    }

    std::optional<View> snapshot(GJBaseGameLayer* layer, PlayerObject* obj) {
        if (!obj || obj->m_isDead) return std::nullopt;
        const auto& rect = obj->getObjectRect();
        Player p;
        p.mode = mode(obj);
        p.center = {rect.getMidX(),rect.getMidY()};
        p.half = {rect.size.width*.5,rect.size.height*.5};
        if (p.half.x <= 0 || p.half.y <= 0 || !std::isfinite(p.center.x+p.center.y+p.half.x+p.half.y))
            return std::nullopt;
        if (obj == layer->m_player1 && !layer->m_gameState.m_flyGroundActive && !obj->m_isSideways &&
            !obj->m_isUpsideDown && obj->m_isOnGround && !obj->m_isOnSlope && !obj->m_lastGroundObject)
            ground = p.center.y-p.half.y;
        p.floor = p.center.y-p.half.y >= ground-.1 ? ground : -1e9;
        if (obj->m_isSideways) {
            p.center = {p.center.y,-p.center.x};
            std::swap(p.half.x,p.half.y);
            p.floor = -1e9;
        } else if (layer->m_gameState.m_flyGroundActive) {
            const double height = layer->m_gameState.m_lastModeHeight;
            const double center = layer->m_gameState.m_flyCameraY;
            if (height >= 60 && std::abs(center-p.center.y) <= height*.5-p.half.y+.1) {
                p.floor = center-height*.5;
                p.ceiling = center+height*.5;
            }
        }
        p.inverted = obj->m_isUpsideDown;
        p.mini = obj->m_vehicleSize < .85f;
        p.grounded = obj->m_isOnGround || obj->m_isOnSlope;
        p.dashing = obj->m_isDashing;
        const auto button = obj->m_holdingButtons.find(static_cast<int>(PlayerButton::Jump));
        p.pressed = button != obj->m_holdingButtons.end() && button->second;
        if (obj->m_wasRobotJump && p.pressed)
            p.robotTime = std::clamp(.32-(obj->m_totalTime-obj->m_lastJumpTime),0.,.32);
        p.vx = obj->getCurrentXVelocity();
        if (!obj->m_isPlatformer && obj->m_isGoingLeft) p.vx = -std::abs(p.vx);
        p.vy = obj->m_yVelocity;
        const auto speed = obj->m_playerSpeed;
        const double impulse = speed < .8f ? 10.62 : speed < 1.f ? 11.18 : speed < 1.2f ? 11.42 : 11.23;
        p.jump = (obj->m_yStart > 5 && obj->m_yStart < 16 ? obj->m_yStart : impulse)*(p.mini ? .8 : 1.);
        const auto gravity = std::abs(obj->m_gravity);
        p.gravity = (gravity > .01 && gravity < 5 ? gravity : .9582)*obj->m_gravityMod;
        if (!std::isfinite(p.vx+p.vy+p.gravity)) return std::nullopt;
        return View{p,obj->m_isSideways};
    }

    static Color color(unsigned value) {
        return {float((value>>16)&255)/255,float((value>>8)&255)/255,float(value&255)/255,1};
    }

    void paint(const Path& path, const Path* underneath, bool sideways, float pixel, float width, Color tint) {
        auto world = [sideways](Point p) {
            return sideways ? cocos2d::CCPoint{float(-p.y),float(p.x)} : cocos2d::CCPoint{float(p.x),float(p.y)};
        };
        auto& points = path.points;
        auto prev = world(points.front());
        double distance = 0;
        for (size_t i = 1; i < points.size(); ++i) {
            const auto next = world(points[i]);
            const auto length = std::hypot(next.x-prev.x,next.y-prev.y);
            if (i+1 < points.size() && length < pixel*2) continue;
            const bool shared = underneath && i < underneath->points.size() && points[i] == underneath->points[i];
            if (length > .0001f && (!shared || std::fmod(distance,16*pixel) >= 8*pixel))
                overlay->drawSegment(prev,next,width*.5f,tint);
            distance += length;
            prev = next;
        }
        if (path.stopped) {
            const float size = std::max(2.5f*pixel,width*1.25f);
            overlay->drawDot(prev,size+pixel,{.06f,.08f,.11f,1});
            overlay->drawDot(prev,size,tint);
        }
    }

    void drawPlayer(GJBaseGameLayer* layer, const View& view, const TrajectoryOptions& options, float pixel) {
        const auto& [p,sideways] = view;
        collect(layer->m_objects,p,sideways,options.seconds);
        const float width = pixel*options.lineWidth;
        if (options.hold) {
            prediction::predict(p,true,options.seconds,nearby,held);
            paint(held,nullptr,sideways,pixel,width,color(options.holdColor));
        }
        if (options.release) {
            prediction::predict(p,false,options.seconds,nearby,released);
            paint(released,options.hold ? &held : nullptr,sideways,pixel,width,color(options.releaseColor));
        }
    }
public:
    void reset() {
        previous.reset();
        indexed = 0;
        ground = 0;
        fixed.clear();
        moving.clear();
    }
    void draw(GJBaseGameLayer* layer, const TrajectoryOptions& options, bool playing) {
        auto* world = layer->m_objectLayer;
        const bool active = options.enabled && playing && world && layer->m_player1;
        if (overlay && (!active || overlay->getParent() != world)) {
            overlay->removeFromParentAndCleanup(true);
            overlay = nullptr;
            reset();
        }
        if (!active) return;
        if (!overlay) {
            overlay = Node::create();
            if (!overlay) return;
            overlay->setBlendFunc({GL_ONE, GL_ONE_MINUS_SRC_ALPHA});
            world->addChild(overlay,1001);
        }
        const float pixel = strokeWidth(world,1.f);
        if (layer->m_playerDied || layer->m_levelEndAnimationStarted || !std::isfinite(pixel) || pixel <= 0) {
            overlay->clear();
            previous.reset();
            return;
        }
        Frame frame{layer->m_gameState.m_levelTime,layer->m_currentStep,pixel,options,{}};
        frame.players[0] = snapshot(layer,layer->m_player1);
        if (layer->m_gameState.m_isDualMode) frame.players[1] = snapshot(layer,layer->m_player2);
        if (previous && *previous == frame && layer->m_objects && layer->m_objects->count() == indexed) return;
        previous = frame;
        overlay->clear();
        for (auto& view : frame.players) if (view) drawPlayer(layer,*view,options,pixel);
    }
};
}
