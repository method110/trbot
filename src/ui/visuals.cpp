#include "recorder.hpp"

namespace trbot::ui {
void Recorder::visualFeature(VisualPanel target, const char* id, const char* name, Icon glyph,
                   float x, float y, float w, float height, bool& enabled) {
    const float cy = y + height / 2, end = x + w, arrow = end - 32;
    const float toggleLeft = arrow - switchW - 20;
    bool select = hit(id, x, y, toggleLeft - x, height);
    bool hovered = IsItemHovered();
    PushID(id);
    select |= hit("details", arrow, y, end - arrow, height);
    hovered |= IsItemHovered();
    PopID();
    if (select) visualPanel = target;
    const bool current = visualPanel == target;
    const auto color = current || hovered ? blue : muted;
    box(x, y, w, height, current ? selectedBg : hovered ? soft : panel, 8,
        current ? mix(blue, line, .27f) : hovered ? handle : line);
    icon(glyph, x + 20, cy, color);
    label(x + 38, cy - 8, name, 16, current ? blue : ink, true, toggleLeft - x - 38);
    stroke(arrow, cy - 10, arrow, cy + 10, current ? mix(blue, line, .6f) : line);
    icon(ChevronRight, end - 16, cy, color);
    const char* toggle = target == VisualPanel::Hitboxes ? "hitboxes" : "trajectory";
    if (hit(toggle, toggleLeft, y, arrow - toggleLeft, height)) enabled = !enabled;
    switchTrack(arrow - 10, cy, enabled);
}

void Recorder::visualsPage() {
    constexpr float gutter = 16, pad = 14;
    const float margin = width < 960 ? 14.f : inset;
    const float left = navW + margin;
    const float col = std::min(300.f, std::floor((width - navW - 4*margin - gutter) / 3));
    const float divider = left + col + margin, x = divider + margin, second = x + col + gutter;
    const float pitch = bottom < 500 ? 47.f : 56.f;
    const float top = titleH + 102, lower = top + pitch*2 + 44;
    label(left, titleH + 18, "Visuals", 22, ink, true);
    stroke(divider, titleH, divider, bottom);
    stroke(navW, titleH + 59, width, titleH + 59);
    label(left, top - 23, "OVERLAYS", 14, muted, true);
    visualFeature(VisualPanel::Hitboxes, "hitboxSettings", "Show hitboxes", Bounds,
                  left, top, col, pitch, hitboxes.enabled);
    visualFeature(VisualPanel::Trajectory, "trajectorySettings", "Show trajectory", ArcPath,
                  left, top + pitch + gap, col, pitch, trajectory.enabled);

    auto group = [&](const char* title, float l, float y, float w, int count) {
        label(l, y - 23, title, 14, muted, true);
        box(l, y, w, count*pitch, panel, 8, line);
    };
    auto pair = [&](float l, float y) {
        stroke(l+pad, y+pitch, l+col-pad, y+pitch);
    };
    if (visualPanel == VisualPanel::Trajectory) {
        label(x, titleH + 18, "Trajectory", 22, ink, true);
        auto& t = trajectory;
        group("PATHS", x, top, col, 2);
        group("DISPLAY", second, top, col, 2);
        pair(x,top);
        pair(second,top);
        auto path = [&](const char* id, const char* name, float cy, unsigned color, bool& on, bool& other) {
            stroke(x+pad,cy,x+pad+16,cy,rgb(color),3.f);
            if (optionSwitch(id,name,x+pad+24,x+col-pad,cy,on,t.enabled)) {
                on = !on;
                if (!on) other = true;
            }
        };
        path("trajectoryHold","Hold",top+pitch*.5f,t.holdColor,t.hold,t.release);
        path("trajectoryRelease","Release",top+pitch*1.5f,t.releaseColor,t.release,t.hold);
        const float l = second+pad, slider = l+86, w = second+col-pad-slider;
        BeginDisabled(!t.enabled);
        label(l,top+pitch*.5f-8,"Lookahead",15,ink,true);
        valueSlider("trajectoryTime",slider,top+pitch*.5f,w,t.seconds,t.minSeconds,t.maxSeconds,2," s");
        label(l,top+pitch*1.5f-8,"Line width",15,ink,true);
        valueSlider("trajectoryWidth",slider,top+pitch*1.5f,w,t.lineWidth,t.minWidth,t.maxWidth,1," px");
        EndDisabled();
        return;
    }

    label(x, titleH + 18, "Hitboxes", 22, ink, true);
    group("GENERAL", x, top, col, 2);
    group("PLAYER", second, top, col, 2);
    group("TRAIL & LINES", x, lower, col*2 + gutter, 3);
    stroke(second - gutter/2, lower + 12, second - gutter/2, lower + 2*pitch - 12);
    auto& h = hitboxes;
    auto option = [&](const char* id, const char* text, float l, float y, bool& on, bool active = true) {
        if (optionSwitch(id, text, l+pad, l+col-pad, y+pitch/2, on, h.enabled && active))
            on = !on;
    };
    pair(x, top);
    option("triggers", "Show triggers", x, top, h.triggers);
    option("deathBoxes", "Only on death", x, top + pitch, h.onDeath);
    pair(second, top);
    option("playerBoxes", "Player hitboxes", second, top, h.player);
    option("rotateBoxes", "Rotate with player", second, top + pitch, h.rotated, h.player || h.trail);
    pair(x, lower);
    option("boxTrail", "Hitbox trail", x, lower, h.trail);
    option("trailInEditor", "Trail in editor", x, lower + pitch, h.inEditor, h.trail);
    hint("Keep the last run's hitbox trail in the level editor.");
    const float l = second+pad, w = col-2*pad;
    BeginDisabled(!h.enabled || !h.trail);
    const auto cy = [&](int row){return lower+pitch*(row+.5f);};
    label(l,cy(0)-8,"Sample",15,ink,true);
    const float half = std::min(69.f,(w-66)/2);
    if (button("trailFps",l+w-2*half-5,cy(0)-14,half,smallH,"FPS",None,h.physics ? surface : selectedBg,
               h.physics ? muted : blue)) h.physics=false;
    hint("One box per displayed frame.");
    if (button("trailTps",l+w-half,cy(0)-14,half,smallH,"TPS",None,h.physics ? selectedBg : surface,
               h.physics ? blue : muted)) h.physics=true;
    hint("One box per physics step, including steps between displayed frames.");
    pair(second,lower);
    label(l,cy(1)-8,"Trail length",15,ink,true);
    SetCursorScreenPos({l+w-88,cy(1)-14});
    SetNextItemWidth(88);
    PushStyleColor(ImGuiCol_FrameBg,surface);
    if (InputInt("##trailLength",&h.length,0,0,ImGuiInputTextFlags_AutoSelectAll))
        h.length = std::clamp(h.length,1,HitboxOptions::maxLength);
    PopStyleColor();
    hint(h.physics ? "1–240 physics ticks" : "1–240 displayed frames");
    EndDisabled();
    stroke(x+pad,lower+2*pitch,second+col-pad,lower+2*pitch);
    BeginDisabled(!h.enabled);
    label(x+pad,cy(2)-8,"Line width",15,ink,true);
    valueSlider("lineWidth",x+pad+100,cy(2),2*col+gutter-2*pad-100,h.lineWidth,HitboxOptions::minWidth,HitboxOptions::maxWidth,1," px");
    hint("Screen pixels for every hitbox, independent of zoom.");
    EndDisabled();
}
}
