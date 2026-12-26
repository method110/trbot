#include "recorder.hpp"

namespace trbot::ui {
bool Recorder::importSwitch(float right, float cy) {
    bool changed = toggle("replaceImports", right, cy, "Replace imports", replaceImports);
    if (changed) {
        replaceImports = !replaceImports;
        persist();
    }
    hint("Enable to update the original Silicate file when saving.\n"
         "Disable to create a TXT copy in TRBot.");
    return changed;
}

void Recorder::recordPanel() {
    const float margin = split-navW < 345 ? 16 : inset;
    const float l = navW+margin, r = split-margin, y = titleH+17;
    stroke(split, titleH, split, bottom);
    label(l, y, "Recording", 22, ink, true);
    importSwitch(r, y + 12);
    const bool rec = phase == Recording, playing = phase == Playing;
    const bool compact = bottom < 500;
    const float cardY = titleH+54, x = l+13, w = r-l-26;
    const float nameY = cardY+(compact ? 11 : 16);
    const float actionsY = nameY+24+controlH+(compact ? 10 : 14);
    const float buttonH = compact ? 36 : 41;
    const float statusTop = actionsY+buttonH+(compact ? 10 : 14);
    const float statusH = compact ? 34 : 43, statusY = statusTop+std::floor(statusH/2)-8;
    const float timingTop = statusTop+statusH+(compact ? 10 : 16);
    const float pitch = compact ? 42.f : 56.f;
    card(l,r,cardY,statusTop+statusH-cardY);
    divider(l,r,statusTop);
    label(x, nameY, "Macro name", 15, muted, true);
    auto original = row(loaded);
    const bool imported = original && original->imported();
    const bool replacing = original && replacesOriginal(*original);
    if (imported) {
        const bool txt = copyExtension(*original) == ".txt";
        string dest = replacing ? "Replace " + original->ext : !txt ? "New .slc" :
                      original->movement ? "TXT · jumps only" :
                      replaceImports && !original->canRewrite ? "Protected · TXT copy" : "TRBot · .txt copy";
        rightLabel(x + w, nameY, dest, 15, replacing ? red : blue, true);
    } else {
        bool canOverwrite = !rec && original && original->canOverwriteAt(rate) && original->name == name;
        if (toggle("overwrite", x + w, nameY + 8, "Overwrite", overwrite, canOverwrite))
            overwrite = !overwrite;
        if (phase == Idle && !canOverwrite)
            hint(original && !original->canOverwriteAt(rate) ? "This format requires saving a new file." :
                 original ? "Use the loaded macro's name to overwrite." : "Load a macro to overwrite.");
    }
    SetCursorPos({x, nameY + 24});
    SetNextItemWidth(w);
    PushStyleColor(ImGuiCol_FrameBg,surface);
    PushStyleVar(ImGuiStyleVar_FramePadding, {10, (controlH - GetFontSize()) / 2});
    if (InputTextWithHint("##name", "Name your recording", name, sizeof name,
                          phase == Idle ? 0 : ImGuiInputTextFlags_ReadOnly))
        overwrite = false;
    PopStyleVar();
    PopStyleColor();
    float half = (w - 10) / 2;
    if (rec) {
        if (button("cancel", x, actionsY, half, buttonH, "Cancel", Close, dangerBg, red, false, true, 17))
            cancel();
        const char *action = replacing ? "Overwrite" : imported && copyExtension(*original) == ".txt" ?
                             "Save TXT" : "Save";
        if (button("save", x + half + 10, actionsY, half, buttonH, action,
                   Check, replacing ? red : teal, replacing ? onAccent : mix(teal,rgb(0x000000),.80f), false, true, 17)) {
            bool replaceLive = replacing && liveChanges;
            if (save() && replaceLive) forgetDraft(loaded);
        }
    } else {
        button("record", x, actionsY, half, buttonH, "Record", Rec, playing ? dangerBg : red, playing ? red : onAccent, false, !recovering, 17);
        if (IsItemHovered())
            previewTracks = Both;
        if (IsItemActivated())
            begin(playing || frame() > 0 ? FromHere : Fresh);
        if (button("play", x + half + 10, actionsY, half, buttonH, playing ? "Stop" : "Play",
                   playing ? Stop : Play, playing ? (paused ? gold : red) : blue, playing && paused ? mix(gold,rgb(0x000000),.8f) : onAccent, false, !events.empty(), 17)) {
            if (playing)
                stop();
            else
                play();
        }
    }
    if (phase == Recording) {
        label(x, statusY, "Take length", 16, muted, true);
    } else {
        if (optionSwitch("allowClicks", "Allow clicks", x, x + 120, statusY + 8, allowClicks, !video.busy(), 15)) {
            allowClicks = !allowClicks;
            persist();
        }
        hint("Add your own clicks during playback without changing the macro.");
        rightLabel(x + w - 67, statusY, "Duration", 15, muted, true);
    }
    rightLabel(x + w, statusY, clockText(phase == Recording ? time : duration()), 16, ink, true);
    card(l,r,timingTop,3*pitch);
    for (int i=1;i<3;++i) divider(l,r,timingTop+i*pitch);
    timing(x,timingTop+(pitch-controlH)/2,w,pitch);
    if (GetTime() < until && compact) {
        label(l, bottom - 20, notice, 14, error ? red : darkBlue, true, r-l);
    } else if (GetTime() < until) {
        box(x, bottom - 43, w, 30, error ? dangerBg : selectedBg, 5);
        label(x + 9, bottom - 36, notice, 14, error ? red : darkBlue, true, w - 18);
    }
}

bool Recorder::settings(const char *id, const char *title, float right, float y, float popupHeight) {
    if (button(id, right - controlH, y, controlH, controlH, "", Settings, soft, muted))
        OpenPopup(title);
    hint(title);
    bool below = y + controlH + popupHeight + 16 <= screenBottom();
    SetNextWindowPos({right - 263, popupY(below ? y + controlH + 8 : y - popupHeight - 8, popupHeight)});
    SetNextWindowSize({263, popupHeight});
    if (!BeginPopup(title, ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar))
        return false;
    shadow(below ? right - controlH / 2 : 0);
    auto pos = GetWindowPos();
    label(pos.x + 14, pos.y + 13, title, 18, ink, true);
    if (button("close", pos.x + 225, pos.y + 10, 24, 24, "", Close, panel, muted))
        CloseCurrentPopup();
    stroke(pos.x + 14, pos.y + 43, pos.x + 249, pos.y + 43);
    SetCursorScreenPos({pos.x + 14, pos.y + 51});
    return true;
}

void Recorder::frameControls(float x, float y, float right) {
    if (optionSwitch("advance", "Frame Advance", x, right - 3*(controlH+gap), y + controlH/2,
                     frameAdvance, true, right - x < 272 ? 15 : 16))
        toggleFrameAdvance();
    int direction = 0;
    bool shortcuts = !GetIO().WantTextInput && !IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup);
    for (int side : {-1, 1}) {
        auto key = side < 0 ? ImGuiKey_LeftArrow : ImGuiKey_RightArrow;
        button(side < 0 ? "prev" : "next", right - (side < 0 ? 112 : 72), y, controlH, controlH,
               "", side < 0 ? StepLeft : StepRight, soft, blue, false, frameAdvance);
        bool mapped = frameKeys.find(side < 0 ? VK_LEFT : VK_RIGHT) >= 0;
        if (frameAdvance && (IsItemActive() || (shortcuts && !mapped && IsKeyDown(key))))
            direction = side;
    }
    if (direction && direction != stepDirection) {
        step(direction);
        nextStep = GetTime() + holdDelay / 1000.;
    } else if (direction && GetTime() >= nextStep) {
        int count = 1 + int(std::min(GetTime() - nextStep, .25) * stepTPS);
        step(count * direction);
        nextStep = std::max(GetTime(), nextStep + double(count) / stepTPS);
    }
    stepDirection = direction;
    if (settings("stepOptions", "Frame Advance", right, y, 184)) {
        auto pos = GetWindowPos();
        auto option = [&](int row, const char *name, int &value, int min, int max, const char *unit) {
            float py = pos.y + 53 + row * 40;
            label(pos.x + 14, py + 8, name, 15, ink, true);
            SetCursorScreenPos({pos.x + 114, py});
            SetNextItemWidth(76);
            if (InputInt((string("##") + name).c_str(), &value, 0, 0, ImGuiInputTextFlags_AutoSelectAll))
                value = std::clamp(value, min, max);
            label(pos.x + 199, py + 8, unit, 14, muted);
        };
        PushStyleVar(ImGuiStyleVar_FramePadding, {9, (controlH - GetFontSize()) / 2});
        option(0, "Hold delay", holdDelay, 0, 5000, "ms");
        option(1, "Step TPS", stepTPS, 1, 1000, "steps/s");
        option(2, "Saved states", savedStates, 1, 10000, "frames");
        PopStyleVar();
        endFlyout();
    }
}

