#pragma once
#include "hitbox_display.hpp"
#include <Geode/modify/CCDrawNode.hpp>

namespace trbot {
struct DebugStrokes {
    inline static thread_local DebugStrokes* active = nullptr;
    GJBaseGameLayer* layer;
    float width;
    DebugStrokes* previous;
    DebugStrokes(GJBaseGameLayer* owner, float pixels)
        : layer(owner), width(strokeWidth(owner->m_debugDrawNode ? static_cast<cocos2d::CCNode*>(owner->m_debugDrawNode)
                                        : owner->m_objectLayer,pixels)), previous(active) { active = this; }
    ~DebugStrokes() { active = previous; }
    static bool owns(cocos2d::CCDrawNode* node) {
        return active && (node == active->layer->m_debugDrawNode || node == active->layer->m_debugDrawNode2);
    }
    static float adjust(cocos2d::CCDrawNode* node, float original, float factor = 1.f) {
        return original>0 && owns(node) ? active->width*factor : original;
    }
};
}

class $modify(TRBotStrokes, cocos2d::CCDrawNode) {
    using Point = cocos2d::CCPoint;
    using Color = const cocos2d::ccColor4F&;
    using Align = cocos2d::BorderAlignment;
    using Scope = trbot::DebugStrokes;
    bool drawPolygon(Point* points, unsigned n, Color fill, float width, Color color, Align align) {
        return CCDrawNode::drawPolygon(points,n,fill,Scope::adjust(this,width),color,Scope::owns(this) ? Align::Inside : align);
    }
    bool drawRect(const cocos2d::CCRect& rect, Color fill, float width, Color color, Align align) {
        return CCDrawNode::drawRect(rect,fill,Scope::adjust(this,width),color,Scope::owns(this) ? Align::Inside : align);
    }
    bool drawRect(const Point& a, const Point& b, Color fill, float width, Color color, Align align) {
        return CCDrawNode::drawRect(a,b,fill,Scope::adjust(this,width),color,Scope::owns(this) ? Align::Inside : align);
    }
    bool drawCircle(const Point& center, float radius, Color fill, float width, Color color, unsigned n) {
        if (Scope::owns(this) && width>0 && radius>0 && n>=3 && n<=512) {
            std::array<Point,512> points;
            for (unsigned i=0;i<n;++i) {
                const auto angle=2*std::numbers::pi_v<float>*i/n;
                points[i]=Point{center.x+radius*std::cos(angle),center.y+radius*std::sin(angle)};
            }
            return CCDrawNode::drawPolygon(points.data(),n,fill,std::min(radius,Scope::adjust(this,width)),color,Align::Inside);
        }
        return CCDrawNode::drawCircle(center,radius,fill,width,color,n);
    }
    bool drawLines(Point* points, unsigned n, float width, Color color) {
        return CCDrawNode::drawLines(points,n,Scope::adjust(this,width),color);
    }
    bool drawSegmentEx(const Point& a, const Point& b, float radius, Color color, bool start, bool end) {
        return CCDrawNode::drawSegmentEx(a,b,Scope::adjust(this,radius,.5f),color,start,end);
    }
    bool drawSegment(const Point& a, const Point& b, float radius, Color color) {
        return CCDrawNode::drawSegment(a,b,Scope::adjust(this,radius,.5f),color);
    }
};
