#include "widgets.hpp"
#include <utility>

namespace trbot::ui {
namespace {
string pendingTip;

float modifierBadge(ImDrawList* draw, ImVec2 screen, bool selecting, bool snapping) {
    if (!selecting && !snapping) return 0;
    const char* badge = selecting ? "Shift   Range select" : "Ctrl   0.25× steps";
    const float w = widthOf(badge,14,true)+36;
    const float left = screen.x-w+6, top = screen.y-titleH;
    draw->AddRectFilled({left,top+5},{screen.x-9,screen.y-5},selectedBg,5);
    draw->AddText(face(true),fontPixels(14),{left+8,top+9},blue,badge);
    return w;
}

void hintBar(ImDrawList* draw, ImVec2 screen, string& text, int strength, bool selecting, bool snapping) {
    const float top = screen.y - titleH;
    draw->AddRectFilled({0,top}, screen, alpha(soft,strength*menuAlpha/255));
    draw->AddRectFilled({0,top}, {screen.x,top+1}, alpha(line,strength));
    const float badgeW = modifierBadge(draw,screen,selecting,snapping);
    if (text.empty()) return;
    for (auto i = text.find('\n'); i != string::npos; i = text.find('\n', i+1))
        text.replace(i,1,"   ·   ");
    const float pixels = fontPixels(15), room = screen.x - 32 - badgeW;
    auto* font = face(false);
    if (font->CalcTextSizeA(pixels, FLT_MAX, 0, text.c_str()).x > room) {
        const char* limit = nullptr;
        font->CalcTextSizeA(pixels, room-widthOf("…",15), 0, text.c_str(), nullptr, &limit);
        text.resize(limit - text.c_str());
        text += "…";
    }
    draw->AddText(font, pixels, {16,top+std::floor((titleH-pixels)/2)}, alpha(ink,strength), text.c_str());
}

void edgeGlow(ImVec2 a, ImVec2 b, ImVec2 focus, float amount) {
    constexpr float r = 10.f;
    struct Band { float offset, opacity; };
    static constexpr Band bands[] = {
        {-2.f,0}, {-.65f,115}, {.2f,215}, {1.5f,90}, {4.f,44}, {8.f,16}, {14.f,0}
    };
    constexpr unsigned count = std::size(bands);
    auto* draw = GetWindowDrawList();
    const ImVec2 centers[] = {{b.x-r,a.y+r},{b.x-r,b.y-r},{a.x+r,b.y-r},{a.x+r,a.y+r}};
    auto uv = GetFontTexUvWhitePixel();
    draw->PushClipRectFullScreen();
    int samples = 0;
    auto edgeSteps = [&](int i) {
        return std::max(1, int(std::ceil(((i%2 ? b.x-a.x : b.y-a.y)-2*r)/12)));
    };
    for (int i=0; i<4; ++i) samples += edgeSteps(i) + 6;
    draw->PrimReserve(samples*(count-1)*6, samples*count);
    const unsigned first = draw->_VtxCurrentIdx;
    auto point = [&](ImVec2 center, float nx, float ny) {
        const float dx = center.x + r*nx - focus.x;
        const float dy = center.y + r*ny - focus.y;
        const float fade = std::max(0.f, 1.f - (dx*dx + dy*dy) / 11236.f);
        const unsigned base = draw->_VtxCurrentIdx;
        const unsigned next = base + count == first + samples*count ? first : base+count;
        for (auto band : bands) {
            float radius = r + band.offset;
            draw->PrimWriteVtx({center.x+radius*nx,center.y+radius*ny}, uv,
                               alpha(blue, int(band.opacity*amount*fade*fade)));
        }
        for (unsigned j=0; j+1<count; ++j) {
            draw->PrimWriteIdx(base+j); draw->PrimWriteIdx(base+j+1); draw->PrimWriteIdx(next+j);
            draw->PrimWriteIdx(next+j); draw->PrimWriteIdx(base+j+1); draw->PrimWriteIdx(next+j+1);
        }
    };
    for (int i=0; i<4; ++i) {
        auto c = centers[i], to = centers[(i+1)%4];
        constexpr float quadrant = std::numbers::pi_v<float> / 2;
        for (int j=0; j<6; ++j) {
            float angle = quadrant * (i-1 + j/6.f);
            point(c, std::cos(angle), std::sin(angle));
        }
        for (int j=0, steps=edgeSteps(i); j<steps; ++j) {
            float t = float(j) / steps;
            point({std::lerp(c.x,to.x,t),std::lerp(c.y,to.y,t)}, std::cos(i*quadrant), std::sin(i*quadrant));
        }
    }
    draw->PopClipRect();
}
}

void tooltip(const string& text) { pendingTip = text; }

void drawTooltip(bool enabled, bool below, int opacity, bool selecting, bool snapping) {
    auto text = std::exchange(pendingTip, {});
    if (!below && (selecting || snapping))
        modifierBadge(GetForegroundDrawList(),{GetWindowWidth(),std::min(screenBottom(),GetWindowHeight()+titleH)},selecting,snapping);
    if (!enabled || (!below && text.empty())) return;
    const auto& io = GetIO();
    if (!IsMousePosValid()) text.clear();
    const int strength = (opacity*255 + 50)/100;
    if (below) {
        auto* draw = IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup) ? GetWindowDrawList() : GetForegroundDrawList();
        hintBar(draw,GetWindowSize(),text,strength,selecting,snapping);
        return;
    }
    if (text.empty()) return;
    auto* d = GetForegroundDrawList();
    auto* font = face(false);
    const float pixels = fontPixels(15), wrap = std::min(400.f, io.DisplaySize.x*.44f-24);
    const auto measured = font->CalcTextSizeA(pixels, FLT_MAX, wrap, text.c_str());
    const ImVec2 size{std::ceil(measured.x)+26, std::ceil(measured.y)+14};
    const auto origin = GetMainViewport()->Pos;
    auto pos = besideCursor({io.MousePos.x-origin.x, io.MousePos.y-origin.y},size,io.DisplaySize);
    pos.x += origin.x;
    pos.y += origin.y;
    const ImVec2 end{pos.x+size.x, pos.y+size.y};
    d->AddRectFilled(pos, end, alpha(panel,strength), 7);
    d->AddRect(pos, end, alpha(mix(line,muted,.25f),strength), 7);
    d->AddText(font, pixels, {pos.x+13,pos.y+7}, alpha(ink,strength), text.c_str(), nullptr, wrap);
}