void Recorder::timingSettings(float right, float yy) {
    if (!settings("timingOptions", "Timing settings", right, yy, 252)) return;
    const auto pos = GetWindowPos();
    const float x = pos.x + 14, end = pos.x + 249;
    auto& t = timingOptions;
    auto option = [&](const char* id, const char* text, float top, bool value, bool enabled = true) {
        return optionSwitch(id, text, x, end, pos.y + top + 8, value, enabled);
    };
    if (option("lockFPS", "Lock FPS", 57, t.lockFPS)) t.setLock(!t.lockFPS);
    hint("Apply the recorder FPS during a take or playback. Turns off Real Time.");
    stroke(x, pos.y + 87, end, pos.y + 87);
    label(x, pos.y + 99, "Real Time", 15, muted, true);
    if (option("realTime", "Enabled", 127, t.realTime)) t.setRealTime(!t.realTime);
    hint("Catch up during frame drops and combine visual updates in playback. Turns off Lock FPS.");
    if (option("trueRealTime", "True Real Time", 163, t.trueRealTime, t.realtime()))
        t.trueRealTime = !t.trueRealTime;
    hint("Spend longer catching up before drawing. This may make individual frames slower.");
    label(x, pos.y + 207, "Lowest FPS", 16, t.realtime() ? ink : faint, true);
    BeginDisabled(!t.realtime());
    SetCursorScreenPos({end - 102, pos.y + 199});
    SetNextItemWidth(102);
    PushStyleVar(ImGuiStyleVar_FramePadding, {9, (controlH - GetFontSize()) / 2});
    bool apply = InputTextWithHint("##lowestFPS", "Disabled", lowestDraft, sizeof lowestDraft,
        ImGuiInputTextFlags_CharsDecimal | ImGuiInputTextFlags_AutoSelectAll | ImGuiInputTextFlags_EnterReturnsTrue);
    if (apply || IsItemDeactivatedAfterEdit()) {
        char* tail = nullptr;
        auto n = std::strtol(lowestDraft, &tail, 10);
        if (!*tail && n >= 0 && n <= 10000) t.lowestFPS = int(n);
    }
    if (!IsItemActive()) {
        if (t.lowestFPS) snprintf(lowestDraft, sizeof lowestDraft, "%d", t.lowestFPS);
        else lowestDraft[0] = 0;
    }
    PopStyleVar();
    EndDisabled();
    hint("Limit catch-up to one frame at this FPS. Enter 0 or clear to disable.");
    endFlyout();
}

