#pragma once

#include "hitboxes.hpp"
#include <Geode/Geode.hpp>
#include <vector>
#include <Geode/utils/general.hpp>

namespace trbot {
inline float strokeWidth(cocos2d::CCNode* node, float pixels) {
    auto* director = cocos2d::CCDirector::sharedDirector();
    if (!node || !director->getOpenGLView()) return pixels;
    const auto frame = director->getOpenGLView()->getFrameSize() * geode::utils::getDisplayFactor();
    const auto win = director->getWinSize();
    auto a = node->convertToWorldSpace({0,0}), b = node->convertToWorldSpace({32,0});
    return worldLineWidth(pixels, std::hypot((b.x-a.x)*frame.width/std::max(1.f,win.width),
                                             (b.y-a.y)*frame.height/std::max(1.f,win.height))/32);
}

struct EditorTrail {
    HitboxTrail path;
    int id = 0, index = 0;
    std::string name;
    bool matches(GJGameLevel* level) const {
        return level && id == level->m_levelID.value() && index == level->m_levelIndex && name == level->m_levelName;
    }
    void capture(GJGameLevel* level, const HitboxTrail& run) {
        if (!level || run.samples.size() < 2) return;
        id = level->m_levelID.value();
        index = level->m_levelIndex;
        name = level->m_levelName;
        path = run;
    }
};
inline EditorTrail editorTrail;

class HitboxDisplay {
    using Node = cocos2d::CCDrawNode;
    using Point = cocos2d::CCPoint;
    using Color = cocos2d::ccColor4F;
    geode::Ref<Node> overlay;
    HitboxTrail trail;
    std::vector<unsigned> triggers;
    unsigned indexedCount = 0;
    bool showing = false;
    bool refresh = false;
    float width = 0;
    void attach(cocos2d::CCNode* world) {
        if (overlay && overlay->getParent() == world) return;
        if (overlay) overlay->removeFromParentAndCleanup(true);
        overlay = Node::create();
        if (overlay) {
            overlay->setBlendFunc({GL_ONE, GL_ONE_MINUS_SRC_ALPHA});
            world->addChild(overlay, 1000);
        }
    }

    static PlayerBox bounds(PlayerObject* player) {
        if (!player) return {};
        auto rect = player->getObjectRect();
        return {rect.getMidX(), rect.getMidY(), rect.size.width, rect.size.height, player->getRotation()};
    }

    void outline(const PlayerBox& box, bool rotated, Color color) {
        if (!box.valid()) return;
        const auto shape = box.corners(rotated);
        Point points[4];
        for (int i = 0; i < 4; ++i) points[i] = Point{shape[i].x, shape[i].y};
        color.r *= color.a; color.g *= color.a; color.b *= color.a;
        overlay->drawPolygon(points, 4, {0,0,0,0}, width, color,cocos2d::BorderAlignment::Inside);
    }

    void drawTriggers(GJBaseGameLayer* layer) {
        auto* all = layer->m_objects;
        if (!all) return;
        if (all->count() != indexedCount) {
            indexedCount = all->count();
            triggers.clear();
            for (unsigned i = 0; i < indexedCount; ++i) {
                auto* obj = static_cast<GameObject*>(all->objectAtIndex(i));
                if (obj && (obj->m_isTrigger || obj->isTrigger())) triggers.push_back(i);
            }
        }
        auto screen = cocos2d::CCDirector::sharedDirector()->getWinSize();
        auto a = overlay->convertToNodeSpace({0,0});
        float left = a.x, right = a.x, low = a.y, high = a.y;
        for (Point p : {Point{screen.width,0}, Point{0,screen.height}, Point{screen.width,screen.height}}) {
            auto c = overlay->convertToNodeSpace(p);
            left = std::min(left, c.x); right = std::max(right, c.x);
            low = std::min(low, c.y); high = std::max(high, c.y);
        }
        for (auto index : triggers) {
            auto* obj = static_cast<GameObject*>(all->objectAtIndex(index));
            if (!obj || obj->m_positionX < left - 64 || obj->m_positionX > right + 64 ||
                obj->m_positionY < low - 64 || obj->m_positionY > high + 64) continue;
            auto rect = obj->getObjectRect();
            const Color tint{1.f,.42f,1.f,.94f};
            if (rect.size.width > 0 && rect.size.height > 0) {
                overlay->drawRect(rect, {0,0,0,0}, width, tint,cocos2d::BorderAlignment::Inside);
            } else {
                const float x = float(obj->m_positionX), y = float(obj->m_positionY);
                overlay->drawSegment({x-4,y}, {x+4,y}, width/2, tint);
                overlay->drawSegment({x,y-4}, {x,y+4}, width/2, tint);
            }
        }
    }

