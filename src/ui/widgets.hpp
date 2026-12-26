#pragma once
#include "imgui.h"
#include <algorithm>
#include <string>
#include <cmath>
#include <numbers>
#include <cstdio>

namespace trbot::ui {
using namespace ImGui;
using std::string;
constexpr float titleH = 34, navW = 132, footerH = 112, rowH = 23, controlH = 32, rowGap = 12;
constexpr float smallH = 28, gap = 8, inset = 22, radius = 6, switchW = 32, windowButtonW = 37;
constexpr float compactSwitchWidth = 122;
inline float headerDragEnd(float width) { return width - 3 * windowButtonW - compactSwitchWidth; }

inline float screenBottom() {
    auto* viewport = GetMainViewport();
    return viewport->Pos.y + viewport->Size.y;
}
inline float popupY(float desired, float h) {
    const float top = GetMainViewport()->Pos.y + 4;
    return std::clamp(desired, top, std::max(top, screenBottom()-h-4));
}

struct MenuLayout {
    ImVec2 size;
    float scale;
    ImVec2 maxOrigin;
};
inline MenuLayout menuLayout(ImVec2 screen, bool compact, bool maximized, int percent = 100, bool below = true) {
    const float extra = footerH + (below ? titleH : 0.f);
    const float minW = 900, minH = 450 + extra;
    const float scale = std::min({std::clamp(percent, 75, 200) / 100.f, screen.x / minW, screen.y / minH});
    ImVec2 size{std::max(minW, std::floor(screen.x / scale)),
                std::max(minH, std::floor(screen.y / scale))};
    if (!maximized) {
        size.x = compact ? minW : std::min(1060.f, size.x);
        size.y = compact ? minH : std::min(592.f+extra, size.y);
    }
    return {size, scale, {std::max(0.f, screen.x - size.x*scale),
                          std::max(0.f, screen.y - size.y*scale)}};
}
constexpr float fontPixels(float lineSize) { return lineSize + 3.f; }
constexpr ImU32 rgb(unsigned hex) {
    return IM_COL32(hex >> 16, (hex >> 8) & 255, hex & 255, 255);
}
struct Theme {
    const char *name;
    bool dark;
    ImU32 surface, panel, soft, line, ink, muted, accent, secondary;
    bool whiteAccentText = false;
};
inline constexpr Theme themes[] = {
    {"Light", false, rgb(0xffffff), rgb(0xf6f8fc), rgb(0xeff3f9), rgb(0xdee4ed),
     rgb(0x1d283b), rgb(0x5b6a81), rgb(0x2f5dc1), rgb(0x12867b)},
    {"Midnight", true, rgb(0x161b26), rgb(0x1c2331), rgb(0x242d3d), rgb(0x344055),
     rgb(0xeff4fc), rgb(0xabbad0), rgb(0x8db5ff), rgb(0x55d6bf)},
    {"Orchid", false, rgb(0xfffcff), rgb(0xf8f4fd), rgb(0xf1ebf9), rgb(0xe4d9f0),
     rgb(0x31233f), rgb(0x725f80), rgb(0x7942b5), rgb(0x14798a)},
    {"Forest", true, rgb(0x13221f), rgb(0x192d29), rgb(0x203b34), rgb(0x345149),
     rgb(0xedfaf3), rgb(0xabc8bf), rgb(0x74e0b0), rgb(0x85c7ff)},
    {"Ivory", false, rgb(0xfff9ed), rgb(0xf8f0df), rgb(0xf2e8d4), rgb(0xdfd3bc),
     rgb(0x382f25), rgb(0x71604c), rgb(0x99520d), rgb(0x137364)},
    {"Mist", false, rgb(0xe5f2f4), rgb(0xd9eaed), rgb(0xd1e4e9), rgb(0xb4cfd5),
     rgb(0x173139), rgb(0x435f68), rgb(0x036777), rgb(0x79509c)},
    {"Slate", true, rgb(0x3c495e), rgb(0x344055), rgb(0x48576e), rgb(0x60718b),
     rgb(0xf6faff), rgb(0xccdaec), rgb(0x96e0ff), rgb(0xffd690)},
    {"Plum", true, rgb(0x302039), rgb(0x392745), rgb(0x463052), rgb(0x5c4369),
     rgb(0xfff5ff), rgb(0xd7bedf), rgb(0xf6a7df), rgb(0xa6c8ff)},
    {"Ember", true, rgb(0x231c1b), rgb(0x2d2421), rgb(0x392d29), rgb(0x564038),
     rgb(0xfff4e8), rgb(0xcfb6a7), rgb(0xffaa64), rgb(0x9bd5c3)},
    {"Onyx", true, rgb(0x07080a), rgb(0x0e1014), rgb(0x191c20), rgb(0x303338),
     rgb(0xf6f8fb), rgb(0xa2abb9), rgb(0xe5ebf5), rgb(0x58decf)},
    {"Cobalt", true, rgb(0x13151b), rgb(0x181a23), rgb(0x222531), rgb(0x2b2e3a),
     rgb(0xf2f5ff), rgb(0xadb7ca), rgb(0x477fff), rgb(0x6ad8cb), true},
};
inline ImU32 mix(ImU32 a, ImU32 b, float t) {
    auto u = ColorConvertU32ToFloat4(a), v = ColorConvertU32ToFloat4(b);
    return ColorConvertFloat4ToU32({u.x + (v.x - u.x) * t, u.y + (v.y - u.y) * t,
                                    u.z + (v.z - u.z) * t, 1});
}
inline ImU32 alpha(ImU32 color, int opacity) {
    return (color & ~IM_COL32_A_MASK) | (ImU32(opacity) << IM_COL32_A_SHIFT);
}
inline ImU32 surface, ink, muted, faint, blue, red, teal, violet, gold, line, panel, soft, selectedBg,
    darkBlue, onAccent, dangerBg, handle, lane, meterLeft, meterRight;
inline int currentTheme = 0;
inline int menuAlpha = 255;
inline ImU32 backdrop(ImU32 c) { return alpha(c,menuAlpha); }
inline ImU32 sourceColor(int id) {
    return id == 1 ? blue : id == 2 ? teal : id == 3 ? violet : id % 2 ? gold : red;
}
inline ImFont *face(bool bold) {
    auto &fonts = GetIO().Fonts->Fonts;
    return bold ? fonts.back() : fonts.front();
}
inline void setupStyle(int index = 0) {
    currentTheme = index;
    auto &t = themes[index];
    t.dark ? StyleColorsDark() : StyleColorsLight();
    surface = t.surface;
    ink = t.ink;
    muted = t.muted;
    blue = t.accent;
    teal = t.secondary;
    line = t.line;
    panel = t.panel;
    soft = t.soft;
    faint = mix(muted, line, .36f);
    handle = mix(line, muted, .32f);
    red = t.dark ? rgb(0xff8590) : rgb(0xcb3546);
    violet = t.dark ? rgb(0xc29aff) : rgb(0x855cbe);
    gold = t.dark ? rgb(0xffca68) : rgb(0xd2901c);
    onAccent = t.dark && !t.whiteAccentText ? rgb(0x101b23) : IM_COL32_WHITE;
    darkBlue = mix(blue, ink, .18f);
    selectedBg = mix(surface, blue, t.dark ? .21f : .115f);
    dangerBg = mix(surface, red, t.dark ? .19f : .09f);
    lane = mix(soft, line, .55f);
    meterLeft = mix(surface, blue, t.dark ? .31f : .07f);
    meterRight = mix(surface, blue, t.dark ? .10f : .22f);
    auto &style = GetStyle();
    style.WindowBorderSize = 0;
    style.WindowPadding = {14, 12};
    style.FramePadding = {9, (smallH - fontPixels(16)) / 2};
    style.ItemSpacing = {8, 6};
    style.ItemInnerSpacing = {6, 4};
    style.FontSizeBase = fontPixels(16);
    style.FrameRounding = 5;
    style.PopupRounding = 10;
    style.PopupBorderSize = 1;
    style.ScrollbarSize = 10;
    style.ScrollbarRounding = 6;
    style.GrabMinSize = 24;
    style.GrabRounding = 4;
    style.FrameBorderSize = 1;
    auto color = [&](ImGuiCol i, ImU32 c) { style.Colors[i] = ColorConvertU32ToFloat4(c); };
    color(ImGuiCol_WindowBg, surface);
    color(ImGuiCol_PopupBg, surface);
    color(ImGuiCol_ModalWindowDimBg, t.dark ? IM_COL32(3, 7, 14, 125) : IM_COL32(13, 23, 45, 76));
    color(ImGuiCol_Text, ink);
    color(ImGuiCol_TextDisabled, muted);
    color(ImGuiCol_Border, line);
    color(ImGuiCol_Separator, line);
    color(ImGuiCol_FrameBg, panel);
    color(ImGuiCol_FrameBgHovered, soft);
    color(ImGuiCol_FrameBgActive, selectedBg);
    color(ImGuiCol_Button, soft);
    color(ImGuiCol_ButtonHovered, selectedBg);
    color(ImGuiCol_ButtonActive, line);
    color(ImGuiCol_CheckMark, blue);
    color(ImGuiCol_Header, selectedBg);
    color(ImGuiCol_HeaderHovered, soft);
    color(ImGuiCol_HeaderActive, selectedBg);
    color(ImGuiCol_ScrollbarBg, panel);
    color(ImGuiCol_ScrollbarGrab, handle);
    color(ImGuiCol_ScrollbarGrabHovered, faint);
    color(ImGuiCol_ScrollbarGrabActive, muted);
    color(ImGuiCol_TextSelectedBg, alpha(blue, 68));
    color(ImGuiCol_NavCursor, blue);
}
inline float widthOf(const string &s, float size, bool bold = false) {
    return face(bold)->CalcTextSizeA(fontPixels(size), FLT_MAX, 0, s.c_str()).x;
}
inline void label(float x, float y, const string &s, float size = 16, ImU32 c = ink, bool bold = false,
                  float maxw = 0) {
    auto d = GetWindowDrawList();
    const float pixels = fontPixels(size);
    y -= std::ceil(pixels / 2) - std::ceil(size / 2);
    if (maxw > 0 && widthOf(s, size, bold) > maxw) {
        float limit = maxw - widthOf("...", size, bold);
        const char *end = nullptr;
        auto w = face(bold)->CalcTextSizeA(pixels, std::max(1.f, limit), 0, s.c_str(), nullptr, &end).x;
        d->AddText(face(bold), pixels, {x, y}, c, s.c_str(), end);
        d->AddText(face(bold), pixels, {x + w, y}, c, "...");
    } else
        d->AddText(face(bold), pixels, {x, y}, c, s.c_str());
}
inline void rightLabel(float x, float y, const string &s, float size = 16, ImU32 c = ink, bool bold = false) {
    label(x - widthOf(s, size, bold), y, s, size, c, bold);
}
inline void box(float x, float y, float w, float h, ImU32 c, float radius = 0, ImU32 border = 0) {
    auto d = GetWindowDrawList();
    d->AddRectFilled({x, y}, {x + w, y + h}, c, radius);
    if (border)
        d->AddRect({x, y}, {x + w, y + h}, border, radius);
}
inline void stroke(float x, float y, float xx, float yy, ImU32 c = line, float thickness = 1) {
    GetWindowDrawList()->AddLine({x, y}, {xx, yy}, c, thickness);
}
inline void card(float x, float right, float y, float h) {
    box(x,y,right-x,h,menuAlpha == 255 ? panel : alpha(panel,menuAlpha/2),9,line);
}
inline void divider(float x, float right, float y) {
    stroke(x+13,std::floor(y),right-13,std::floor(y));
}
enum Icon {
    None,
    Rec,
    Play,
    Stop,
    Folder,
    Star,
    Search,
    Close,
    Plus,
    Down,
    More,
    Expand,
    Collapse,
    List,
    Reset,
    Rescan,
    Check,
    Wave,
    Back,
    Pen,
    Pause,
    Settings,
    Eye,
    Film,
    Keyboard,
    StepLeft,
    StepRight,
    Minus,
    Bounds,
    ArcPath,
    BookmarkAdd,
    ChevronRight
};
inline void icon(Icon kind, float x, float y, ImU32 c, bool filled = false) {
    auto d = GetWindowDrawList();
    x = std::floor(x);
    y = std::floor(y);
    auto seg = [&](float a, float b, float e, float f) { stroke(x + a, y + b, x + e, y + f, c, 1.5f); };
    switch (kind) {
    case BookmarkAdd:
        seg(-6,-7,4,-7);
        seg(-6,-7,-6,7);
        seg(-6,7,-1,3);
        seg(-1,3,4,7);
        seg(4,7,4,3);
        seg(4,-7,4,-6);
        seg(1,-2,7,-2);
        seg(4,-5,4,1);
        break;
    case Bounds:
        d->AddRect({x-6,y-6},{x+6,y+6},c,1.f,1.5f);
        for (int i : {-1,1}) for (int j : {-1,1})
            box(x+i*6-1.5f, y+j*6-1.5f, 3, 3, c, .5f);
        break;
    case ArcPath:
        d->AddBezierQuadratic({x-7,y+5}, {x,y-14}, {x+7,y+5}, c, 1.6f, 20);
        for (int side : {-1,1})
            d->AddCircleFilled({x+side*7,y+5}, 2, c, 16);
        break;
    case Eye: {
        d->PathLineTo({x-8,y});
        d->PathBezierCubicCurveTo({x-4,y-7},{x+4,y-7},{x+8,y}, 12);
        d->PathBezierCubicCurveTo({x+4,y+7},{x-4,y+7},{x-8,y}, 12);
        d->PathStroke(c, 1.5f);
        d->AddCircleFilled({x,y}, 2.4f, c, 16);
        break;
    }
    case Film:
        d->AddRect({x-7,y-6},{x+7,y+6},c,2.f,1.4f);
        for (int side : {-1,1}) {
            seg(4*side,-6,4*side,6);
            for (int k : {-2,2}) seg(4*side,float(k),7*side,float(k));
        }
        seg(-4,0,4,0);
        break;
    case Keyboard:
        d->AddRect({x-8,y-5.5f},{x+8,y+5.5f},c,2.f,1.4f);
        for (int i = -2; i <= 2; ++i)
            for (int j : {-2,0}) d->AddCircleFilled({x+i*2.7f,y+j},.8f,c,8);
        seg(-3,3,3,3);
        break;
    case Settings:
        d->AddCircle({x,y}, 5.6f, c, 24, 1.6f);
        d->AddCircle({x,y}, 2.f, c, 16, 1.5f);
        for (int i = 0; i < 8; ++i) {
            float angle = i * .785398f, dx = cosf(angle), dy = sinf(angle);
            stroke(x + dx * 5, y + dy * 5, x + dx * 7.6f, y + dy * 7.6f, c, 2.f);
        }
        break;
    case StepLeft:
    case StepRight: {
        float side = kind == StepRight ? 1.f : -1.f;
        seg(-6 * side, 0, 6 * side, 0);
        seg(side, -5, 6 * side, 0);
        seg(side, 5, 6 * side, 0);
        break;
    }
    case Rec:
        d->AddCircleFilled({x, y}, 5.5f, c);
        break;
    case Play:
        d->AddTriangleFilled({x - 4, y - 6}, {x - 4, y + 6}, {x + 6, y}, c);
        break;
    case Stop:
        box(x - 5, y - 5, 10, 10, c, 2);
        break;
    case Pause:
        box(x - 4, y - 6, 3, 12, c, 1);
        box(x + 1, y - 6, 3, 12, c, 1);
        break;
    case Folder: {
        ImVec2 points[] = {{x - 7, y + 5}, {x - 7, y - 5}, {x - 2, y - 5},
                           {x, y - 3},     {x + 7, y - 3}, {x + 7, y + 5}};
        d->AddPolyline(points, 6, c, 1.4f, ImDrawFlags_Closed);
        seg(-6, -1, 6, -1);
        break;
    }
    case Star: {
        ImVec2 p[10];
        for (int i = 0; i < 10; i++) {
            float a = i * .62831853f, r = i % 2 ? 3.5f : 7.3f;
            p[i] = {x + std::sin(a) * r, y - std::cos(a) * r};
        }
        if (filled)
            d->AddConcavePolyFilled(p, 10, c);
        d->AddPolyline(p, 10, c, 1.25f, ImDrawFlags_Closed);
        break;
    }
    case Search:
        d->AddCircle({x - 1.5f, y - 1.5f}, 5, c, 0, 1.5f);
        seg(2, 2, 6, 6);
        break;
    case Close:
        seg(-4, -4, 4, 4);
        seg(-4, 4, 4, -4);
        break;
    case Plus:
        seg(0, -5, 0, 5);
        [[fallthrough]];
    case Minus:
        seg(-5, 0, 5, 0);
        break;
    case Down:
        seg(-4, -2, 0, 2);
        seg(0, 2, 4, -2);
        break;
    case Back:
        seg(2, -5, -3, 0);
        seg(-3, 0, 2, 5);
        break;
    case ChevronRight:
        seg(-2, -5, 3, 0);
        seg(3, 0, -2, 5);
        break;
    case Check:
        seg(-5, 0, -1, 4);
        seg(-1, 4, 6, -4);
        break;
    case More:
        for (int i = -1; i <= 1; i++)
            d->AddCircleFilled({x + i * 5, y}, 1.45f, c);
        break;
    case Expand:
    case Collapse:
        for (int i : {-1, 1}) {
            for (int j : {-1, 1}) {
                float a = kind == Expand ? 6.f : 2.f;
                seg(i * a, j * a, i * (8 - a), j * a);
                seg(i * a, j * a, i * a, j * (8 - a));
            }
        }
        break;
    case List:
        for (int i : {-4, 0, 4}) {
            seg(-6, i, -5, i);
            seg(-2, i, 6, i);
        }
        break;
    case Reset:
        d->PathArcTo({x, y}, 6, -2.8f, 2.4f, 22);
        d->PathStroke(c, 1.5f);
        seg(-6, -6, -6, -1);
        seg(-6, -1, -1, -1);
        break;
    case Rescan:
        for (int side : {-1, 1}) {
            float angle = side == 1 ? 0.f : std::numbers::pi_v<float>;
            d->PathArcTo({x, y}, 6.f, angle - 2.8f, angle - .16f, 16);
            d->PathStroke(c, 1.5f);
            seg(6 * side, -5 * side, 6 * side, -side);
            seg(6 * side, -side, 2 * side, -side);
        }
        break;
    case Wave:
        for (int i = -2; i <= 2; ++i) {
            int v = i == 0 ? 6 : i == -1 ? 4 : i == 1 ? 3 : 1;
            seg(i * 3, -v, i * 3, v);
        }
        break;
    case Pen:
        seg(-6, 5, -4, 1);
        seg(-4, 1, 3, -6);
        seg(3, -6, 6, -3);
        seg(6, -3, -1, 4);
        seg(-1, 4, -6, 5);
        break;
    default:
        break;
    }
}
void tooltip(const string& text);
inline void hint(const char *s) {
    if (IsItemHovered(ImGuiHoveredFlags_DelayShort | ImGuiHoveredFlags_AllowWhenDisabled))
        tooltip(s);
}
inline ImVec2 besideCursor(ImVec2 mouse, ImVec2 size, ImVec2 screen) {
    constexpr float offset = 19, margin = 6;
    float x = mouse.x + offset;
    if (x + size.x > screen.x - margin) x = mouse.x - offset - size.x;
    return {std::clamp(x, margin, std::max(margin, screen.x - size.x - margin)),
            std::clamp(mouse.y - size.y / 2, margin, std::max(margin, screen.y - size.y - margin))};
}
void drawTooltip(bool enabled, bool below, int opacity, bool selecting = false, bool snapping = false);
inline bool hit(const char *id, float x, float y, float w, float h) {
    SetCursorScreenPos({x, y});
    bool pressed = InvisibleButton(id, {w, h});
    if (IsItemHovered())
        SetMouseCursor(ImGuiMouseCursor_Hand);
    return pressed;
}
template<class T>
inline bool valueSlider(const char* id, float x, float cy, float w, T& value, float lo, float hi,
                        int decimals, const char* suffix, float h = smallH, bool quarters = false) {
    auto state = GetStateStorage();
    const float top = cy-h/2;
    PushID(id);
    const auto typing = GetID("typing"), initial = GetID("initial"), edit = GetID("edit");
    PopID();
    auto assign = [&](float n, bool typed = false) {
        if (!std::isfinite(n)) return;
        float precision = decimals == 2 ? 100.f : decimals ? 10.f : 1.f;
        if (typed && quarters) value = T(std::max(lo,n));
        else value = T(std::round(std::clamp(n,lo,hi)*precision)/precision);
    };
    bool start = false;
    if (!state->GetBool(typing)) {
        hit(id,x,top,w,h);
        const bool active = IsItemActive(), hover = IsItemHovered();
        if (active || hover) SetMouseCursor(ImGuiMouseCursor_ResizeEW);
        if (active && IsMouseDoubleClicked(0)) {
            start = true;
            value = T(state->GetFloat(initial,float(value)));
            state->SetFloat(edit,float(value));
            state->SetBool(typing,true);
        } else {
            if (IsItemActivated()) state->SetFloat(initial,float(value));
            if (active) {
                float n = lo+(hi-lo)*std::clamp((GetIO().MousePos.x-x-2)/(w-4),0.f,1.f);
                if (quarters && GetIO().KeyCtrl) n = std::round(n*4)/4;
                assign(n);
            }
            if (quarters && hover && !active && GetIO().KeyCtrl && GetIO().MouseWheel != 0)
                assign(std::round(float(value)*4 + GetIO().MouseWheel)/4);
            const float edge = x+w*std::clamp((float(value)-lo)/(hi-lo),0.f,1.f);
            auto* d = GetWindowDrawList();
            box(x,top,w,h,meterRight,5);
            d->PushClipRect({x,top},{edge,top+h},true);
            box(x,top,w,h,meterLeft,5);
            d->PopClipRect();
            d->AddRect({x,top},{x+w,top+h},active ? blue : mix(line,blue,hover ? .65f : .32f),5);
            char text[64];
            if (quarters && (value >= 10000 || (value>0 && value<.01f)))
                snprintf(text,sizeof text,"%.4g%s",double(value),suffix);
            else snprintf(text,sizeof text,"%.*f%s",decimals,double(value),suffix);
            float tw = widthOf(text,16,true), tx = x+std::floor((w-tw)/2);
            float marker = std::clamp(edge,x+2,x+w-2);
            if (marker >= tx-3 && marker <= tx+tw+3) {
                stroke(marker,top+2,marker,top+6,blue,2);
                stroke(marker,top+h-6,marker,top+h-2,blue,2);
            } else stroke(marker,top+4,marker,top+h-4,blue,2);
            label(tx,cy-8,text,16,quarters && value == 0 ? red : darkBlue,true);
            return IsItemDeactivated();
        }
    }
    PushID(id);
    SetCursorScreenPos({x,top});
    SetNextItemWidth(w);
    if (start) SetKeyboardFocusHere();
    PushStyleVar(ImGuiStyleVar_FramePadding,{8,(h-GetFontSize())/2});
    float edited = state->GetFloat(edit);
    bool enter = InputFloat("##number",&edited,0,0,decimals == 2 ? "%.2f" : decimals ? "%.1f" : "%.0f",
                            ImGuiInputTextFlags_AutoSelectAll | ImGuiInputTextFlags_EnterReturnsTrue);
    state->SetFloat(edit,edited);
    PopStyleVar();
    PopID();
    const bool done = enter || (!start && !IsItemActive());
    if (done) {
        state->SetBool(typing,false);
        if (!IsKeyPressed(ImGuiKey_Escape)) assign(edited,true);
    }
    return done;
}
inline bool percentSlider(const char* id, float x, float cy, float w, int& value, int lo, int hi) {
    return valueSlider(id,x,cy,w,value,float(lo),float(hi),0,"%");
}
inline void switchTrack(float right, float cy, bool on, bool enabled = true) {
    const float x = right - switchW;
    const bool darkTrack = themes[currentTheme].whiteAccentText;
    const auto track = on ? blue : darkTrack ? (IsItemHovered() ? line : rgb(0x0b0d13)) :
                       IsItemHovered() ? faint : handle;
    box(x, cy - 9, switchW, 18, enabled ? track : mix(track, surface, .48f), 9);
    GetWindowDrawList()->AddCircleFilled({x + (on ? switchW - 9 : 9), cy}, 7,
                                         on ? onAccent : darkTrack ? rgb(0x8491a1) : IM_COL32_WHITE, 24);
}
inline bool toggle(const char *id, float right, float cy, const char *text, bool on, bool enabled = true) {
    const float w = widthOf(text, 15, true) + switchW + gap;
    BeginDisabled(!enabled);
    bool pressed = hit(id, right - w, cy - 13, w, 26);
    rightLabel(right - switchW - gap, cy - 8, text, 15, enabled ? muted : faint, true);
    switchTrack(right, cy, on != pressed, enabled);
    EndDisabled();
    return pressed;
}
inline bool optionSwitch(const char* id, const char* text, float x, float right, float cy,
                         bool on, bool enabled = true, float size = 16) {
    BeginDisabled(!enabled);
    bool pressed = hit(id, x, cy - controlH / 2, right - x, controlH);
    label(x, cy - std::ceil(size / 2), text, size, enabled ? ink : faint, true, right - x - switchW - gap);
    switchTrack(right, cy, on != pressed, enabled);
    EndDisabled();
    return pressed;
}
inline bool button(const char *id, float x, float y, float w, float h, const string &text, Icon glyph = None,
                   ImU32 bg = soft, ImU32 fg = ink, bool arrow = false, bool enabled = true,
                   float size = 15) {
    BeginDisabled(!enabled);
    bool pressed = hit(id, x, y, w, h);
    auto color = enabled ? fg : faint;
    float cy = y + std::floor(h / 2);
    box(x, y, w, h, enabled ? bg : soft, radius, bg == surface ? line : 0);
    if (IsItemHovered())
        box(x, y, w, h, alpha(ink, IsItemActive() ? 35 : 16), radius);
    const float reserved = (glyph != None && !text.empty() ? 22.f : 0.f) + (arrow ? 18.f : 0.f);
    const float room = std::max(1.f, w - reserved - 12);
    float tx = x + std::floor((w - std::min(room, widthOf(text, size, true)) - reserved) / 2);
    if (glyph != None) {
        icon(glyph, text.empty() ? x + w / 2 : tx + 8, cy, color, glyph == Star && bg == selectedBg);
        tx += 22;
    }
    if (!text.empty())
        label(tx, cy - std::ceil(size / 2), text, size, color, true, room);
    if (arrow)
        icon(Down, x + w - 14, cy, color);
    EndDisabled();
    return pressed;
}
inline void smoothScroll(float row, bool reset = false) {
    auto state = GetStateStorage();
    auto targetId = GetID("##wheelTarget"), lastId = GetID("##lastScroll");
    const float y = GetScrollY(), maxY = GetScrollMaxY();
    float target = std::clamp(state->GetFloat(targetId,y),0.f,maxY);
    if (reset || std::abs(y-state->GetFloat(lastId,y))>1.5f || IsMouseDown(0)) target=y;
    const auto& io = GetIO();
    if (IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) && !IsMouseDown(0) && io.MouseWheel)
        target = std::clamp(target-io.MouseWheel*row*3.f,0.f,maxY);
    float next = std::lerp(y,target,1.f-std::exp(-std::min(io.DeltaTime,.1f)*22.f));
    if (std::abs(next-target)<1) next=target;
    else if (std::abs(next-y)<1) next=y+std::copysign(1.f,target-y);
    if (target!=y) SetScrollY(std::round(next));
    state->SetFloat(lastId,next);
    state->SetFloat(targetId,target);
}