void Recorder::timing(float x, float y, float w, float pitch) {
    float right = x + w, left = x + 54, barWidth = right - 40 - left;
    label(x, y + 8, "Speed", 16, ink, true);
    valueSlider("speed",left,y+controlH/2,barWidth,speed,0.f,sliderSpeed,2,"x",controlH,true);
    hint("Drag up to 2× or double-click to type a higher speed.");

    if (settings("speedOptions", "Speed settings", right, y, 142)) {
        const auto pos = GetWindowPos();
        if (optionSwitch("syncAudio", "Sync audio with speed", pos.x+14, pos.x+249, pos.y+67, syncAudio))
            syncAudio = !syncAudio;
        if (optionSwitch("keepPitch", "Preserve pitch", pos.x+14, pos.x+249, pos.y+107, keepPitch, syncAudio))
            keepPitch = !keepPitch;
        endFlyout();
    }
    float yy = y + pitch;
    constexpr float fpsIndent = 36;
    const float fieldW = std::floor((barWidth - rowGap - fpsIndent) / 2);
    PushStyleColor(ImGuiCol_FrameBg,surface);
    PushStyleVar(ImGuiStyleVar_FramePadding, {6, (controlH - GetFontSize()) / 2});
    for (int i = 0; i < 2; ++i) {
        const float labelX = i ? left + fieldW + rowGap : x;
        const float fieldX = i ? labelX + fpsIndent : left;
        label(labelX, yy + 8, i ? "FPS" : "TPS", 16, ink, true);
        SetCursorScreenPos({fieldX, yy});
        SetNextItemWidth(i ? right - controlH - gap - fieldX : fieldW);
        if (i && !timingOptions.lockFPS) {
            char automatic[] = "Auto";
            BeginDisabled();
            InputText("##fps", automatic, sizeof automatic, ImGuiInputTextFlags_ReadOnly);
            EndDisabled();
            hint("The game controls FPS. Enable Lock FPS in Timing settings to set a target.");
            continue;
        }
        if (InputText(i ? "##fps" : "##tps", drafts[i], sizeof drafts[i],
                      ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll |
                          ImGuiInputTextFlags_CharsDecimal)) {
            char *tail = nullptr;
            long value = strtol(drafts[i], &tail, 10);
            if (*tail || value < (i ? 30 : 1) || value > (i ? 10000L : long(maxMacroRate)))
                message(i ? "FPS must be 30 to 10,000." : "TPS must be 1 to 1,000,000.", true);
            else if (i)
                fps = int(value);
            else
                changeRate(int(value));
        }
        if (!IsItemActive())
            snprintf(drafts[i], sizeof drafts[i], "%d", i ? fps : rate);
        hint(i ? "Render FPS" : "Ticks per second");
    }
    PopStyleVar();
    PopStyleColor();
    timingSettings(right, yy);
    frameControls(x, yy + pitch, right);
}
}
