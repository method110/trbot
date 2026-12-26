#include "recorder.hpp"

namespace trbot::ui {
void Recorder::assignKey(int key) {
    if (binding < 0 || binding >= FrameKeys::Count) return;
    bindError.clear();
    if (key == VK_ESCAPE) { binding = -1; return; }
    if (key == VK_DELETE || key == VK_BACK) key = 0;
    if (!FrameKeys::allowed(key, binding)) {
        if (binding == FrameKeys::Menu && !key) bindError = "The menu needs a key.";
        else if (key == VK_RMENU) bindError = "Right Alt is reserved for the menu.";
        else bindError = "Choose another key. F9 and F10 are reserved.";
        return;
    }
    int owner = frameKeys.find(key);
    if (owner >= 0 && owner != binding) {
        bindError = FrameKeys::name(key) + " is already assigned to " + FrameKeys::labels[owner] + ".";
        return;
    }
    frameKeys.codes[binding] = key;
    binding = -1;
    persist();
}

void Recorder::keybindsPage() {
    pageHeading("Keybinds");
    const float right = width-inset;
    if (button("resetKeys", right - 132, titleH + 14, 132, controlH, "Reset keys", Reset, soft, ink)) {
        frameKeys = {};
        binding = -1;
        stepKey = 0;
        bindError.clear();
        persist();
    }
    const bool prev = frameKeys.find(VK_LEFT) < 0, next = frameKeys.find(VK_RIGHT) < 0;
    int count = 6+int(prev || next);
    const float pitch = bottom < 500 ? 42.f : 54.f;
    const float start = titleH+60, room = bottom-start, required = std::max(56+count*pitch,126+5*pitch);
    SetCursorScreenPos({navW,start});
    SetNextWindowContentSize({0,required});
    BeginChild("keyBlocks",{width-navW,room},0,ImGuiWindowFlags_NoScrollWithMouse);
    smoothScroll(32);
    const float top = GetCursorScreenPos().y+15;
    const float edge = right-(required>room ? GetStyle().ScrollbarSize : 0);
    const float mid = std::floor((navW+edge+inset)/2);
    const float x = navW+inset+13, end = mid-23, left = mid+23, r = edge-13;
    const float body = top+28, first = body+pitch/2;
    label(x-13,top,"Frame Advance",18,ink,true);
    rightLabel(end+13,top+2,frameAdvance ? "Enabled" : "Disabled",15,frameAdvance ? teal : muted,true);
    label(left-13,top,"Shortcuts",18,ink,true);
    auto block = [&](float a, float b, float y, int rows) {
        card(a-13,b+13,y,pitch*rows);
        for (int i=1; i<rows; ++i) divider(a-13,b+13,y+i*pitch);
    };
    block(x,end,body,3);
    block(left,r,body,count);
    for (int i = 0; i < FrameKeys::Count; ++i) {
        const bool menu = i == FrameKeys::Menu;
        const float cy = menu ? first : first + i * pitch;
        const float stop = menu ? r : end;
        bool active = binding == i;
        label(menu ? left : x, cy - 8, i ? FrameKeys::labels[i] : "Toggle mode", 16, ink, true);
        if (button(FrameKeys::labels[i], stop - 124, cy - controlH/2, 124, controlH,
                   active ? "Press a key..." : FrameKeys::name(frameKeys.codes[i]),
                   None, active ? selectedBg : surface, active ? blue : ink)) {
            binding = active ? -1 : i;
            stepKey = 0;
            bindError.clear();
        }
    }
    if (binding >= 0)
        label(x-13,body+3*pitch+8,bindError.empty() ?
              (binding == FrameKeys::Menu ? "Esc cancels" : "Esc cancels · Backspace clears") : bindError,
              14, bindError.empty() ? muted : red, false, end-x+26);

    auto shortcut = [&](float l, float r, float cy, const char* text, const char* keys) {
        const float kw = std::max(44.f, widthOf(keys, 15, true) + 22);
        label(l, cy - 8, text, 16, ink, true, r - l - kw - gap);
        box(r - kw, cy - 13, kw, 26, panel, radius, line);
        label(r - (kw + widthOf(keys,15,true))/2, cy - 8, keys, 15, muted, true);
    };
    const float gameY = body+3*pitch+42;
    label(x-13,gameY,"Game defaults",18,ink,true);
    block(x,end,gameY+28,2);
    shortcut(x,end,gameY+28+pitch/2,"Player 1 jump","Space");
    shortcut(x,end,gameY+28+pitch*1.5f,"Player 2 jump","Up");
    shortcut(left, r, first + pitch, "Stop or save", "F9");
    shortcut(left, r, first + 2*pitch, "Diagnostics", "F10");
    shortcut(left, r, first + 3*pitch, "Open macro", "Ctrl + O");
    shortcut(left, r, first + 4*pitch, "Speed step 0.25×", "Ctrl + drag / wheel");
    shortcut(left, r, first + 5*pitch, "Pan timeline", "Shift + wheel");
    if (prev || next)
        shortcut(left, r, first + 6*pitch, prev && next ? "Step in Record" : prev ? "Step back in Record" :
                 "Step forward in Record", prev && next ? "Left / Right" : prev ? "Left" : "Right");
    EndChild();
}
}
