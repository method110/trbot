#include "recorder.hpp"

namespace trbot::ui {
void Recorder::header() {
    const float cy = titleH / 2, win = width - 3 * windowButtonW;
    const float compactLeft = headerDragEnd(width);
    const float tpsLeft = compactLeft - 98, countLeft = tpsLeft - 110, statusLeft = countLeft - 124;
    box(0, 0, width, titleH, backdrop(soft));
    stroke(0, titleH - 1, width, titleH - 1);
    box(16, cy - 10, 20, 20, blue, 6);
    icon(Wave, 26, cy, onAccent);
    label(44, cy - 9, "TRBot", 17, ink, true);
    for (auto x : {navW, statusLeft, countLeft, tpsLeft, compactLeft, win})
        stroke(x, cy - 8, x, cy + 8, handle);
    const auto* macro = row(loaded);
    float x = navW + inset;
    if (macro) {
        const bool unsaved = liveChanges && hasUnsavedEdits(loaded);
        if (statusLeft - x >= 240 + (unsaved ? 72 : 0)) {
            label(x, cy - 8, "Loaded macro", 15, muted);
            x += widthOf("Loaded macro", 15) + gap;
        }
        const float available = statusLeft - x - 14 - (unsaved ? 72 : 0);
        const auto filename = macro->file();
        label(x, cy - 8, filename, 15, ink, true, available);
        if (unsaved) {
            const float left = x + std::min(available, widthOf(filename, 15, true)) + gap;
            box(left, cy - 10, 64, 20, selectedBg, 4);
            label(left + 7, cy - 7, "Unsaved", 14, blue, true);
        }
    } else label(x, cy - 8, "No macro loaded", 15, muted);

    const char* state = status();
    const auto color = paused || retryPending ? muted : phase == Recording ? red :
                       phase == Playing || frameAdvance || editorOpen() ? blue : muted;
    const float dotX = std::floor((statusLeft + countLeft - widthOf(state,15,true) - 6) / 2);
    GetWindowDrawList()->AddCircleFilled({dotX,cy}, 4, color, 20);
    label(dotX + 11, cy - 8, state, 15, color, true);
    auto metric = [&](float left, float right, const string& value, const char* unit) {
        const float unitW = widthOf(unit, 15);
        const float valueW = std::min(right - left - 21 - unitW, widthOf(value, 15, true));
        const float tx = std::floor((left + right - valueW - 5 - unitW) / 2);
        label(tx, cy - 8, value, 15, ink, true, valueW);
        label(tx + valueW + 5, cy - 8, unit, 15, muted);
    };
    metric(countLeft, tpsLeft, number(int(active().size())), active().size() == 1 ? "input" : "inputs");
    const auto* editing = editorOpen() ? row(editorId) : nullptr;
    metric(tpsLeft,compactLeft,std::to_string(editing ? editing->rate : rate),"TPS");
    if (toggle("compactMenu", win - 12, cy, "Compact", compactMenu && !maximize)) {
        compactMenu = maximize || !compactMenu;
        maximize = collapsed = false;
        persist();
    }
    for (int i = 0; i < 3; i++) {
        float left = win + i * windowButtonW;
        PushID(i);
        if (hit("win", left, 0, windowButtonW, titleH - 1)) {
            if (i == 2) closeRequested = true;
            else if (i == 0) collapsed = !collapsed;
            else { maximize = !maximize; collapsed = false; }
        }
        const auto bg = IsItemHovered() ? (i == 2 ? red : line) : soft;
        if (IsItemHovered()) box(left,0,windowButtonW,titleH-1,bg);
        float cx = left + std::floor(windowButtonW / 2);
        if (i == 0) icon(Minus, cx, cy, muted);
        if (i == 1) {
            if (maximize) box(cx - 3, cy - 6, 9, 9, bg, 1, muted);
            box(cx - 5, cy - (maximize ? 3 : 5), 10, 10, bg, 1, muted);
        }
        if (i == 2) icon(Close, cx, cy, IsItemHovered() ? onAccent : muted);
        PopID();
    }
}

void Recorder::nav() {
    box(0, titleH, navW, bottom-titleH, backdrop(panel));
    stroke(navW, titleH, navW, bottom);
    float y = titleH + 14;
    auto tab = [&](const char *name, Icon glyph, float top, bool current, bool enabled) {
        BeginDisabled(!enabled);
        bool clicked = hit(name, 9, top, navW - 18, 34);
        if (current || IsItemHovered())
            box(9, top, navW - 18, 34, current ? selectedBg : soft, 6);
        auto color = current ? blue : enabled ? muted : faint;
        icon(glyph, 26, top + 17, color);
        label(44, top + 9, name, 16, color, true);
        EndDisabled();
        return clicked;
    };
    if (tab("Record", Rec, y, page == Page::Recorder, true))
        showRecorder();
    if (tab("Edit", Pen, y + 40, editorOpen(), phase != Recording) && !editorOpen()) {
        bool resume = loaded == loadedOnEdit && row(editorId);
        openEditor(resume ? editorId : (loaded ? loaded : selected));
    }
    auto settingsTab = [&](const char* title, Icon glyph, int index, Page next) {
        if (tab(title, glyph, y + index * 40, page == next, true)) {
            showRecorder();
            page = next;
            if (next == Page::Render) video.rescan = true;
            stepDirection = 0;
            bindError.clear();
        }
    };
    settingsTab("Visuals", Eye, 2, Page::Visuals);
    settingsTab("Render", Film, 3, Page::Render);
    settingsTab("Keybinds", Keyboard, 4, Page::Keybinds);
    settingsTab("Tools", List, 5, Page::Tools);
    const float top = bottom - 51, edge = navW - 46;
    box(9, top, navW-18, 38, soft, 8, line);
    if (hit("theme", 9, top, edge-9, 38)) OpenPopup("themes");
    if (IsItemHovered() || IsPopupOpen("themes")) box(11, top+2, edge-13, 34, selectedBg, 6);
    auto d = GetWindowDrawList();
    d->AddCircleFilled({22, top+17}, 5, blue);
    d->AddCircleFilled({28, top+22}, 5, teal);
    label(37, top+11, "Theme", 14, ink, true);
    stroke(edge,top+8,edge,top+30,handle);
    if (hit("Settings", edge, top, 37, 38)) {
        showRecorder();
        page = Page::Settings;
        stepDirection = 0;
    }
    if (IsItemHovered() || page == Page::Settings) box(edge+2, top+2, 33, 34, selectedBg, 6);
    icon(Settings, edge+18, top+19, page == Page::Settings ? blue : ink);
    hint("Settings");
    constexpr int order[] = {0, 2, 4, 5, 6, 7, 3, 1, 8, 10, 9};
    static_assert(std::size(order) == themeCount && std::size(themes) == themeCount);
    constexpr float cellW = 168;
    const float cellH = bottom < 460 ? 40.f : 50.f;
    constexpr float popupW = 3*cellW + 2*gap + 28;
    const float gridEnd = 54 + ((themeCount+2)/3)*(cellH+gap) - gap;
    const float popupH = gridEnd + 70;
    SetNextWindowPos({navW - 10, bottom - popupH - gap});
    SetNextWindowSize({popupW, popupH});
    if (BeginPopup("themes", ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar)) {
        shadow();
        auto pos = GetWindowPos();
        const float left = pos.x + 14, end = pos.x + popupW - 14;
        label(left, pos.y + 13, "Color theme", 18, ink, true);
        if (button("close", end - 24, pos.y + 10, 24, 24, "", Close, panel, muted))
            CloseCurrentPopup();
        stroke(left, pos.y + 43, end, pos.y + 43);
        for (int i = 0; i < themeCount; ++i) {
            const auto& t = themes[order[i]];
            const float x = left + (i%3)*(cellW+gap), y = pos.y + 54 + (i/3)*(cellH+gap);
            if (hit(t.name, x, y, cellW, cellH)) {
                theme = order[i];
                persist();
                CloseCurrentPopup();
            }
            const bool chosen = theme == order[i];
            auto draw = GetWindowDrawList();
            box(x, y, cellW, cellH, t.surface, radius, t.line);
            if (chosen || IsItemHovered())
                draw->AddRect({x+1,y+1}, {x+cellW-1,y+cellH-1}, chosen ? t.accent : t.muted, radius, 2.f);
            const float cy = y + cellH/2;
            box(x+12, cy-15, 42, 30, t.panel, 4, t.line);
            box(x+18, cy-9, 29, 6, t.accent, 3);
            box(x+18, cy+3, 19, 6, t.secondary, 3);
            label(x+63, cy-9, t.name, 16, t.ink, true);
            if (chosen) {
                draw->AddCircleFilled({x+cellW-21,cy}, 9.f, t.accent, 24);
                icon(Check, x+cellW-21, cy, t.dark && !t.whiteAccentText ? rgb(0x101b23) : IM_COL32_WHITE);
            }
        }
        const float dividerY = pos.y+gridEnd+12;
        if (button("resetAppearance",end-cellW,dividerY-12-cellH,cellW,cellH,"Reset theme",Reset,soft,muted)) {
            resetAppearance();
            persist();
        }
        hint("Restore the default theme and opacity.");
        stroke(left,dividerY,end,dividerY);
        const float controlsX = end-276;
        const float opacityY = dividerY+26;
        label(left,opacityY-8,"Menu opacity",16,ink,true);
        if (percentSlider("menuOpacity",controlsX,opacityY,226,menuOpacity,30,95)) persist();
        if (IsItemActive()) transparentMenu = true;
        hint("Drag to change opacity. Text and controls stay sharp.");
        if (optionSwitch("transparentMenu","",end-switchW-4,end,opacityY,transparentMenu)) {
            transparentMenu = !transparentMenu;
            persist();
        }
        hint("Turn off to make the menu fully opaque.");
        endFlyout();
    }
}

void Recorder::pageHeading(const char* title) {
    label(navW + 22, titleH + 17, title, 22, ink, true);
    stroke(navW, titleH + 59, width, titleH + 59);
}

void Recorder::draw(ImVec2 menuSize) {
    previewTracks = 0;
    if (theme != currentTheme)
        setupStyle(theme);
    menuAlpha = transparentMenu ? (menuOpacity*255+50)/100 : 255;
    const bool hintBar = reserveTooltipSpace();
    const auto window = menuSize.x > 0 ? menuSize : GetIO().DisplaySize;
    width = window.x;
    bottom = window.y - (hintBar ? titleH : 0) - footerH;
    const float target = timelineHidden ? 0.f : 1.f;
    const float step = GetIO().DeltaTime / .16f;
    if (timelineProgress < 0) timelineProgress = target;
    else timelineProgress += std::clamp(target-timelineProgress, -step, step);
    const float ease = timelineProgress*timelineProgress*(3-2*timelineProgress);
    height = bottom + std::round(footerH*ease);
    closeDistantPanels = autoClosePanels;
    uiTime = GetTime();
    SetNextWindowPos({0, 0});
    visibleHeight = collapsed ? titleH : height+(hintBar ? titleH : 0);
    SetNextWindowSize({width,visibleHeight});
    PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
    Begin("TRBot", nullptr,
          ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground |
              ImGuiWindowFlags_NoScrollWithMouse);
    PopStyleVar();
    if (!collapsed) box(navW,titleH,width-navW,bottom-titleH,backdrop(surface));
    header();
    if (collapsed) { End(); editorFrozen = capturingText = popupOpen = false; binding = -1; return; }
    BeginDisabled(video.busy());
    nav();
    EndDisabled();
    timelineToggle();
    if (editorOpen()) {
        editor();
    } else {
        if (page == Page::Recorder) {
            split = expanded ? navW : navW + std::clamp(std::floor((width - navW) * .414f), 330.f, 425.f);
            if (!expanded) recordPanel();
            libraryPanel();
        }
        if (page == Page::Settings) settingsPage();
        if (page == Page::Visuals) visualsPage();
        if (page == Page::Tools) pageHeading("Tools");
        if (page == Page::Keybinds) keybindsPage();
        if (page == Page::Render) {
            pageHeading("Render");
            renderPage();
        }
        footer();
    }
    dialogs();
    popupBackdrop(height);
    drawTooltip(showTooltips,hintBar,tooltipOpacity,editorOpen() && row(editorId) &&
                editorDrafts.at(editorId).mode == EditMode::Table && GetIO().KeyShift,
                page == Page::Recorder && !expanded && GetIO().KeyCtrl);
    capturingText = GetIO().WantTextInput;
    popupOpen = IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup);
    editorFrozen = editorOpen() && (!editingLive() || popupOpen);
    End();
}
}