void endFlyout(bool allow) {
    const auto& io = GetIO();
    const auto a = GetWindowPos(), size = GetWindowSize(), mouse = io.MousePos;
    const ImVec2 b{a.x+size.x,a.y+size.y};
    const ImVec2 focus{std::clamp(mouse.x,a.x,b.x),std::clamp(mouse.y,a.y,b.y)};
    constexpr float margin = 18, dismiss = 86;
    auto storage = GetStateStorage();
    auto entry = GetID("##enter");
    auto fromX = GetID("##fromX"), fromY = GetID("##fromY");
    auto oldHeight = GetID("##flyoutHeight"), oldWidth = GetID("##flyoutWidth");
    const bool resized = storage->GetFloat(oldHeight)!=size.y || storage->GetFloat(oldWidth)!=size.x;
    if (IsWindowAppearing() || resized) {
        storage->SetFloat(oldHeight,size.y);
        storage->SetFloat(oldWidth,size.x);
        storage->SetBool(entry, IsMousePosValid());
        storage->SetFloat(fromX, mouse.x);
        storage->SetFloat(fromY, mouse.y);
    } else if (allow && closeDistantPanels && IsMousePosValid() && !io.AppFocusLost &&
               !io.WantTextInput && !IsAnyItemActive() && !IsMouseDown(0) && !IsMouseDown(1) &&
               !IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId)) {
        float distance = std::hypot(mouse.x-focus.x,mouse.y-focus.y);
        if (storage->GetBool(entry)) {
            if (distance <= margin) storage->SetBool(entry, false);
            else distance = std::min(distance, std::hypot(mouse.x-storage->GetFloat(fromX),
                                                         mouse.y-storage->GetFloat(fromY)));
        }
        if (distance >= dismiss) CloseCurrentPopup();
        else if (distance > margin) {
            const float t = (distance-margin)/(dismiss-margin);
            edgeGlow(a,b,focus,t*t*(3-2*t));
        }
    }
    EndPopup();
}
}
