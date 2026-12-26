#include "recorder.hpp"

namespace trbot::ui {
namespace {
void tooltipRow(Recorder& p, float l, float r, float y) {
    const float sliderW = 86, sliderX = r-switchW-12-sliderW;
    const float posX = sliderX-gap-96;
    bool toggle = hit("tipsLabel", l, y-16, posX-l-gap, controlH);
    label(l,y-8,"Tooltips",16,ink,true);
    if (button("tipLocation",posX,y-14,96,smallH,p.tooltipsBelow ? "Bottom" : "Cursor",None,surface,ink,true))
        OpenPopup("tipMenu");
    hint("Show hints in the bottom bar or next to the cursor.");
    const bool above = y+20+90 > screenBottom();
    SetNextWindowPos({posX,above ? y-108 : y+20});
    SetNextWindowSize({154,0});
    if (BeginPopup("tipMenu",ImGuiWindowFlags_NoMove)) {
        shadow(above ? 0 : posX+48);
        for (bool below : {true,false}) {
            if (Selectable(below ? "Bottom bar" : "By cursor",p.tooltipsBelow == below,0,{0,24})) {
                p.tooltipsBelow = below;
                p.persist();
            }
        }
        endFlyout();
    }

    if (percentSlider("tipOpacity",sliderX,y,sliderW,p.tooltipOpacity,p.minTooltipOpacity,100)) p.persist();
    if (IsItemActive() || IsItemHovered()) tooltip("Drag to adjust tooltip opacity.");
    if (hit("showTooltips",r-switchW-4,y-16,switchW+8,controlH) || toggle) {
        p.showTooltips = !p.showTooltips;
        p.persist();
    }
    switchTrack(r,y,p.showTooltips);
}

void profileGraph(const Profile& series, float x, float y, float w, float h, bool hints) {
    std::array<ImVec2, Profile::capacity> points;
    const float scale = (h-10) / std::max(.1f,series.peak());
    const float step = (w-12) / std::max(1,series.count-1);
    auto sample = [&](int i) { return series.ms[(series.next+i)%series.count]; };
    for (int i=0; i<series.count; ++i)
        points[i] = {x+6+i*step, y+h-5-sample(i)*scale};
    auto* draw = GetWindowDrawList();
    if (series.count > 1) draw->AddPolyline(points.data(),series.count,blue,1.35f);
    else draw->AddCircleFilled(points[0],2,blue);
    if (hints && IsWindowHovered() && IsMouseHoveringRect({x,y},{x+w,y+h})) {
        const int i = std::clamp(int(std::round((GetIO().MousePos.x-x-6)/step)),0,series.count-1);
        draw->AddCircleFilled(points[i],3,blue);
        char value[48];
        snprintf(value,sizeof value,"Sample %d  ·  %.3f ms",i+1,sample(i));
        tooltip(value);
    }
}
}

void Recorder::resetSection() {
    if (phase != Idle || video.busy()) return;
    if (resetScope == ResetScope::All || resetScope == ResetScope::Window) {
        dragging = maximize = collapsed = false;
        centerRequested = true;
    }
    if (resetScope == ResetScope::All || resetScope == ResetScope::Diagnostics)
        diagnostics = false;
    if (resetScope == ResetScope::All || resetScope == ResetScope::Render) {
        argumentDraft[0] = 0;
        lastArguments.clear();
        argumentError.clear();
        audioError.clear();
    }
    resetSettings(resetScope);
}

void Recorder::settingsPage() {
    pageHeading("Settings");
    const float x = navW + inset, r = width - inset;
    const float middle = std::floor((width + navW)/2), left = middle + inset, end = middle - inset;
    const bool compact = bottom < 500;
    const float top = titleH + (compact ? 71 : 76), heading = compact ? 27.f : 34.f, body = top + heading;
    const float h = std::min(476.f, bottom - body - (compact ? 12 : 22));
    const float y = titleH + 14;
    const float tabs = x + 117;
    box(tabs,y-2,234,36,panel,8,line);
    if (button("generalTab",tabs+3,y+1,99,30,"General",None,diagnosticTab ? panel : selectedBg,
               diagnosticTab ? muted : blue)) diagnosticTab = false;
    if (button("diagnosticTab",tabs+105,y+1,126,30,"Diagnostics",None,diagnosticTab ? selectedBg : panel,
               diagnosticTab ? blue : muted)) diagnosticTab = true;
    if (button("resetSettings",r-113,y,113,controlH,"Reset",Reset,soft,ink,true,phase == Idle))
        OpenPopup("resetMenu");
    if (phase != Idle) hint("Stop recording or playback before resetting preferences.");
    SetNextWindowPos({r-197,y+controlH+gap});
    SetNextWindowSize({197,0});
    if (BeginPopup("resetMenu",ImGuiWindowFlags_NoMove)) {
        shadow(r-55);
        for (size_t i = 1; i <= std::size(resetLabels); ++i) {
            const size_t index = i % std::size(resetLabels);
            if (!index) Separator();
            if (Selectable(resetLabels[index],false,0,{0,24})) {
                resetScope = ResetScope(index);
                dialog = ResetAll;
            }
        }
        endFlyout();
    }
    stroke(middle,titleH+59,middle,bottom);
    auto change = [&](const char* id, const char* text, float l, float right, float cy, bool& value) {
        if (!optionSwitch(id,text,l+13,right-13,std::floor(cy),value)) return false;
        value = !value;
        persist();
        return true;
    };
    auto title = [&](const char* text, float l, float a) { label(l,a-heading,text,18,ink,true); };

    if (!diagnosticTab) {
        title("Window",x,body);
        title("About TRBot",left,body);
        rightLabel(r,top+2,"Windows x64",15,muted);
        const float gapY = compact ? 46.f : 58.f;
        const float row = std::floor((h - gapY)/5);
        const float last = body + row*5;
        card(x,end,body,row*5);
        for (int i=1;i<5;++i) divider(x,end,body+row*i);
        auto at = [&](int i){ return std::floor(body + (i+.5f)*row); };
        if (change("windowCompact","Compact mode",x,end,at(0),compactMenu)) {
            maximize = false;
            centerRequested = true;
        }
        label(x+13,at(1)-8,"Interface scale",16,ink,true);
        if (button("scaleMenu",end-136,at(1)-16,123,32,std::to_string(menuScale)+"%",None,surface,ink,true))
            OpenPopup("scales");
        hint("The scale automatically fits the available game window.");
        const float scaleY = popupY(at(1)+22,256);
        SetNextWindowPos({end-149,scaleY});
        SetNextWindowSize({136,0});
        if (BeginPopup("scales",ImGuiWindowFlags_NoMove)) {
            shadow(scaleY>at(1) ? end-72 : 0);
            for (int n : {75, 90, 100, 110, 125, 150, 175, 200}) {
                if (Selectable((std::to_string(n)+"%").c_str(),n==menuScale,0,{0,22})) {
                    menuScale = n;
                    centerRequested = true;
                    persist();
                }
            }
            endFlyout();
        }
        change("lockWindow","Lock position",x,end,at(2),lockWindow);
        hint("Prevent moving TRBot by dragging the title bar.");
        change("autoClose","Auto-close panels",x,end,at(3),autoClosePanels);
        hint("The nearest edge glows as you move away. Move farther to close the panel.");
        tooltipRow(*this,x+13,end-13,at(4));
        const float half = std::floor((end-x-gap)/2);
        if (button("centerWindow",x,last+gapY-35,half,35,"Center",None,soft,ink)) {
            centerRequested = true;
            maximize = false;
        }
        if (button("maximizeWindow",x+half+gap,last+gapY-35,half,35,maximize ? "Restore" : "Maximize",Expand))
            maximize = !maximize;
        card(left,r,body,3*row);
        auto info = [&](int i, const char* key, const string& value) {
            if (i) divider(left,r,body+row*i);
            label(left+13,at(i)-8,key,16,ink,true);
            rightLabel(r-13,at(i)-8,value,16,i ? muted : blue,true);
        };
        info(0,"TRBot",modVersion);
        info(1,"Geometry Dash",gameVersion);
        info(2,"Geode",geodeVersion);
        const float experiments = body + 3*row + gapY;
        title("Experimental",left,experiments);
        card(left,r,experiments,2*row);
        divider(left,r,experiments+row);
        change("fastSeek","Fast seeking",left,r,experiments+row*.5f,fastSeek);
        hint("Simulate more ticks per frame to reach the selected point faster. The game may briefly feel less responsive.");
        change("scanRetries","Scan offsets on retry",left,r,experiments+row*1.5f,scanOffsets);
        hint("After a death, shift playback by −1, +1, −2, +2 ticks and so on, up to ±32. The macro file stays unchanged.");
        return;
    }

    title("Logging",x,body);
    const float row = compact ? 36.f : h < 410 ? 44.f : 52.f;
    card(x,end,body,2*row);
    change("enableLogs","TRBot logs",x,end,body+row/2,logging);
    hint("Write replay and export events to the local Geode log.");
    divider(x,end,body+row);
    if (optionSwitch("diagWindow","Replay diagnostics",x+13,end-13,body+row*1.5f,diagnostics))
        diagnostics = !diagnostics;
    if (button("openLogs",end-119,top-5,119,smallH,"Log folder",Folder)) openLogs = true;

    const float report = body+2*row+(compact ? 41 : 58);
    title("Bug report",x,report);
    rightLabel(end,report-heading+2,"Local only",15,teal,true);
    const float reportH = h-(report-body);
    card(x,end,report,reportH);
    label(x+12,report+(compact ? 8 : 12),"What happened?",15,ink,true);
    if (compact && !reportStatus.empty()) rightLabel(end-12,report+9,reportStatus,14,muted);
    const float notesY = report+(compact ? 30 : 39);
    SetCursorScreenPos({x+12,notesY});
    InputTextMultiline("##notes",reportNotes,sizeof reportNotes,{end-x-24,report+reportH-notesY-(compact ? 52 : 92)});
    if (!compact) label(x+12,report+reportH-83,reportStatus.empty() ? "Includes settings and performance data." : reportStatus,
                        14,muted,false,end-x-24);
    const float actionsY = report+reportH-(compact ? 43 : 48);
    const float half = (end-x-32)/2;
    if (button("saveReport",x+12,actionsY,half,controlH,"Save report",None,blue,onAccent))
        saveReport(reportNotes, measuredFPS);
    hint("Save a text report locally. No logs, macro files or folder paths are attached.");
    if (button("showReport",x+20+half,actionsY,half,controlH,"Show file",Folder,soft,ink,false,!lastReport.empty()))
        showReport = true;
    if (!lastReport.empty()) hint(utf8(lastReport).c_str());

    title("Profilers",left,body);
    if (button("clearProfiles",r-96,top-5,96,smallH,"Clear",Reset)) {
        frameProfile.reset();
        updateProfile.reset();
    }
    const float chartH = std::floor((h-14)/2);
    auto profiler = [&](const char* id, const char* text, Profile& series, float a, const char* help) {
        card(left,r,a,chartH);
        if (change(id,text,left,r,a+(compact ? 20 : 24),series.enabled)) series.reset();
        hint(help);
        const float w = r-left-26;
        const float graphY = a+(compact ? 39 : 48), graphH = chartH-(compact ? 74 : 95);
        const float textY = a+chartH-(compact ? 26 : 32);
        box(left+13,graphY,w,graphH,surface,5);
        if (series.enabled && series.count) {
            profileGraph(series,left+13,graphY,w,graphH,showTooltips);
            char metrics[92];
            snprintf(metrics,sizeof metrics,"Avg %.2f ms     Peak %.2f ms", series.average(),series.peak());
            label(left+13,textY,metrics,15,ink,true,w);
        } else {
            const string empty = !series.enabled ? "Profiler off" : "Waiting for samples…";
            label(left+13+(w-widthOf(empty,15))/2,graphY+graphH/2-8,empty,15,muted);
            label(left+13,textY,help,14,muted,false,w);
        }
    };
    profiler("frameProfiler","Frame time",frameProfile,body,"Time between displayed frames.");
    profiler("updateProfiler","Level update",updateProfile,body+chartH+14,"Time spent updating the level and physics.");
}
}
