#pragma once

#include "hitbox_display.hpp"
#include "trajectory_native.hpp"
#include <optional>

namespace trbot {
class TrajectoryDisplay {
    using Path = prediction::Path;
    using Node = cocos2d::CCDrawNode;
    using Color = cocos2d::ccColor4F;
    geode::Ref<Node> overlay;
    prediction::Simulator simulator;
    prediction::Forecast paths;
    struct View {
        float x, y;
        double velocity;
        bool pressed;
        int mode;
        bool operator==(const View&) const = default;
    };
    struct Frame {
        double time;
        int step;
        float delta, pixel;
        float boxWidth;
        TrajectoryOptions options;
        std::optional<View> players[2];
        bool operator==(const Frame&) const = default;
    };
    std::optional<Frame> previous;

    static std::optional<View> snapshot(PlayerObject* obj) {
        if (!obj || obj->m_isDead) return std::nullopt;
        auto button = obj->m_holdingButtons.find(static_cast<int>(PlayerButton::Jump));
        auto pos = obj->getPosition();
        const int flags = obj->m_isShip | obj->m_isBall<<1 | obj->m_isBird<<2 | obj->m_isRobot<<3 |
                          obj->m_isDart<<4 | obj->m_isSpider<<5 | obj->m_isSwing<<6 | obj->m_isUpsideDown<<7;
        return View{pos.x,pos.y,obj->m_yVelocity,button != obj->m_holdingButtons.end() && button->second,flags};
    }

    static Color color(unsigned value) {
        return {float((value>>16)&255)/255,float((value>>8)&255)/255,float(value&255)/255,1};
    }

    void paint(const Path& path, const Path* underneath, float pixel, float width, Color tint) {
        const auto& points = path.points;
        if (points.size() < 2) return;
        cocos2d::CCPoint prev{points.front().x,points.front().y};
        double distance = 0;
        for (size_t i = 1; i < points.size(); ++i) {
            const cocos2d::CCPoint next{points[i].x,points[i].y};
            if (points[i].split) {
                prev = next;
                distance = 0;
                continue;
            }
            const auto length = std::hypot(next.x-prev.x,next.y-prev.y);
            if (i+1 < points.size() && !points[i+1].split && length < pixel*2) continue;
            const bool shared = underneath && i < underneath->points.size() && points[i] == underneath->points[i];
            if (length > .0001f && (!shared || std::fmod(distance,16*pixel) >= 8*pixel))
                overlay->drawSegment(prev,next,width*.5f,tint);
            distance += length;
            prev = next;
        }
    }

    void deathBox(const PlayerBox& box, const Frame& frame, Color tint) {
        if (!box.valid()) return;
        for (auto& player : frame.players)
            if (player && !prediction::showEndpoint(box,player->x,player->y)) return;
        auto shape = box.corners(false);
        cocos2d::CCPoint corners[4];
        for (size_t i=0; i<4; ++i) corners[i] = cocos2d::CCPoint{shape[i].x,shape[i].y};
        const auto width = std::min(frame.pixel*frame.boxWidth,.45f*std::min(box.width,box.height));
        overlay->drawPolygon(corners,4,{0,0,0,0},width,tint,cocos2d::BorderAlignment::Inside);
    }

public:
    void reset() {
        previous.reset();
        simulator.reset();
        if (overlay) overlay->clear();
    }
    void draw(GJBaseGameLayer* layer, const TrajectoryOptions& options, const HitboxOptions& boxes, bool playing) {
        auto* world = layer->m_objectLayer;
        const bool active = options.enabled && playing && world && layer->m_player1;
        if (overlay && (!active || overlay->getParent() != world)) {
            overlay->removeFromParentAndCleanup(true);
            overlay = nullptr;
            reset();
        }
        if (!active || prediction::simulating()) return;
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
        Frame frame{layer->m_gameState.m_levelTime,layer->m_currentStep,prediction::playerDelta(layer),pixel,
                    boxes.lineWidth,options,{}};
        frame.players[0] = snapshot(layer->m_player1);
        if (layer->m_gameState.m_isDualMode) frame.players[1] = snapshot(layer->m_player2);
        if (previous && *previous == frame) return;
        overlay->clear();
        if (!frame.players[0] || !simulator.run(layer,options,frame.delta,paths)) {
            previous.reset();
            return;
        }
        previous = frame;
        const float width = pixel*options.lineWidth;
        for (int i=0; i<2; ++i) {
            if (options.hold) paint(paths.hold[i],nullptr,pixel,width,color(options.holdColor));
            if (options.release) paint(paths.release[i],options.hold ? &paths.hold[i] : nullptr,pixel,width,color(options.releaseColor));
            if (options.hold) deathBox(paths.hold[i].death,frame,color(options.holdColor));
            if (options.release) deathBox(paths.release[i].death,frame,color(options.releaseColor));
        }
    }
};
}