    void drawPlayers(const HitboxTrail& path, const HitboxTrail::Sample* last, const HitboxOptions& h) {
        constexpr Color colors[] = {{1.f,.90f,.14f,1.f}, {.16f,1.f,.88f,1.f}};
        for (int p = 0; p < 2; ++p) {
            auto tint = colors[p];
            int age = int(path.samples.size());
            const int length = std::min(h.length,age-1);
            for (auto const& sample : path.samples) {
                if (--age == 0) break;
                tint.a = HitboxTrail::opacity(age,length,h.fade);
                if (tint.a > 0) outline(sample.players[p],h.rotated,tint);
            }
            if (last && h.player) outline(last->players[p],h.rotated,colors[p]);
        }
    }

    static HitboxTrail::Sample snapshot(GJBaseGameLayer* layer) {
        HitboxTrail::Sample sample{layer->m_gameState.m_levelTime,{},layer->m_currentStep};
        sample.players[0]=bounds(layer->m_player1);
        if (layer->m_gameState.m_isDualMode) sample.players[1]=bounds(layer->m_player2);
        return sample;
    }
    void displaySample(GJBaseGameLayer* layer, const HitboxTrail::Sample& current, const HitboxOptions& h) {
        if (!h.trail || trail.physics != h.physics) trail.samples.clear();
        if (!h.trail) return;
        if (!h.physics) trail.observe(current,h.length);
        if (h.inEditor) editorTrail.capture(layer->m_level,trail);
    }
public:
    void tick(GJBaseGameLayer* layer, const HitboxOptions& h) {
        if (layer->m_player1) trail.observe(snapshot(layer),h.length,true);
    }
    void drawEditor(LevelEditorLayer* layer, const HitboxOptions& h, bool testing) {
        auto world = layer->m_objectLayer;
        if (!world) return;
        if (!h.enabled) {
            if (overlay) overlay->removeFromParentAndCleanup(true);
            layer->updateDebugDraw();
            return;
        }
        attach(world);
        if (!overlay) return;
        overlay->clear();
        const float next = strokeWidth(world,h.lineWidth);
        if (width != next || refresh) {
            width = next;
            refresh = false;
            layer->updateDebugDraw();
        }
        if (h.triggers && !testing) drawTriggers(layer);
        if (testing && layer->m_player1) {
            const auto sample = snapshot(layer);
            displaySample(layer,sample,h);
            if (h.visible(layer->m_playerDied)) drawPlayers(trail,&sample,h);
        } else if (h.inEditor && h.trail && editorTrail.matches(layer->m_level) && !editorTrail.path.samples.empty()) {
            drawPlayers(editorTrail.path,&editorTrail.path.samples.back(),h);
        }
    }
    void reset() {
        trail.samples.clear();
        indexedCount = 0;
        refresh = true;
    }
    void rewound() { refresh = true; }
    void draw(PlayLayer* layer, const HitboxOptions& h) {
        auto* world = layer->m_debugDrawNode;
        if (!world || !layer->m_objectLayer || !layer->m_player1) return;
        const bool visible = h.visible(layer->m_playerDied);
        const bool changed = visible != showing || (visible && !world->isVisible());
        const float next = strokeWidth(world,h.lineWidth);
        if (next != width) refresh = true;
        width = next;
        if (changed) layer->toggleDebugDraw();
        if ((changed || (visible && refresh)) && world->isVisible()) layer->updateDebugDraw();
        showing = visible;
        refresh = false;
        if (!h.enabled || !h.trail) trail.samples.clear();
        HitboxTrail::Sample current{};
        if (h.enabled && (h.trail || (visible && h.player))) {
            current = snapshot(layer);
            if (layer->m_started) displaySample(layer,current,h);
        }
        if (!visible) {
            if (overlay) {
                if (!h.enabled) overlay->removeFromParentAndCleanup(true);
                else overlay->clear();
            }
            return;
        }
        attach(world);
        if (!overlay) return;
        overlay->clear();
        if (h.triggers) drawTriggers(layer);
        drawPlayers(trail,&current,h);
    }
};
}