inline void popupStyle() {
    PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12, 12));
    PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(6, 7));
}
inline bool closeDistantPanels = true;
void endFlyout(bool allow = true);
inline void popupBackdrop(float height) {
    if (!IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup))
        return;
    auto pos = GetWindowPos();
    const ImVec2 size{GetWindowWidth(),height};
    SetCursorScreenPos(pos);
    if (BeginChild("##popupBackdrop", size, 0, ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoBackground |
                                                ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings))
        box(pos.x, pos.y, size.x, size.y, GetColorU32(ImGuiCol_ModalWindowDimBg));
    EndChild();
}
inline void shadow(float pointer = 0) {
    auto d = GetWindowDrawList();
    auto a = GetWindowPos();
    auto b = GetWindowSize();
    d->PushClipRectFullScreen();
    for (int i = 12; i > 0; --i)
        d->AddRect({a.x - i, a.y + 3 - i}, {a.x + b.x + i, a.y + b.y + 3 + i},
                   IM_COL32(17, 35, 69, 2 + (12 - i) * 2), 10 + i);
    if (pointer && a.y > 12) {
        d->AddTriangleFilled({pointer - 8, a.y + 2}, {pointer, a.y - 7}, {pointer + 8, a.y + 2}, surface);
        stroke(pointer - 8, a.y, pointer, a.y - 8);
        stroke(pointer, a.y - 8, pointer + 8, a.y);
    }
    d->PopClipRect();
}
}
